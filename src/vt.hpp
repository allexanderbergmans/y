#pragma once
#include "color.hpp"
#include "config.hpp"
#include <cstdint>
#include <string>
#include <vector>
#include <functional>

// ─────────────────────────────────────────────────────────────
//  Terminal cell
// ─────────────────────────────────────────────────────────────
struct Cell {
    uint32_t codepoint = ' ';
    Color    fg        = Color::fromPacked(Config::Palette::FG);
    Color    bg        = Color::fromPacked(Config::Palette::BG);
    bool     bold      = false;
    bool     italic    = false;
    bool     underline = false;
    bool     blink     = false;
    bool     reverse   = false;
    bool     dirty     = true;
};

// ─────────────────────────────────────────────────────────────
//  VT100/ANSI state machine
//  Parses raw bytes from the PTY and updates a cell grid.
// ─────────────────────────────────────────────────────────────
class VTParser {
public:
    using ResizeCallback = std::function<void(int cols, int rows)>;
    using BellCallback   = std::function<void()>;
    using TitleCallback  = std::function<void(const std::string&)>;

    VTParser(int cols, int rows);

    void resize(int cols, int rows);
    void feed(const char* data, size_t len);

    // Grid access
    int cols() const { return cols_; }
    int rows() const { return rows_; }
    const Cell& cellAt(int col, int row) const;
    Cell&       cellAt(int col, int row);

    // Cursor position (0-based)
    int cursorCol() const { return cursorCol_; }
    int cursorRow() const { return cursorRow_; }
    bool cursorVisible() const { return cursorVisible_; }

    // Scrollback: row 0 = oldest, row (scrollbackSize-1) = newest visible top
    // Visible rows are at the end of scrollback_
    int  scrollbackSize() const { return (int)scrollback_.size(); }
    const std::vector<Cell>& scrollbackRow(int idx) const { return scrollback_[idx]; }

    // Scroll offset (0 = bottom / live view)
    int  scrollOffset() const { return scrollOffset_; }
    void setScrollOffset(int v);

    // Mark all cells dirty (force redraw)
    void markAllDirty();

    ResizeCallback onResize;
    BellCallback   onBell;
    TitleCallback  onTitle;

private:
    int cols_, rows_;
    int cursorCol_ = 0, cursorRow_ = 0;
    int savedCol_  = 0, savedRow_  = 0;
    bool cursorVisible_ = true;
    int  scrollOffset_  = 0;

    // Current SGR state
    Color fgColor_, bgColor_;
    bool  bold_ = false, italic_ = false, underline_ = false;
    bool  blink_ = false, reverse_ = false;
    bool  altScreen_ = false;

    // Scroll region
    int scrollTop_ = 0, scrollBottom_ = 0;

    // Main screen + alt screen
    std::vector<std::vector<Cell>> screen_;
    std::vector<std::vector<Cell>> altScreen_buf_;

    // Scrollback buffer (main screen only)
    std::vector<std::vector<Cell>> scrollback_;

    // Parser state machine
    enum class State { Ground, Escape, CSI, OSC, DCS };
    State       state_    = State::Ground;
    std::string paramBuf_;
    std::string oscBuf_;

    // Helpers
    void processChar(uint32_t cp);
    void processEscape(char c);
    void processCSI(char finalByte);
    void processOSC();

    void sgr(const std::vector<int>& params);
    void cursorUp(int n);
    void cursorDown(int n);
    void cursorForward(int n);
    void cursorBack(int n);
    void moveCursor(int col, int row);
    void eraseInDisplay(int mode);
    void eraseInLine(int mode);
    void scrollUp(int n);
    void scrollDown(int n);
    void insertLines(int n);
    void deleteLines(int n);
    void deleteChars(int n);
    void newline();
    void carriageReturn();

    std::vector<Cell>& activeRow(int r);
    Cell makeCell(uint32_t cp) const;
    void pushScrollback(const std::vector<Cell>& row);
    Color resolveColor(int idx) const;
    std::vector<int> parseParams(const std::string& s, int def = 0);
};
