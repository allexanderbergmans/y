#pragma once
#include <string>
#include <vector>
#include <algorithm>
#include "vt.hpp"

// ─────────────────────────────────────────────────────────────
//  Mouse text selection
// ─────────────────────────────────────────────────────────────
struct Selection {
    int startCol = 0, startRow = 0;
    int endCol   = 0, endRow   = 0;
    bool active  = false;   // mouse is held down
    bool hasText = false;   // completed selection with text

    void begin(int col, int row) {
        startCol = endCol = col;
        startRow = endRow = row;
        active   = true;
        hasText  = false;
    }

    void update(int col, int row) {
        if (!active) return;
        endCol = col;
        endRow = row;
    }

    void finish() {
        active  = false;
        hasText = (startRow != endRow || startCol != endCol);
    }

    void clear() {
        active = hasText = false;
    }

    // Normalised bounds (start ≤ end)
    void normalised(int& c0, int& r0, int& c1, int& r1) const {
        if (startRow < endRow || (startRow == endRow && startCol <= endCol)) {
            c0 = startCol; r0 = startRow;
            c1 = endCol;   r1 = endRow;
        } else {
            c0 = endCol;   r0 = endRow;
            c1 = startCol; r1 = startRow;
        }
    }

    bool cellSelected(int col, int row) const {
        if (!hasText && !active) return false;
        int c0, r0, c1, r1;
        normalised(c0, r0, c1, r1);
        if (row < r0 || row > r1) return false;
        if (r0 == r1) return col >= c0 && col <= c1;
        if (row == r0) return col >= c0;
        if (row == r1) return col <= c1;
        return true;
    }

    // Extract selected text from the VT grid
    std::string getText(const VTParser& vt) const {
        if (!hasText) return "";
        int c0, r0, c1, r1;
        normalised(c0, r0, c1, r1);

        std::string out;
        for (int row = r0; row <= r1; ++row) {
            int colStart = (row == r0) ? c0 : 0;
            int colEnd   = (row == r1) ? c1 : vt.cols() - 1;
            colEnd = std::min(colEnd, vt.cols() - 1);

            // Trim trailing spaces
            int trimEnd = colEnd;
            while (trimEnd > colStart) {
                const auto& cell = vt.cellAt(trimEnd, row);
                if (cell.codepoint != ' ' && cell.codepoint != 0) break;
                --trimEnd;
            }

            for (int col = colStart; col <= trimEnd; ++col) {
                uint32_t cp = vt.cellAt(col, row).codepoint;
                // Encode codepoint as UTF-8
                if (cp < 0x80) {
                    out += (char)cp;
                } else if (cp < 0x800) {
                    out += (char)(0xC0 | (cp >> 6));
                    out += (char)(0x80 | (cp & 0x3F));
                } else if (cp < 0x10000) {
                    out += (char)(0xE0 | (cp >> 12));
                    out += (char)(0x80 | ((cp >> 6) & 0x3F));
                    out += (char)(0x80 | (cp & 0x3F));
                } else {
                    out += (char)(0xF0 | (cp >> 18));
                    out += (char)(0x80 | ((cp >> 12) & 0x3F));
                    out += (char)(0x80 | ((cp >> 6)  & 0x3F));
                    out += (char)(0x80 | (cp & 0x3F));
                }
            }
            if (row < r1) out += '\n';
        }
        return out;
    }
};

// ─────────────────────────────────────────────────────────────
//  URL detection — scan a row for http(s):// patterns
// ─────────────────────────────────────────────────────────────
struct URLSpan {
    int row, colStart, colEnd;  // inclusive
    std::string url;
};

inline std::vector<URLSpan> findURLs(const VTParser& vt, int row) {
    std::vector<URLSpan> spans;
    // Build string from row
    std::string line;
    for (int c = 0; c < vt.cols(); ++c) {
        uint32_t cp = vt.cellAt(c, row).codepoint;
        line += (cp < 128 && cp >= 32) ? (char)cp : ' ';
    }

    const std::string prefix1 = "https://";
    const std::string prefix2 = "http://";

    size_t pos = 0;
    while (pos < line.size()) {
        size_t found = line.find(prefix1, pos);
        size_t found2 = line.find(prefix2, pos);
        size_t start = std::min(found, found2);
        if (start == std::string::npos) break;

        // Find end of URL (space, quote, bracket)
        size_t end = start;
        while (end < line.size() && line[end] != ' ' && line[end] != '"'
               && line[end] != '\'' && line[end] != ')' && line[end] != ']') {
            ++end;
        }
        if (end > start + 8) {
            URLSpan s;
            s.row      = row;
            s.colStart = (int)start;
            s.colEnd   = (int)end - 1;
            s.url      = line.substr(start, end - start);
            spans.push_back(s);
        }
        pos = end + 1;
    }
    return spans;
}
