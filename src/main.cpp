#include "config.hpp"
#include "font.hpp"
#include "vt.hpp"
#include "pty.hpp"
#include "renderer.hpp"
#include "selection.hpp"

#include <SDL.h>
#include <iostream>
#include <string>
#include <cmath>
#include <algorithm>
#include <cstring>

// ─────────────────────────────────────────────────────────────
//  Clipboard helpers (SDL2)
// ─────────────────────────────────────────────────────────────
static void clipboardCopy(const std::string& text) {
    if (!text.empty()) SDL_SetClipboardText(text.c_str());
}
static std::string clipboardPaste() {
    if (!SDL_HasClipboardText()) return "";
    char* t = SDL_GetClipboardText();
    std::string s(t ? t : "");
    SDL_free(t);
    return s;
}

// ─────────────────────────────────────────────────────────────
//  Open URL in default browser (macOS)
// ─────────────────────────────────────────────────────────────
static void openURL(const std::string& url) {
    std::string cmd = "open \"" + url + "\" &";
    system(cmd.c_str());
}

// ─────────────────────────────────────────────────────────────
//  Key → PTY byte sequence
// ─────────────────────────────────────────────────────────────
static std::string keyToPTY(const SDL_KeyboardEvent& ev) {
    SDL_Keycode sym = ev.keysym.sym;
    SDL_Keymod  mod = (SDL_Keymod)ev.keysym.mod;
    bool ctrl  = (mod & KMOD_CTRL)  != 0;
    bool shift = (mod & KMOD_SHIFT) != 0;
    bool alt   = (mod & KMOD_ALT)   != 0;

    if (ctrl && !alt) {
        if (sym >= SDLK_a && sym <= SDLK_z)
            return std::string(1, (char)(sym - SDLK_a + 1));
        if (sym == SDLK_SPACE)        return std::string(1, '\0');
        if (sym == SDLK_BACKSLASH)    return "\034";
        if (sym == SDLK_RIGHTBRACKET) return "\035";
    }
    if (alt && !ctrl && sym >= SDLK_a && sym <= SDLK_z)
        return "\033" + std::string(1, (char)sym);

    switch (sym) {
    case SDLK_RETURN:    return "\r";
    case SDLK_KP_ENTER:  return "\r";
    case SDLK_BACKSPACE: return "\x7f";
    case SDLK_TAB:       return shift ? "\033[Z" : "\t";
    case SDLK_ESCAPE:    return "\033";
    case SDLK_UP:        return ctrl ? "\033[1;5A" : "\033[A";
    case SDLK_DOWN:      return ctrl ? "\033[1;5B" : "\033[B";
    case SDLK_RIGHT:     return ctrl ? "\033[1;5C" : "\033[C";
    case SDLK_LEFT:      return ctrl ? "\033[1;5D" : "\033[D";
    case SDLK_HOME:      return "\033[H";
    case SDLK_END:       return "\033[F";
    case SDLK_PAGEUP:    return "\033[5~";
    case SDLK_PAGEDOWN:  return "\033[6~";
    case SDLK_INSERT:    return "\033[2~";
    case SDLK_DELETE:    return "\033[3~";
    case SDLK_F1:  return "\033OP";  case SDLK_F2:  return "\033OQ";
    case SDLK_F3:  return "\033OR";  case SDLK_F4:  return "\033OS";
    case SDLK_F5:  return "\033[15~"; case SDLK_F6: return "\033[17~";
    case SDLK_F7:  return "\033[18~"; case SDLK_F8: return "\033[19~";
    case SDLK_F9:  return "\033[20~"; case SDLK_F10:return "\033[21~";
    case SDLK_F11: return "\033[23~"; case SDLK_F12:return "\033[24~";
    default: break;
    }
    return "";
}

// ─────────────────────────────────────────────────────────────
//  Pixel → cell coordinate
// ─────────────────────────────────────────────────────────────
static void pixelToCell(int px, int py, int cellW, int cellH,
                         int cols, int rows, int& col, int& row) {
    col = std::clamp((px - Config::WINDOW_PAD) / cellW, 0, cols - 1);
    row = std::clamp((py - Config::WINDOW_PAD) / cellH, 0, rows - 1);
}

// ─────────────────────────────────────────────────────────────
//  Rebuild font + resize window after zoom.
//  Keeps the terminal at the SAME col×row count — only the
//  window pixel size changes.  The caller must set
//  `suppressNextResize = true` so the SDL_WINDOWEVENT_RESIZED
//  that SDL fires after SetWindowSize doesn't re-resize the grid.
// ─────────────────────────────────────────────────────────────
static bool rebuildFont(FontAtlas& font, float fontSize, float dpiScale,
                         SDL_Window* window, int cols, int rows,
                         int& cellW, int& cellH, int& drawW, int& drawH,
                         Renderer& renderer)
{
    int pixelSize = (int)(fontSize * dpiScale);
    if (!font.load("", pixelSize)) return false;

    cellW = font.cellW();
    cellH = font.cellH();

    // Resize window to exactly fit cols×rows at the new cell size
    int winW = (int)((cols * cellW + Config::WINDOW_PAD * 2) / dpiScale);
    int winH = (int)((rows * cellH + Config::WINDOW_PAD * 2) / dpiScale);
    SDL_SetWindowSize(window, winW, winH);

    // SDL_SetWindowSize is async on some platforms — pump once to flush
    SDL_PumpEvents();
    SDL_GL_GetDrawableSize(window, &drawW, &drawH);
    renderer.resize(drawW, drawH);
    return true;
}

// ─────────────────────────────────────────────────────────────
//  Main
// ─────────────────────────────────────────────────────────────
int main(int argc, char** argv) {
    (void)argc; (void)argv;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        std::cerr << "[sdl] Init: " << SDL_GetError() << "\n"; return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);

    // ── Window + GL context ───────────────────────────────────
    SDL_Window* window = SDL_CreateWindow(
        "Kiro Terminal",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 800, 600,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) { std::cerr << "[sdl] " << SDL_GetError() << "\n"; return 1; }

    SDL_GLContext glCtx = SDL_GL_CreateContext(window);
    if (!glCtx) { std::cerr << "[sdl] GL: " << SDL_GetError() << "\n"; return 1; }
    SDL_GL_MakeCurrent(window, glCtx);
    SDL_GL_SetSwapInterval(1);

    // ── DPI scale ─────────────────────────────────────────────
    int drawW, drawH, winWtmp, winHtmp;
    SDL_GL_GetDrawableSize(window, &drawW, &drawH);
    SDL_GetWindowSize(window, &winWtmp, &winHtmp);
    float dpiScale = (float)drawW / (float)winWtmp;

    // ── Font ──────────────────────────────────────────────────
    FontAtlas font;
    float fontSize = Config::FONT_SIZE;
    int pixelSize  = (int)(fontSize * dpiScale);
    if (!font.load("", pixelSize)) { std::cerr << "Font load failed\n"; return 1; }

    int cellW = font.cellW(), cellH = font.cellH();
    int winW = (int)((Config::INITIAL_COLS * cellW + Config::WINDOW_PAD * 2) / dpiScale);
    int winH = (int)((Config::INITIAL_ROWS * cellH + Config::WINDOW_PAD * 2) / dpiScale);
    SDL_SetWindowSize(window, winW, winH);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_GL_GetDrawableSize(window, &drawW, &drawH);

    // ── Renderer ──────────────────────────────────────────────
    Renderer renderer;
    if (!renderer.init(drawW, drawH)) return 1;

    // ── VT + PTY ──────────────────────────────────────────────
    int cols = Config::INITIAL_COLS, rows = Config::INITIAL_ROWS;
    VTParser vt(cols, rows);

    vt.onTitle = [&](const std::string& title) {
        // Format: "Kiro (ShellTitle)" — empty title resets to just "Kiro"
        std::string wt = title.empty() ? "Kiro" : "Kiro (" + title + ")";
        SDL_SetWindowTitle(window, wt.c_str());
    };

    float bellFlash = 0.f;
    vt.onBell = [&]() { bellFlash = 1.f; };

    PTY pty;
    if (!pty.spawn(cols, rows)) { std::cerr << "PTY spawn failed\n"; return 1; }

    // ── State ─────────────────────────────────────────────────
    bool    running           = true;
    float   cursorPhase       = 0.f;
    Uint32  lastTick          = SDL_GetTicks();
    int     scrollOffset      = 0;
    bool    suppressNextResize = false;  // set after zoom to ignore SDL resize event
    Selection sel;
    Config::CursorShape cursorShape = Config::CursorShape::Bar;

    SDL_StartTextInput();

    // ── Main loop ─────────────────────────────────────────────
    while (running) {

        // ── Read PTY ──────────────────────────────────────────
        {
            char buf[4096];
            int n;
            while ((n = pty.read(buf, sizeof(buf))) > 0)
                vt.feed(buf, n);
            if (n < 0 && !pty.alive()) running = false;
        }

        // ── Events ────────────────────────────────────────────
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {

            case SDL_QUIT:
                running = false;
                break;

            case SDL_WINDOWEVENT:
                if (ev.window.event == SDL_WINDOWEVENT_RESIZED ||
                    ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                    // Ignore the synthetic resize that SDL fires after our own
                    // SDL_SetWindowSize call during zoom — the grid is already correct.
                    if (suppressNextResize) { suppressNextResize = false; break; }

                    SDL_GL_GetDrawableSize(window, &drawW, &drawH);
                    renderer.resize(drawW, drawH);
                    int nc = std::max(1,(drawW-Config::WINDOW_PAD*2)/cellW);
                    int nr = std::max(1,(drawH-Config::WINDOW_PAD*2)/cellH);
                    if (nc!=cols||nr!=rows) {
                        cols=nc; rows=nr;
                        vt.resize(cols,rows);
                        pty.resize(cols,rows);
                    }
                }
                break;

            case SDL_KEYDOWN: {
                SDL_Keymod mod = (SDL_Keymod)ev.key.keysym.mod;
                SDL_Keycode sym = ev.key.keysym.sym;
                bool shift = (mod & KMOD_SHIFT) != 0;
                bool ctrl  = (mod & KMOD_CTRL)  != 0;
                bool gui   = (mod & KMOD_GUI)   != 0;  // Cmd on macOS

                // ── Scrollback navigation ─────────────────────
                if (shift && sym == SDLK_PAGEUP) {
                    scrollOffset = std::min(scrollOffset+rows, vt.scrollbackSize());
                    vt.setScrollOffset(scrollOffset); break;
                }
                if (shift && sym == SDLK_PAGEDOWN) {
                    scrollOffset = std::max(0, scrollOffset-rows);
                    vt.setScrollOffset(scrollOffset); break;
                }
                if (shift && sym == SDLK_HOME) {
                    scrollOffset = vt.scrollbackSize();
                    vt.setScrollOffset(scrollOffset); break;
                }
                if (shift && sym == SDLK_END) {
                    scrollOffset = 0;
                    vt.setScrollOffset(scrollOffset); break;
                }

                // ── Copy  Ctrl+Shift+C  or  Cmd+C ────────────
                if ((ctrl && shift && sym == SDLK_c) ||
                    (gui  && sym == SDLK_c)) {
                    std::string text = sel.getText(vt);
                    if (!text.empty()) clipboardCopy(text);
                    break;
                }

                // ── Paste  Ctrl+Shift+V  or  Cmd+V ───────────
                if ((ctrl && shift && sym == SDLK_v) ||
                    (gui  && sym == SDLK_v)) {
                    std::string text = clipboardPaste();
                    if (!text.empty()) {
                        scrollOffset = 0; vt.setScrollOffset(0);
                        pty.write(text);
                    }
                    break;
                }

                // ── Cursor shape cycle  Ctrl+Shift+Space ──────
                if (ctrl && shift && sym == SDLK_SPACE) {
                    using CS = Config::CursorShape;
                    if      (cursorShape == CS::Bar)       cursorShape = CS::Block;
                    else if (cursorShape == CS::Block)     cursorShape = CS::Underline;
                    else                                   cursorShape = CS::Bar;
                    break;
                }

                // ── Zoom  Cmd++  /  Cmd+-  /  Cmd+0 ──────────
                if (gui && sym == SDLK_EQUALS) {
                    fontSize = std::min(fontSize + Config::FONT_SIZE_STEP, Config::FONT_SIZE_MAX);
                    suppressNextResize = true;
                    rebuildFont(font, fontSize, dpiScale, window, cols, rows,
                                cellW, cellH, drawW, drawH, renderer);
                    break;
                }
                if (gui && sym == SDLK_MINUS) {
                    fontSize = std::max(fontSize - Config::FONT_SIZE_STEP, Config::FONT_SIZE_MIN);
                    suppressNextResize = true;
                    rebuildFont(font, fontSize, dpiScale, window, cols, rows,
                                cellW, cellH, drawW, drawH, renderer);
                    break;
                }
                if (gui && sym == SDLK_0) {
                    fontSize = Config::FONT_SIZE;
                    suppressNextResize = true;
                    rebuildFont(font, fontSize, dpiScale, window, cols, rows,
                                cellW, cellH, drawW, drawH, renderer);
                    break;
                }

                // ── Normal key → PTY ──────────────────────────
                {
                    std::string seq = keyToPTY(ev.key);
                    if (!seq.empty()) {
                        scrollOffset = 0; vt.setScrollOffset(0);
                        sel.clear();
                        pty.write(seq);
                    }
                }
                break;
            }

            case SDL_TEXTINPUT: {
                // Skip if Cmd is held (handled above as shortcut)
                SDL_Keymod mod = SDL_GetModState();
                if (mod & KMOD_GUI) break;
                scrollOffset = 0; vt.setScrollOffset(0);
                sel.clear();
                pty.write(ev.text.text, strlen(ev.text.text));
                break;
            }

            case SDL_MOUSEWHEEL: {
                int delta = -ev.wheel.y * 3;
                scrollOffset = std::clamp(scrollOffset+delta, 0, vt.scrollbackSize());
                vt.setScrollOffset(scrollOffset);
                break;
            }

            case SDL_MOUSEBUTTONDOWN: {
                if (ev.button.button == SDL_BUTTON_LEFT) {
                    SDL_Keymod mod = SDL_GetModState();
                    int col, row;
                    pixelToCell(ev.button.x * (int)dpiScale,
                                ev.button.y * (int)dpiScale,
                                cellW, cellH, cols, rows, col, row);

                    // Cmd+Click → open URL under cursor
                    if (mod & KMOD_GUI) {
                        auto spans = findURLs(vt, row);
                        for (auto& s : spans) {
                            if (col >= s.colStart && col <= s.colEnd) {
                                openURL(s.url);
                                break;
                            }
                        }
                        break;
                    }

                    // Double-click → select word
                    if (ev.button.clicks == 2) {
                        // Find word boundaries
                        int c0 = col, c1 = col;
                        while (c0 > 0) {
                            uint32_t cp = vt.cellAt(c0-1, row).codepoint;
                            if (cp == ' ' || cp == 0) break;
                            --c0;
                        }
                        while (c1 < cols-1) {
                            uint32_t cp = vt.cellAt(c1+1, row).codepoint;
                            if (cp == ' ' || cp == 0) break;
                            ++c1;
                        }
                        sel.begin(c0, row);
                        sel.update(c1, row);
                        sel.finish();
                        clipboardCopy(sel.getText(vt));
                        break;
                    }

                    sel.begin(col, row);
                }
                break;
            }

            case SDL_MOUSEMOTION: {
                if (sel.active) {
                    int col, row;
                    pixelToCell(ev.motion.x * (int)dpiScale,
                                ev.motion.y * (int)dpiScale,
                                cellW, cellH, cols, rows, col, row);
                    sel.update(col, row);
                }
                break;
            }

            case SDL_MOUSEBUTTONUP: {
                if (ev.button.button == SDL_BUTTON_LEFT && sel.active) {
                    int col, row;
                    pixelToCell(ev.button.x * (int)dpiScale,
                                ev.button.y * (int)dpiScale,
                                cellW, cellH, cols, rows, col, row);
                    sel.update(col, row);
                    sel.finish();
                    // Auto-copy on selection complete (like Ghostty / most terminals)
                    if (sel.hasText) clipboardCopy(sel.getText(vt));
                }
                break;
            }

            default: break;
            }
        }

        // ── Tick ──────────────────────────────────────────────
        Uint32 now = SDL_GetTicks();
        float dt = (now - lastTick) / 1000.f;
        lastTick = now;

        cursorPhase += dt * Config::CURSOR_BLINK_HZ;
        if (cursorPhase > 1.f) cursorPhase -= 1.f;

        // Bell flash decay (0.25s)
        bellFlash = std::max(0.f, bellFlash - dt * 4.f);

        // ── Render ────────────────────────────────────────────
        renderer.draw(vt, font, cursorPhase, cursorShape,
                      scrollOffset, sel, bellFlash, drawW, drawH);
        SDL_GL_SwapWindow(window);
    }

    SDL_StopTextInput();
    SDL_GL_DeleteContext(glCtx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
