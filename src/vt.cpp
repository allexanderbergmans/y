#include "vt.hpp"
#include "utf8.hpp"
#include "config.hpp"
#include <algorithm>
#include <sstream>
#include <iostream>
#include <cstring>

// ─────────────────────────────────────────────────────────────
//  Construction / resize
// ─────────────────────────────────────────────────────────────
VTParser::VTParser(int cols, int rows)
    : cols_(cols), rows_(rows)
    , fgColor_(Color::fromPacked(Config::Palette::FG))
    , bgColor_(Color::fromPacked(Config::Palette::BG))
    , scrollTop_(0), scrollBottom_(rows - 1)
{
    screen_.assign(rows, std::vector<Cell>(cols));
    altScreen_buf_.assign(rows, std::vector<Cell>(cols));
}

void VTParser::resize(int cols, int rows) {
    cols_ = cols; rows_ = rows;
    scrollTop_ = 0; scrollBottom_ = rows - 1;
    screen_.resize(rows);
    for (auto& r : screen_) r.resize(cols);
    altScreen_buf_.resize(rows);
    for (auto& r : altScreen_buf_) r.resize(cols);
    cursorCol_ = std::min(cursorCol_, cols - 1);
    cursorRow_ = std::min(cursorRow_, rows - 1);
    markAllDirty();
}

// ─────────────────────────────────────────────────────────────
//  Cell access
// ─────────────────────────────────────────────────────────────
const Cell& VTParser::cellAt(int col, int row) const {
    return screen_[row][col];
}
Cell& VTParser::cellAt(int col, int row) {
    return screen_[row][col];
}
std::vector<Cell>& VTParser::activeRow(int r) {
    return screen_[r];
}
Cell VTParser::makeCell(uint32_t cp) const {
    Cell c;
    c.codepoint = cp;
    c.fg        = fgColor_;
    c.bg        = bgColor_;
    c.bold      = bold_;
    c.italic    = italic_;
    c.underline = underline_;
    c.blink     = blink_;
    c.reverse   = reverse_;
    c.dirty     = true;
    return c;
}

void VTParser::markAllDirty() {
    for (auto& row : screen_)
        for (auto& c : row) c.dirty = true;
}

void VTParser::setScrollOffset(int v) {
    int maxOff = (int)scrollback_.size();
    scrollOffset_ = std::clamp(v, 0, maxOff);
}

// ─────────────────────────────────────────────────────────────
//  Scrollback
// ─────────────────────────────────────────────────────────────
void VTParser::pushScrollback(const std::vector<Cell>& row) {
    scrollback_.push_back(row);
    if ((int)scrollback_.size() > Config::SCROLLBACK)
        scrollback_.erase(scrollback_.begin());
}

// ─────────────────────────────────────────────────────────────
//  Main feed entry point
// ─────────────────────────────────────────────────────────────
void VTParser::feed(const char* data, size_t len) {
    static UTF8Decoder utf8;

    for (size_t i = 0; i < len; ++i) {
        unsigned char byte = (unsigned char)data[i];

        // When inside escape sequences, pass raw bytes directly
        if (state_ != State::Ground) {
            uint32_t cp = byte;
            switch (state_) {
            case State::Escape:
                if (cp == '[') { state_ = State::CSI; paramBuf_.clear(); }
                else if (cp == ']') { state_ = State::OSC; oscBuf_.clear(); }
                else if (cp == 'P') { state_ = State::DCS; paramBuf_.clear(); }
                else if (cp == '\\') {
                    // ESC \ = String Terminator — ends OSC/DCS that was pending
                    // (we already processed OSC when we saw the ESC, so just reset)
                    state_ = State::Ground;
                }
                else { processEscape((char)cp); state_ = State::Ground; }
                break;
            case State::CSI:
                if (cp >= 0x40 && cp <= 0x7E) { processCSI((char)cp); state_ = State::Ground; paramBuf_.clear(); }
                else paramBuf_ += (char)cp;
                break;
            case State::OSC:
                if (cp == 0x07) {
                    // BEL terminates OSC
                    processOSC(); state_ = State::Ground; oscBuf_.clear();
                } else if (cp == 0x9C) {
                    // ST (single-byte) terminates OSC
                    processOSC(); state_ = State::Ground; oscBuf_.clear();
                } else if (cp == 0x1B) {
                    // ESC — peek at next byte: if it's '\', this is ESC \ (ST)
                    // We process the OSC now and let the next byte be consumed
                    // as a fresh escape sequence start
                    processOSC(); oscBuf_.clear();
                    state_ = State::Escape;  // next byte will be '\\' → Ground
                } else {
                    oscBuf_ += (char)cp;
                }
                break;
            case State::DCS:
                if (cp == 0x1B) state_ = State::Escape;
                else if (cp == 0x9C) state_ = State::Ground;
                break;
            default: break;
            }
            continue;
        }

        // Ground state — decode UTF-8
        if (!utf8.feed(byte)) continue;
        uint32_t cp = utf8.codepoint;

        if (cp == 0x1B) {
            state_ = State::Escape;
            paramBuf_.clear();
        } else if (cp == 0x9B) {
            state_ = State::CSI;
            paramBuf_.clear();
        } else {
            processChar(cp);
        }
    }
}

// ─────────────────────────────────────────────────────────────
//  Character processing
// ─────────────────────────────────────────────────────────────
void VTParser::processChar(uint32_t cp) {
    switch (cp) {
    case '\r': carriageReturn(); return;
    case '\n':
    case '\v':
    case '\f': newline(); return;
    case '\t': {
        int next = ((cursorCol_ / 8) + 1) * 8;
        cursorCol_ = std::min(next, cols_ - 1);
        return;
    }
    case '\b':
        if (cursorCol_ > 0) cursorCol_--;
        return;
    case 0x07: if (onBell) onBell(); return;
    case 0x0E: case 0x0F: return; // charset switch — ignore
    default: break;
    }

    if (cp < 0x20) return; // other control chars

    if (cursorCol_ >= cols_) {
        carriageReturn();
        newline();
    }

    auto& cell = activeRow(cursorRow_)[cursorCol_];
    cell = makeCell(cp);
    cursorCol_++;
}

// ─────────────────────────────────────────────────────────────
//  ESC sequences (non-CSI)
// ─────────────────────────────────────────────────────────────
void VTParser::processEscape(char c) {
    switch (c) {
    case 'M': // Reverse index
        if (cursorRow_ == scrollTop_) scrollDown(1);
        else if (cursorRow_ > 0) cursorRow_--;
        break;
    case '7': savedCol_ = cursorCol_; savedRow_ = cursorRow_; break;
    case '8': cursorCol_ = savedCol_; cursorRow_ = savedRow_; break;
    case 'c': // Full reset
        fgColor_ = Color::fromPacked(Config::Palette::FG);
        bgColor_ = Color::fromPacked(Config::Palette::BG);
        bold_ = italic_ = underline_ = blink_ = reverse_ = false;
        cursorCol_ = cursorRow_ = 0;
        eraseInDisplay(2);
        break;
    default: break;
    }
}

// ─────────────────────────────────────────────────────────────
//  CSI sequences
// ─────────────────────────────────────────────────────────────
std::vector<int> VTParser::parseParams(const std::string& s, int def) {
    std::vector<int> out;
    if (s.empty()) { out.push_back(def); return out; }
    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, ';')) {
        if (tok.empty()) out.push_back(def);
        else {
            try { out.push_back(std::stoi(tok)); }
            catch (...) { out.push_back(def); }
        }
    }
    return out;
}

Color VTParser::resolveColor(int idx) const {
    if (idx >= 0 && idx < 16) return Color::fromPacked(Config::Palette::ANSI[idx]);
    // 256-color cube
    if (idx >= 16 && idx < 232) {
        int v = idx - 16;
        int b = v % 6; v /= 6;
        int g = v % 6; v /= 6;
        int r = v;
        auto s = [](int x) { return x == 0 ? 0 : (55 + x * 40); };
        return Color(s(r)/255.f, s(g)/255.f, s(b)/255.f);
    }
    // Grayscale
    if (idx >= 232 && idx < 256) {
        float v = (8 + (idx - 232) * 10) / 255.f;
        return Color(v, v, v);
    }
    return Color::fromPacked(Config::Palette::FG);
}

void VTParser::processCSI(char fb) {
    // Strip leading private markers (?, >, !)
    std::string raw = paramBuf_;
    bool priv = (!raw.empty() && (raw[0] == '?' || raw[0] == '>' || raw[0] == '!'));
    if (priv) raw = raw.substr(1);

    auto params = parseParams(raw, 0);
    auto p = [&](int i, int def = 0) { return (i < (int)params.size()) ? params[i] : def; };

    switch (fb) {
    case 'A': cursorUp(std::max(1, p(0))); break;
    case 'B': cursorDown(std::max(1, p(0))); break;
    case 'C': cursorForward(std::max(1, p(0))); break;
    case 'D': cursorBack(std::max(1, p(0))); break;
    case 'E': cursorDown(std::max(1, p(0))); cursorCol_ = 0; break;
    case 'F': cursorUp(std::max(1, p(0)));   cursorCol_ = 0; break;
    case 'G': cursorCol_ = std::clamp(p(0, 1) - 1, 0, cols_ - 1); break;
    case 'H': case 'f':
        moveCursor(p(1, 1) - 1, p(0, 1) - 1);
        break;
    case 'J': eraseInDisplay(p(0)); break;
    case 'K': eraseInLine(p(0)); break;
    case 'L': insertLines(std::max(1, p(0))); break;
    case 'M': deleteLines(std::max(1, p(0))); break;
    case 'P': deleteChars(std::max(1, p(0))); break;
    case 'S': scrollUp(std::max(1, p(0))); break;
    case 'T': scrollDown(std::max(1, p(0))); break;
    case 'd': cursorRow_ = std::clamp(p(0, 1) - 1, 0, rows_ - 1); break;
    case 'm': sgr(params); break;
    case 'r': // Set scroll region
        scrollTop_    = std::clamp(p(0, 1) - 1, 0, rows_ - 1);
        scrollBottom_ = std::clamp(p(1, rows_) - 1, 0, rows_ - 1);
        cursorCol_ = cursorRow_ = 0;
        break;
    case 's': savedCol_ = cursorCol_; savedRow_ = cursorRow_; break;
    case 'u': cursorCol_ = savedCol_; cursorRow_ = savedRow_; break;
    case 'h':
        if (priv) {
            for (int v : params) {
                if (v == 25) cursorVisible_ = true;
                if (v == 1049) { // alt screen
                    altScreen_buf_ = screen_;
                    altScreen_ = true;
                    eraseInDisplay(2);
                    cursorCol_ = cursorRow_ = 0;
                }
                if (v == 47 || v == 1047) {
                    altScreen_ = true;
                    eraseInDisplay(2);
                }
            }
        }
        break;
    case 'l':
        if (priv) {
            for (int v : params) {
                if (v == 25) cursorVisible_ = false;
                if (v == 1049 || v == 47 || v == 1047) {
                    if (altScreen_) {
                        screen_ = altScreen_buf_;
                        altScreen_ = false;
                        markAllDirty();
                    }
                }
            }
        }
        break;
    default: break;
    }
}

// ─────────────────────────────────────────────────────────────
//  OSC (title, color set, etc.)
// ─────────────────────────────────────────────────────────────
void VTParser::processOSC() {
    auto semi = oscBuf_.find(';');
    if (semi == std::string::npos) return;
    int code = 0;
    try { code = std::stoi(oscBuf_.substr(0, semi)); } catch (...) {}
    std::string val = oscBuf_.substr(semi + 1);
    if ((code == 0 || code == 2) && onTitle) onTitle(val);
}

// ─────────────────────────────────────────────────────────────
//  SGR (Select Graphic Rendition)
// ─────────────────────────────────────────────────────────────
void VTParser::sgr(const std::vector<int>& params) {
    for (int i = 0; i < (int)params.size(); ++i) {
        int p = params[i];
        switch (p) {
        case 0:
            bold_ = italic_ = underline_ = blink_ = reverse_ = false;
            fgColor_ = Color::fromPacked(Config::Palette::FG);
            bgColor_ = Color::fromPacked(Config::Palette::BG);
            break;
        case 1: bold_      = true; break;
        case 3: italic_    = true; break;
        case 4: underline_ = true; break;
        case 5: blink_     = true; break;
        case 7: reverse_   = true; break;
        case 22: bold_      = false; break;
        case 23: italic_    = false; break;
        case 24: underline_ = false; break;
        case 25: blink_     = false; break;
        case 27: reverse_   = false; break;
        case 39: fgColor_ = Color::fromPacked(Config::Palette::FG); break;
        case 49: bgColor_ = Color::fromPacked(Config::Palette::BG); break;
        default:
            if (p >= 30 && p <= 37) { fgColor_ = resolveColor(p - 30); break; }
            if (p >= 40 && p <= 47) { bgColor_ = resolveColor(p - 40); break; }
            if (p >= 90 && p <= 97) { fgColor_ = resolveColor(p - 90 + 8); break; }
            if (p >= 100 && p <= 107) { bgColor_ = resolveColor(p - 100 + 8); break; }
            // 256-color / truecolor
            if ((p == 38 || p == 48) && i + 1 < (int)params.size()) {
                bool isFg = (p == 38);
                int mode = params[++i];
                if (mode == 5 && i + 1 < (int)params.size()) {
                    Color c = resolveColor(params[++i]);
                    if (isFg) fgColor_ = c; else bgColor_ = c;
                } else if (mode == 2 && i + 3 < (int)params.size()) {
                    float r = params[++i] / 255.f;
                    float g = params[++i] / 255.f;
                    float b = params[++i] / 255.f;
                    if (isFg) fgColor_ = Color(r,g,b); else bgColor_ = Color(r,g,b);
                }
            }
            break;
        }
    }
}

// ─────────────────────────────────────────────────────────────
//  Cursor movement
// ─────────────────────────────────────────────────────────────
void VTParser::cursorUp(int n)      { cursorRow_ = std::max(scrollTop_,    cursorRow_ - n); }
void VTParser::cursorDown(int n)    { cursorRow_ = std::min(scrollBottom_,  cursorRow_ + n); }
void VTParser::cursorForward(int n) { cursorCol_ = std::min(cols_ - 1, cursorCol_ + n); }
void VTParser::cursorBack(int n)    { cursorCol_ = std::max(0,          cursorCol_ - n); }
void VTParser::moveCursor(int col, int row) {
    cursorCol_ = std::clamp(col, 0, cols_ - 1);
    cursorRow_ = std::clamp(row, 0, rows_ - 1);
}

// ─────────────────────────────────────────────────────────────
//  Erase
// ─────────────────────────────────────────────────────────────
void VTParser::eraseInDisplay(int mode) {
    Cell blank = makeCell(' ');
    if (mode == 0) { // cursor to end
        for (int c = cursorCol_; c < cols_; ++c) activeRow(cursorRow_)[c] = blank;
        for (int r = cursorRow_ + 1; r < rows_; ++r)
            for (auto& cell : activeRow(r)) cell = blank;
    } else if (mode == 1) { // start to cursor
        for (int r = 0; r < cursorRow_; ++r)
            for (auto& cell : activeRow(r)) cell = blank;
        for (int c = 0; c <= cursorCol_; ++c) activeRow(cursorRow_)[c] = blank;
    } else if (mode == 2 || mode == 3) { // whole screen
        for (int r = 0; r < rows_; ++r)
            for (auto& cell : activeRow(r)) cell = blank;
    }
}

void VTParser::eraseInLine(int mode) {
    Cell blank = makeCell(' ');
    if (mode == 0) {
        for (int c = cursorCol_; c < cols_; ++c) activeRow(cursorRow_)[c] = blank;
    } else if (mode == 1) {
        for (int c = 0; c <= cursorCol_; ++c) activeRow(cursorRow_)[c] = blank;
    } else if (mode == 2) {
        for (auto& cell : activeRow(cursorRow_)) cell = blank;
    }
}

// ─────────────────────────────────────────────────────────────
//  Scroll
// ─────────────────────────────────────────────────────────────
void VTParser::scrollUp(int n) {
    for (int i = 0; i < n; ++i) {
        pushScrollback(activeRow(scrollTop_));
        for (int r = scrollTop_; r < scrollBottom_; ++r)
            activeRow(r) = activeRow(r + 1);
        activeRow(scrollBottom_).assign(cols_, makeCell(' '));
    }
    markAllDirty();
}

void VTParser::scrollDown(int n) {
    for (int i = 0; i < n; ++i) {
        for (int r = scrollBottom_; r > scrollTop_; --r)
            activeRow(r) = activeRow(r - 1);
        activeRow(scrollTop_).assign(cols_, makeCell(' '));
    }
    markAllDirty();
}

void VTParser::insertLines(int n) { scrollDown(n); }
void VTParser::deleteLines(int n) { scrollUp(n); }

void VTParser::deleteChars(int n) {
    auto& row = activeRow(cursorRow_);
    row.erase(row.begin() + cursorCol_,
              row.begin() + std::min(cursorCol_ + n, cols_));
    while ((int)row.size() < cols_) row.push_back(makeCell(' '));
    for (auto& c : row) c.dirty = true;
}

// ─────────────────────────────────────────────────────────────
//  Newline / CR
// ─────────────────────────────────────────────────────────────
void VTParser::newline() {
    if (cursorRow_ == scrollBottom_) {
        scrollUp(1);
    } else {
        cursorRow_++;
    }
}

void VTParser::carriageReturn() {
    cursorCol_ = 0;
}
