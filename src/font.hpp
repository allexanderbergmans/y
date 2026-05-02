#pragma once
#include <string>
#include <unordered_map>
#include <vector>
#include <cstdint>

// FreeType
#include <ft2build.h>
#include FT_FREETYPE_H

// OpenGL via macOS framework
#include <OpenGL/gl3.h>

// ─────────────────────────────────────────────────────────────
//  Glyph atlas — packs glyphs into a single GL_TEXTURE_2D
//  Each glyph is stored as an 8-bit alpha channel.
// ─────────────────────────────────────────────────────────────

struct GlyphMetrics {
    // UV coords in atlas (0..1)
    float u0, v0, u1, v1;
    // Pixel dimensions
    int   width, height;
    // Bearing (offset from cursor baseline)
    int   bearingX, bearingY;
    // Advance (how far to move cursor)
    int   advance;
};

class FontAtlas {
public:
    FontAtlas() = default;
    ~FontAtlas();

    // Load a font file at the given pixel size.
    // Falls back to a system monospace if path is empty.
    bool load(const std::string& path, int pixelSize);

    // Get or rasterize a glyph. Returns nullptr if not renderable.
    const GlyphMetrics* glyph(uint32_t codepoint);

    // Cell dimensions (max advance / line height)
    int cellW() const { return cellW_; }
    int cellH() const { return cellH_; }
    int baseline() const { return baseline_; }

    // Bind the atlas texture to the given texture unit
    void bind(int unit = 0) const;

    GLuint textureID() const { return texID_; }

private:
    FT_Library  ft_   = nullptr;
    FT_Face     face_ = nullptr;

    GLuint texID_  = 0;
    int    texW_   = 2048;
    int    texH_   = 2048;
    int    penX_   = 0;
    int    penY_   = 0;
    int    rowH_   = 0;

    int cellW_    = 0;
    int cellH_    = 0;
    int baseline_ = 0;

    std::unordered_map<uint32_t, GlyphMetrics> cache_;

    bool uploadGlyph(uint32_t cp, GlyphMetrics& out);
    void growAtlas();
};
