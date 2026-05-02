#pragma once
#include "font.hpp"
#include "vt.hpp"
#include "color.hpp"
#include "selection.hpp"
#include "config.hpp"
#include <OpenGL/gl3.h>
#include <vector>

// ─────────────────────────────────────────────────────────────
//  OpenGL renderer
//
//  Passes (in order):
//   1. Background quads       — cell bg colors + selection highlight
//   2. Glyph quads            — font atlas, gamma-correct alpha
//   3. Cursor                 — bar / block / underline with smooth blink
//   4. URL underlines         — blue underline on detected URLs
//   5. Decorations            — scrollback indicator
//   6. Scrollbar              — fades in when scrolled
//   7. Bell flash             — full-screen pink overlay on bell
//   8. Post-process           — vignette overlay
// ─────────────────────────────────────────────────────────────
class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    bool init(int viewportW, int viewportH);
    void resize(int viewportW, int viewportH);

    // cursorPhase: 0.0–1.0 smooth blink phase
    // cursorShape: bar / block / underline
    // bellFlash:   0.0 = none, 1.0 = full flash (decays in main loop)
    void draw(const VTParser&      vt,
              FontAtlas&           font,
              float                cursorPhase,
              Config::CursorShape  cursorShape,
              int                  scrollOffset,
              const Selection&     sel,
              float                bellFlash,
              int                  viewportW,
              int                  viewportH);

private:
    // ── Programs ─────────────────────────────────────────────
    GLuint bgProg_    = 0;
    GLuint glyphProg_ = 0;
    GLuint postProg_  = 0;

    // ── Geometry ─────────────────────────────────────────────
    GLuint vao_ = 0, vbo_ = 0;
    int    vpW_ = 0, vpH_ = 0;

    // ── Post-process FBO ─────────────────────────────────────
    GLuint fbo_     = 0;
    GLuint fboTex_  = 0;
    GLuint quadVao_ = 0, quadVbo_ = 0;
    int    fboW_    = 0, fboH_    = 0;

    // ── Scrollbar fade ────────────────────────────────────────
    float sbAlpha_ = 0.f;

    // ── Helpers ──────────────────────────────────────────────
    GLuint compileShader(GLenum type, const char* src);
    GLuint linkProgram(GLuint vs, GLuint fs);
    bool   initFBO(int w, int h);
    void   destroyFBO();

    // ── Draw sub-passes ──────────────────────────────────────
    void drawBackgrounds(const VTParser& vt, FontAtlas& font,
                         int scrollOffset, const Selection& sel,
                         int vpW, int vpH);
    void drawGlyphs(const VTParser& vt, FontAtlas& font,
                    int scrollOffset, int vpW, int vpH);
    void drawURLUnderlines(const VTParser& vt, FontAtlas& font,
                           int scrollOffset, int vpW, int vpH);
    void drawCursor(const VTParser& vt, FontAtlas& font,
                    float phase, Config::CursorShape shape, int vpW, int vpH);
    void drawScrollbar(const VTParser& vt, float alpha, int vpW, int vpH);
    void drawScrollbackIndicator(int scrollOffset, int vpW, int vpH);
    void drawBellFlash(float flash, int vpW, int vpH);
    void drawPostProcess(int vpW, int vpH);

    // ── Batch helpers ─────────────────────────────────────────
    static void pushQuad(std::vector<float>& v,
                         float x, float y, float w, float h, const Color& c);
    static void pushGlyphQuad(std::vector<float>& v,
                               float x, float y, float w, float h,
                               float u0, float v0, float u1, float v1,
                               const Color& c);
    void flushBg(std::vector<float>& v, int vpW, int vpH);
    void flushGlyph(std::vector<float>& v, FontAtlas& font, int vpW, int vpH);

    // Cell lookup (live or scrollback)
    const Cell* getCell(const VTParser& vt, int col, int row,
                        int scrollOffset, int sbSize) const;
};
