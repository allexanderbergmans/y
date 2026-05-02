#include "renderer.hpp"
#include "config.hpp"
#include <iostream>
#include <vector>
#include <cmath>
#include <algorithm>

// ═════════════════════════════════════════════════════════════
//  GLSL Sources
// ═════════════════════════════════════════════════════════════

static const char* VERT_BG = R"(
#version 330 core
layout(location=0) in vec2 aPos;
layout(location=1) in vec4 aColor;
out vec4 vColor;
uniform vec2 uVP;
void main() {
    vec2 ndc = (aPos / uVP) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vColor = aColor;
}
)";
static const char* FRAG_BG = R"(
#version 330 core
in vec4 vColor; out vec4 fragColor;
void main() { fragColor = vColor; }
)";

static const char* VERT_GLYPH = R"(
#version 330 core
layout(location=0) in vec2 aPos;
layout(location=1) in vec2 aUV;
layout(location=2) in vec4 aColor;
out vec2 vUV; out vec4 vColor;
uniform vec2 uVP;
void main() {
    vec2 ndc = (aPos / uVP) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUV = aUV; vColor = aColor;
}
)";
// Gamma-correct glyph alpha for crisp text
static const char* FRAG_GLYPH = R"(
#version 330 core
in vec2 vUV; in vec4 vColor;
out vec4 fragColor;
uniform sampler2D uAtlas;
void main() {
    float cov = texture(uAtlas, vUV).r;
    float lin = pow(cov, 1.0 / 2.2);
    fragColor = vec4(vColor.rgb, vColor.a * lin);
}
)";

static const char* VERT_POST = R"(
#version 330 core
layout(location=0) in vec2 aPos;
layout(location=1) in vec2 aUV;
out vec2 vUV;
void main() { gl_Position = vec4(aPos, 0.0, 1.0); vUV = aUV; }
)";
static const char* FRAG_POST = R"(
#version 330 core
in vec2 vUV; out vec4 fragColor;
uniform sampler2D uScene;
uniform float uVignette;
uniform float uScanlines;
uniform vec2  uVP;
void main() {
    vec4 col = texture(uScene, vUV);
    if (uVignette > 0.0) {
        vec2 uv = vUV * 2.0 - 1.0;
        float d = dot(uv, uv);
        col.rgb *= clamp(1.0 - d * uVignette, 0.0, 1.0);
    }
    if (uScanlines > 0.5) {
        float line = mod(floor(vUV.y * uVP.y), 2.0);
        col.rgb *= mix(1.0, 0.96, line);
    }
    fragColor = col;
}
)";

// ═════════════════════════════════════════════════════════════
//  Shader helpers
// ═════════════════════════════════════════════════════════════
GLuint Renderer::compileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[512]; glGetShaderInfoLog(s, 512, nullptr, log); std::cerr << "[gl] " << log << "\n"; }
    return s;
}
GLuint Renderer::linkProgram(GLuint vs, GLuint fs) {
    GLuint p = glCreateProgram();
    glAttachShader(p, vs); glAttachShader(p, fs); glLinkProgram(p);
    GLint ok; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[512]; glGetProgramInfoLog(p, 512, nullptr, log); std::cerr << "[gl] " << log << "\n"; }
    glDeleteShader(vs); glDeleteShader(fs);
    return p;
}

// ═════════════════════════════════════════════════════════════
//  Batch helpers
// ═════════════════════════════════════════════════════════════
void Renderer::pushQuad(std::vector<float>& v,
                         float x, float y, float w, float h, const Color& c) {
    float r=c.r,g=c.g,b=c.b,a=c.a, x2=x+w, y2=y+h;
    float q[]={ x,y,r,g,b,a, x2,y,r,g,b,a, x,y2,r,g,b,a,
                x2,y,r,g,b,a, x2,y2,r,g,b,a, x,y2,r,g,b,a };
    for(float f:q) v.push_back(f);
}
void Renderer::pushGlyphQuad(std::vector<float>& v,
                               float x,float y,float w,float h,
                               float u0,float v0,float u1,float v1,const Color& c) {
    float r=c.r,g=c.g,b=c.b,a=c.a, x2=x+w, y2=y+h;
    float q[]={ x,y,u0,v0,r,g,b,a, x2,y,u1,v0,r,g,b,a, x,y2,u0,v1,r,g,b,a,
                x2,y,u1,v0,r,g,b,a, x2,y2,u1,v1,r,g,b,a, x,y2,u0,v1,r,g,b,a };
    for(float f:q) v.push_back(f);
}
void Renderer::flushBg(std::vector<float>& v, int vpW, int vpH) {
    if(v.empty()) return;
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, v.size()*sizeof(float), v.data(), GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,6*sizeof(float),(void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1,4,GL_FLOAT,GL_FALSE,6*sizeof(float),(void*)(2*sizeof(float)));
    glUseProgram(bgProg_);
    glUniform2f(glGetUniformLocation(bgProg_,"uVP"),(float)vpW,(float)vpH);
    glDrawArrays(GL_TRIANGLES,0,(GLsizei)(v.size()/6));
    glBindVertexArray(0); v.clear();
}
void Renderer::flushGlyph(std::vector<float>& v, FontAtlas& font, int vpW, int vpH) {
    if(v.empty()) return;
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, v.size()*sizeof(float), v.data(), GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)(2*sizeof(float)));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)(4*sizeof(float)));
    glUseProgram(glyphProg_);
    glUniform2f(glGetUniformLocation(glyphProg_,"uVP"),(float)vpW,(float)vpH);
    glUniform1i(glGetUniformLocation(glyphProg_,"uAtlas"),0);
    font.bind(0);
    glDrawArrays(GL_TRIANGLES,0,(GLsizei)(v.size()/8));
    glBindVertexArray(0); v.clear();
}

// ═════════════════════════════════════════════════════════════
//  FBO
// ═════════════════════════════════════════════════════════════
bool Renderer::initFBO(int w, int h) {
    destroyFBO();
    fboW_=w; fboH_=h;
    glGenFramebuffers(1,&fbo_); glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
    glGenTextures(1,&fboTex_); glBindTexture(GL_TEXTURE_2D,fboTex_);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,fboTex_,0);
    bool ok=(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glBindFramebuffer(GL_FRAMEBUFFER,0); glBindTexture(GL_TEXTURE_2D,0);
    if(!quadVao_) {
        float quad[]={ -1,-1,0,0, 1,-1,1,0, -1,1,0,1, 1,-1,1,0, 1,1,1,1, -1,1,0,1 };
        glGenVertexArrays(1,&quadVao_); glGenBuffers(1,&quadVbo_);
        glBindVertexArray(quadVao_); glBindBuffer(GL_ARRAY_BUFFER,quadVbo_);
        glBufferData(GL_ARRAY_BUFFER,sizeof(quad),quad,GL_STATIC_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,4*sizeof(float),(void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,4*sizeof(float),(void*)(2*sizeof(float)));
        glBindVertexArray(0);
    }
    return ok;
}
void Renderer::destroyFBO() {
    if(fboTex_){glDeleteTextures(1,&fboTex_);fboTex_=0;}
    if(fbo_){glDeleteFramebuffers(1,&fbo_);fbo_=0;}
}

// ═════════════════════════════════════════════════════════════
//  Init / cleanup / resize
// ═════════════════════════════════════════════════════════════
bool Renderer::init(int vpW, int vpH) {
    vpW_=vpW; vpH_=vpH;
    bgProg_    = linkProgram(compileShader(GL_VERTEX_SHADER,VERT_BG),   compileShader(GL_FRAGMENT_SHADER,FRAG_BG));
    glyphProg_ = linkProgram(compileShader(GL_VERTEX_SHADER,VERT_GLYPH),compileShader(GL_FRAGMENT_SHADER,FRAG_GLYPH));
    postProg_  = linkProgram(compileShader(GL_VERTEX_SHADER,VERT_POST), compileShader(GL_FRAGMENT_SHADER,FRAG_POST));
    glGenVertexArrays(1,&vao_); glGenBuffers(1,&vbo_);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    if(Config::VIGNETTE_STR>0.f||Config::SCANLINES) initFBO(vpW,vpH);
    return true;
}
Renderer::~Renderer() {
    destroyFBO();
    if(quadVao_) glDeleteVertexArrays(1,&quadVao_);
    if(quadVbo_) glDeleteBuffers(1,&quadVbo_);
    if(vao_)     glDeleteVertexArrays(1,&vao_);
    if(vbo_)     glDeleteBuffers(1,&vbo_);
    if(bgProg_)    glDeleteProgram(bgProg_);
    if(glyphProg_) glDeleteProgram(glyphProg_);
    if(postProg_)  glDeleteProgram(postProg_);
}
void Renderer::resize(int vpW, int vpH) {
    vpW_=vpW; vpH_=vpH;
    glViewport(0,0,vpW,vpH);
    if(Config::VIGNETTE_STR>0.f||Config::SCANLINES) initFBO(vpW,vpH);
}

// ═════════════════════════════════════════════════════════════
//  Main draw
// ═════════════════════════════════════════════════════════════
void Renderer::draw(const VTParser& vt, FontAtlas& font,
                    float cursorPhase, Config::CursorShape cursorShape,
                    int scrollOffset, const Selection& sel,
                    float bellFlash, int vpW, int vpH)
{
    bool usePost = (Config::VIGNETTE_STR>0.f||Config::SCANLINES) && fbo_;
    if(usePost){ glBindFramebuffer(GL_FRAMEBUFFER,fbo_); glViewport(0,0,fboW_,fboH_); }

    auto bg = Color::fromPacked(Config::Palette::BG);
    glClearColor(bg.r,bg.g,bg.b,1.f); glClear(GL_COLOR_BUFFER_BIT);

    drawBackgrounds(vt, font, scrollOffset, sel, vpW, vpH);
    drawGlyphs(vt, font, scrollOffset, vpW, vpH);
    drawURLUnderlines(vt, font, scrollOffset, vpW, vpH);
    drawCursor(vt, font, cursorPhase, cursorShape, vpW, vpH);
    drawScrollbackIndicator(scrollOffset, vpW, vpH);

    {
        float target = (scrollOffset>0) ? Config::SCROLLBAR_FADE : 0.f;
        sbAlpha_ += (target - sbAlpha_) * 0.12f;
        if(sbAlpha_>0.01f) drawScrollbar(vt, sbAlpha_, vpW, vpH);
    }

    if(bellFlash > 0.f) drawBellFlash(bellFlash, vpW, vpH);

    if(usePost){
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(0,0,vpW,vpH);
        drawPostProcess(vpW,vpH);
    }
}

// ═════════════════════════════════════════════════════════════
//  Pass 1 — Backgrounds + selection highlight
// ═════════════════════════════════════════════════════════════
void Renderer::drawBackgrounds(const VTParser& vt, FontAtlas& font,
                                int scrollOffset, const Selection& sel,
                                int vpW, int vpH)
{
    int cw=font.cellW(), ch=font.cellH(), pad=Config::WINDOW_PAD;
    int rows=vt.rows(), cols=vt.cols(), sbSize=vt.scrollbackSize();
    Color defaultBg = Color::fromPacked(Config::Palette::BG);
    Color selColor  = Color::fromPacked(Config::Palette::SELECTION);

    std::vector<float> v;
    v.reserve(rows*cols*36);

    for(int row=0; row<rows; ++row) {
        for(int col=0; col<cols; ++col) {
            const Cell* cell = getCell(vt,col,row,scrollOffset,sbSize);
            if(!cell) continue;

            float px = pad+col*cw, py = pad+row*ch;

            // Selection highlight (drawn on top of bg)
            if(sel.cellSelected(col, row)) {
                pushQuad(v, px, py, cw, ch, selColor);
                continue;
            }

            Color bg = cell->reverse ? cell->fg : cell->bg;
            if(std::abs(bg.r-defaultBg.r)<0.001f &&
               std::abs(bg.g-defaultBg.g)<0.001f &&
               std::abs(bg.b-defaultBg.b)<0.001f) continue;
            pushQuad(v, px, py, cw, ch, bg);
        }
    }
    flushBg(v, vpW, vpH);
}

// ═════════════════════════════════════════════════════════════
//  Pass 2 — Glyphs
// ═════════════════════════════════════════════════════════════
void Renderer::drawGlyphs(const VTParser& vt, FontAtlas& font,
                           int scrollOffset, int vpW, int vpH)
{
    int cw=font.cellW(), ch=font.cellH(), pad=Config::WINDOW_PAD;
    int rows=vt.rows(), cols=vt.cols(), sbSize=vt.scrollbackSize();
    std::vector<float> gv, uv;
    gv.reserve(rows*cols*48);

    for(int row=0; row<rows; ++row) {
        for(int col=0; col<cols; ++col) {
            const Cell* cell = getCell(vt,col,row,scrollOffset,sbSize);
            if(!cell) continue;
            uint32_t cp = cell->codepoint;
            if(cp==' '||cp==0) continue;
            const GlyphMetrics* gm = font.glyph(cp);
            if(!gm||gm->width==0) continue;

            Color fg = cell->reverse ? cell->bg : cell->fg;
            float cellX=pad+col*cw, cellY=pad+row*ch;
            float gx=cellX+gm->bearingX, gy=cellY+font.baseline()-gm->bearingY;
            pushGlyphQuad(gv, gx,gy,(float)gm->width,(float)gm->height,
                          gm->u0,gm->v0,gm->u1,gm->v1, fg);
            if(cell->underline)
                pushQuad(uv, cellX, cellY+ch-2.f, (float)cw, 1.5f, fg);
        }
    }
    flushGlyph(gv, font, vpW, vpH);
    flushBg(uv, vpW, vpH);
}

// ═════════════════════════════════════════════════════════════
//  Pass 3 — URL underlines
// ═════════════════════════════════════════════════════════════
void Renderer::drawURLUnderlines(const VTParser& vt, FontAtlas& font,
                                  int scrollOffset, int vpW, int vpH)
{
    if(scrollOffset > 0) return;  // only on live view for now
    int cw=font.cellW(), ch=font.cellH(), pad=Config::WINDOW_PAD;
    Color urlCol = Color::fromPacked(Config::Palette::URL_UNDERLINE);
    urlCol.a = 0.85f;

    std::vector<float> v;
    for(int row=0; row<vt.rows(); ++row) {
        auto spans = findURLs(vt, row);
        for(auto& s : spans) {
            float x = pad + s.colStart * cw;
            float y = pad + row * ch + ch - 2.f;
            float w = (s.colEnd - s.colStart + 1) * cw;
            pushQuad(v, x, y, w, 1.5f, urlCol);
        }
    }
    flushBg(v, vpW, vpH);
}

// ═════════════════════════════════════════════════════════════
//  Pass 4 — Cursor (bar / block / underline)
// ═════════════════════════════════════════════════════════════
void Renderer::drawCursor(const VTParser& vt, FontAtlas& font,
                           float phase, Config::CursorShape shape,
                           int vpW, int vpH)
{
    if(!vt.cursorVisible()) return;
    int cx=vt.cursorCol(), cy=vt.cursorRow();
    if(cx>=vt.cols()||cy>=vt.rows()) return;

    int cw=font.cellW(), ch=font.cellH(), pad=Config::WINDOW_PAD;

    // Smooth cosine blink
    float alpha = std::clamp(1.6f*(0.5f+0.5f*std::cos(phase*2.f*3.14159f))-0.3f, 0.f, 1.f);

    Color cc = Color::fromPacked(Config::Palette::CURSOR);
    cc.a = alpha;

    float px=pad+cx*cw, py=pad+cy*ch;
    std::vector<float> v;

    switch(shape) {
    case Config::CursorShape::Bar: {
        float bw = Config::CURSOR_BAR_W;
        pushQuad(v, px, py, bw, (float)ch, cc);
        Color glow=cc; glow.a*=0.22f;
        pushQuad(v, px, py, bw*3.f, (float)ch, glow);
        break;
    }
    case Config::CursorShape::Block: {
        // Filled block at reduced alpha so text shows through
        Color block=cc; block.a*=0.45f;
        pushQuad(v, px, py, (float)cw, (float)ch, block);
        // Bright left edge
        pushQuad(v, px, py, 1.5f, (float)ch, cc);
        break;
    }
    case Config::CursorShape::Underline: {
        float uh = std::max(2.f, ch*0.12f);
        pushQuad(v, px, py+ch-uh, (float)cw, uh, cc);
        Color glow=cc; glow.a*=0.2f;
        pushQuad(v, px, py+ch-uh*2.f, (float)cw, uh*2.f, glow);
        break;
    }
    }
    flushBg(v, vpW, vpH);
}

// ═════════════════════════════════════════════════════════════
//  Pass 5 — Scrollback indicator
// ═════════════════════════════════════════════════════════════
void Renderer::drawScrollbackIndicator(int scrollOffset, int vpW, int vpH)
{
    if(scrollOffset==0) return;
    Color c = Color::fromPacked(Config::Palette::SCROLLBACK_BAR);
    c.a = 0.7f;
    std::vector<float> v;
    pushQuad(v, 0.f, 0.f, (float)vpW, 2.f, c);
    flushBg(v, vpW, vpH);
}

// ═════════════════════════════════════════════════════════════
//  Pass 6 — Scrollbar
// ═════════════════════════════════════════════════════════════
void Renderer::drawScrollbar(const VTParser& vt, float alpha, int vpW, int vpH)
{
    int sbSize=vt.scrollbackSize();
    if(sbSize==0) return;
    int totalRows=sbSize+vt.rows();
    float barW=Config::SCROLLBAR_W, barX=vpW-barW-Config::SCROLLBAR_PAD;
    float trackH=(float)vpH-8.f;
    float thumbH=std::max(24.f, trackH*(float)vt.rows()/(float)totalRows);
    float frac=1.f-(float)vt.scrollOffset()/(float)sbSize;
    float thumbY=4.f+frac*(trackH-thumbH);

    std::vector<float> v;
    pushQuad(v, barX, 4.f, barW, trackH, Color(0.4f,0.4f,0.5f,alpha*0.15f));
    pushQuad(v, barX, thumbY, barW, thumbH, Color(0.65f,0.68f,0.85f,alpha));
    flushBg(v, vpW, vpH);
}

// ═════════════════════════════════════════════════════════════
//  Pass 7 — Bell flash
// ═════════════════════════════════════════════════════════════
void Renderer::drawBellFlash(float flash, int vpW, int vpH)
{
    // flash: 1.0 = full, decays to 0 in main loop
    Color c = Color::fromPacked(Config::Palette::BELL_FLASH);
    c.a = flash * 0.35f;
    std::vector<float> v;
    pushQuad(v, 0.f, 0.f, (float)vpW, (float)vpH, c);
    flushBg(v, vpW, vpH);
}

// ═════════════════════════════════════════════════════════════
//  Pass 8 — Post-process
// ═════════════════════════════════════════════════════════════
void Renderer::drawPostProcess(int vpW, int vpH)
{
    glUseProgram(postProg_);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,fboTex_);
    glUniform1i(glGetUniformLocation(postProg_,"uScene"),0);
    glUniform1f(glGetUniformLocation(postProg_,"uVignette"),Config::VIGNETTE_STR);
    glUniform1f(glGetUniformLocation(postProg_,"uScanlines"),Config::SCANLINES?1.f:0.f);
    glUniform2f(glGetUniformLocation(postProg_,"uVP"),(float)vpW,(float)vpH);
    glBindVertexArray(quadVao_);
    glDrawArrays(GL_TRIANGLES,0,6);
    glBindVertexArray(0);
}

// ═════════════════════════════════════════════════════════════
//  Cell lookup
// ═════════════════════════════════════════════════════════════
const Cell* Renderer::getCell(const VTParser& vt, int col, int row,
                               int scrollOffset, int sbSize) const
{
    if(scrollOffset>0) {
        int sbRow=sbSize-scrollOffset+row;
        if(sbRow>=0&&sbRow<sbSize) {
            const auto& sbr=vt.scrollbackRow(sbRow);
            if(col<(int)sbr.size()) return &sbr[col];
        }
    }
    if(col<vt.cols()&&row<vt.rows()) return &vt.cellAt(col,row);
    return nullptr;
}
