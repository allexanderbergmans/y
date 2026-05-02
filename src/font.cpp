#include "font.hpp"
#include <iostream>
#include <cstring>
#include <vector>
#include <filesystem>

namespace fs = std::filesystem;

// ─────────────────────────────────────────────────────────────
//  Candidate monospace fonts on macOS / Linux
// ─────────────────────────────────────────────────────────────
static std::vector<std::string> candidateFonts() {
    return {
        // macOS system monospace fonts
        "/System/Library/Fonts/Supplemental/Courier New.ttf",
        "/System/Library/Fonts/Monaco.ttf",
        "/Library/Fonts/JetBrainsMono-Regular.ttf",
        "/Library/Fonts/FiraCode-Regular.ttf",
        // Homebrew / user installed
        "/opt/homebrew/share/fonts/JetBrainsMono-Regular.ttf",
        "/opt/homebrew/share/fonts/FiraCode-Regular.ttf",
        // Linux fallbacks
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
        "/usr/share/fonts/truetype/ubuntu/UbuntuMono-R.ttf",
    };
}

FontAtlas::~FontAtlas() {
    if (texID_) glDeleteTextures(1, &texID_);
    if (face_)  FT_Done_Face(face_);
    if (ft_)    FT_Done_FreeType(ft_);
}

bool FontAtlas::load(const std::string& path, int pixelSize) {
    // ── Tear down any previous state cleanly ─────────────────
    if (texID_) { glDeleteTextures(1, &texID_); texID_ = 0; }
    if (face_)  { FT_Done_Face(face_);  face_ = nullptr; }
    if (ft_)    { FT_Done_FreeType(ft_); ft_  = nullptr; }
    // Reset atlas packing state and glyph cache
    penX_ = penY_ = rowH_ = 0;
    cellW_ = cellH_ = baseline_ = 0;
    cache_.clear();
    if (FT_Init_FreeType(&ft_)) {
        std::cerr << "[font] FreeType init failed\n";
        return false;
    }

    std::string fontPath = path;
    if (fontPath.empty() || !fs::exists(fontPath)) {
        for (auto& c : candidateFonts()) {
            if (fs::exists(c)) { fontPath = c; break; }
        }
    }
    if (fontPath.empty()) {
        std::cerr << "[font] No usable font found\n";
        return false;
    }
    std::cout << "[font] Loading: " << fontPath << "\n";

    if (FT_New_Face(ft_, fontPath.c_str(), 0, &face_)) {
        std::cerr << "[font] Failed to load face: " << fontPath << "\n";
        return false;
    }
    FT_Set_Pixel_Sizes(face_, 0, pixelSize);

    // Measure cell size from ASCII printable range
    int maxW = 0, maxH = 0, maxBearingY = 0;
    for (uint32_t cp = 32; cp < 127; ++cp) {
        if (FT_Load_Char(face_, cp, FT_LOAD_RENDER)) continue;
        auto* g = face_->glyph;
        maxW = std::max(maxW, (int)(g->advance.x >> 6));
        maxH = std::max(maxH, (int)g->bitmap.rows + 2);
        maxBearingY = std::max(maxBearingY, (int)g->bitmap_top);
    }
    cellW_    = maxW;
    cellH_    = (int)(face_->size->metrics.height >> 6);
    if (cellH_ == 0) cellH_ = maxH;
    baseline_ = maxBearingY;

    // Create atlas texture (alpha-only)
    glGenTextures(1, &texID_);
    glBindTexture(GL_TEXTURE_2D, texID_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, texW_, texH_, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    // Pre-cache ASCII
    for (uint32_t cp = 32; cp < 127; ++cp) glyph(cp);

    std::cout << "[font] Cell: " << cellW_ << "x" << cellH_
              << "  baseline=" << baseline_ << "\n";
    return true;
}

const GlyphMetrics* FontAtlas::glyph(uint32_t cp) {
    auto it = cache_.find(cp);
    if (it != cache_.end()) return &it->second;

    GlyphMetrics m{};
    if (!uploadGlyph(cp, m)) return nullptr;
    cache_[cp] = m;
    return &cache_[cp];
}

bool FontAtlas::uploadGlyph(uint32_t cp, GlyphMetrics& out) {
    if (FT_Load_Char(face_, cp, FT_LOAD_RENDER)) return false;
    auto* g = face_->glyph;
    auto& bmp = g->bitmap;

    out.width    = (int)bmp.width;
    out.height   = (int)bmp.rows;
    out.bearingX = (int)g->bitmap_left;
    out.bearingY = (int)g->bitmap_top;
    out.advance  = (int)(g->advance.x >> 6);

    if (out.width == 0 || out.height == 0) {
        // Space / invisible glyph — still valid
        out.u0 = out.v0 = out.u1 = out.v1 = 0;
        return true;
    }

    // Advance pen, wrap row if needed
    if (penX_ + out.width > texW_) {
        penX_  = 0;
        penY_ += rowH_ + 1;
        rowH_  = 0;
    }
    if (penY_ + out.height > texH_) {
        // Atlas full — in a real emulator we'd grow or use multiple pages
        std::cerr << "[font] Atlas full!\n";
        return false;
    }

    glBindTexture(GL_TEXTURE_2D, texID_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0,
                    penX_, penY_, out.width, out.height,
                    GL_RED, GL_UNSIGNED_BYTE, bmp.buffer);
    glBindTexture(GL_TEXTURE_2D, 0);

    out.u0 = (float)penX_              / texW_;
    out.v0 = (float)penY_              / texH_;
    out.u1 = (float)(penX_ + out.width)  / texW_;
    out.v1 = (float)(penY_ + out.height) / texH_;

    rowH_  = std::max(rowH_, out.height);
    penX_ += out.width + 1;
    return true;
}

void FontAtlas::bind(int unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, texID_);
}
