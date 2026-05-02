#pragma once
#include <cstdint>

// ─────────────────────────────────────────────────────────────
//  Compile-time configuration — Ghostty-inspired defaults
// ─────────────────────────────────────────────────────────────

namespace Config {

// Window
constexpr int   INITIAL_COLS    = 120;
constexpr int   INITIAL_ROWS    = 36;
constexpr int   WINDOW_PAD      = 14;   // outer padding px (Ghostty default: 10)
constexpr float FONT_SIZE       = 15.0f;
constexpr int   SCROLLBACK      = 10000;

// Cursor
constexpr float CURSOR_BLINK_HZ = 1.0f;   // full cycle per second
constexpr float CURSOR_BAR_W    = 2.0f;   // px width of bar cursor

// Cursor shapes (cycled with Ctrl+Shift+Space)
enum class CursorShape { Bar, Block, Underline };

// Zoom
constexpr float FONT_SIZE_MIN   = 8.0f;
constexpr float FONT_SIZE_MAX   = 32.0f;
constexpr float FONT_SIZE_STEP  = 1.0f;

// Scrollbar
constexpr float SCROLLBAR_W     = 4.0f;
constexpr float SCROLLBAR_PAD   = 3.0f;   // from right edge
constexpr float SCROLLBAR_FADE  = 0.55f;  // max alpha when visible

// Visual effects
constexpr float VIGNETTE_STR    = 0.18f;  // 0=off, 0.3=subtle
constexpr bool  SCANLINES       = false;  // retro scanlines (off by default)

// Ghostty "dark" palette — Catppuccin Mocha
namespace Palette {
    constexpr uint32_t BG        = 0xFF1E1E2E;  // base
    constexpr uint32_t FG        = 0xFFCDD6F4;  // text
    constexpr uint32_t CURSOR    = 0xFFF5C2E7;  // pink
    constexpr uint32_t SEL_BG    = 0xFF45475A;  // surface1
    constexpr uint32_t SEL_FG    = 0xFFCDD6F4;

    // ANSI 0-15  (Catppuccin Mocha)
    constexpr uint32_t ANSI[16] = {
        0xFF45475A,  // 0  black        surface1
        0xFFF38BA8,  // 1  red
        0xFFA6E3A1,  // 2  green
        0xFFF9E2AF,  // 3  yellow
        0xFF89B4FA,  // 4  blue
        0xFFF5C2E7,  // 5  magenta/pink
        0xFF94E2D5,  // 6  cyan/teal
        0xFFBAC2DE,  // 7  white        subtext1
        0xFF585B70,  // 8  bright black surface2
        0xFFF38BA8,  // 9  bright red
        0xFFA6E3A1,  // 10 bright green
        0xFFF9E2AF,  // 11 bright yellow
        0xFF89B4FA,  // 12 bright blue
        0xFFF5C2E7,  // 13 bright magenta
        0xFF94E2D5,  // 14 bright cyan
        0xFFA6ADC8,  // 15 bright white subtext0
    };

    // Derived UI colors
    constexpr uint32_t SCROLLBACK_BAR = 0xFF89B4FA;  // blue tint for scrollback indicator
    constexpr uint32_t BORDER         = 0xFF313244;  // surface0 — subtle inner border
    constexpr uint32_t SELECTION      = 0x6645475A;  // surface1 @ 40% alpha
    constexpr uint32_t URL_UNDERLINE  = 0xFF89B4FA;  // blue underline for URLs
    constexpr uint32_t BELL_FLASH     = 0x33F5C2E7;  // pink flash @ 20% alpha
}

} // namespace Config
