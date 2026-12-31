#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "gfx/vk.h"

typedef struct FT_FaceRec_* FT_Face;
typedef struct hb_face_t hb_face_t;
typedef struct hb_font_t hb_font_t;
typedef struct hb_buffer_t hb_buffer_t;

namespace gf {

struct TextGlyph {
  float x, y;      // top-left in physical pixels, on the device-pixel grid
  float w, h;
  float u0, v0, u1, v1;
};

// Owns FreeType/HarfBuzz/fontconfig state and a single-channel glyph atlas.
// The primary face follows the web client's body stack (godfield.net:
//   font-family: Meiryo, system-ui, sans-serif)
// resolved the way a browser does - Meiryo only when installed, then the
// desktop UI font (fontconfig's own system-ui alias is skipped: its upstream
// prefer list favours GNOME's Adwaita Sans even under KDE, where browsers
// show the DE's font instead), then the generic sans. The app therefore
// renders with whatever font the web UI renders with on the same machine;
// the bundled variable Roboto is only a last-resort fallback.
//
// Rasterization invariants, particularly important for small text:
//
// 1. Rasterize at native device-pixel size with FreeType light hinting. Light
//    hinting agrees with HarfBuzz's fractional horizontal advances; do not mix
//    fully hinted bitmaps with unhinted advances.
// 2. Pass the absolute physical baseline origin into shaping. A glyph's raster
//    phase depends on that origin, alignment, scroll, stage scale, and DPI.
// 3. Cache the outline rasterization by quarter-pixel x/y phase. A coverage
//    bitmap is tied to the phase at which it was rendered: moving that bitmap
//    to fractional coordinates with bilinear filtering blurs it, while rounding
//    each glyph independently destroys spacing. Quarter phases bound the cache
//    without visible placement error, and advances/kerning remain fractional.
// 4. Draw the resulting quads at integer device coordinates and sample 1:1.
//    Composite the coverage unchanged. Supersampled mip sampling, gamma boosts,
//    and contrast steepening change edge weight and were the source of the old
//    alternating blurry/jagged appearance, not valid substitutes for phases.
class TextEngine {
 public:
  // `bundledFont` (may be empty) is a variable font kept as the last-resort
  // primary face when no system font can be resolved at all.
  bool init(VkRenderer* vk, const std::string& bundledFont, std::string* error);
  void shutdown();
  // Resets the atlas when the previous frame overflowed it. Call once per frame.
  void beginFrame();

  // Shapes and rasterizes text at a physical-pixel baseline origin. Appends
  // device-pixel-aligned glyph quads to `out`. Returns the advance in pixels.
  float shape(std::string_view text, float size, bool bold, float originX, float originY,
              std::vector<TextGlyph>& out);

  float measure(std::string_view text, float size, bool bold);
  float ascent(float size, bool bold);
  float descent(float size, bool bold);
  float lineHeight(float size, bool bold);

  Texture atlasTexture() const { return atlas_; }
  int atlasSize() const { return atlasSize_; }

 private:
  struct Face {
    FT_Face ft = nullptr;
    uint64_t id = 0;
    std::string path;
    int index = 0;
    float varWeight = 0; // variable-font 'wght' this face was pinned to (0 = none)
  };
  struct CachedGlyph {
    int ax = 0, ay = 0, w = 0, h = 0;
    int bearingX = 0, bearingY = 0;
    bool rasterized = false;
  };
  static constexpr int kPhaseCount = 4;
  struct GlyphKey {
    uint32_t face = 0;
    uint32_t scale = 0;
    uint32_t glyph = 0;
    uint8_t phaseX = 0;
    uint8_t phaseY = 0;
    bool operator==(const GlyphKey&) const = default;
  };
  struct GlyphKeyHash {
    size_t operator()(const GlyphKey& key) const noexcept;
  };
  int openFace(const std::string& path, int index, float varWeight = 0);
  int primaryFace(bool bold);
  int faceForCodepoint(uint32_t cp, bool bold);
  // Shapes with HarfBuzz only; when rasterize is false no glyph bitmaps are
  // produced or cached and `out` is ignored (used for measuring).
  float shapeImpl(std::string_view text, float size, bool bold, float originX, float originY,
                  std::vector<TextGlyph>& out, bool rasterize);

  static constexpr int kPad = 2; // zero texels kept around every glyph in the atlas

  VkRenderer* vk_ = nullptr;
  std::string bundledFont_;
  Texture atlas_ = kNoTexture;
  int atlasSize_ = 8192;
  int penX_ = 0, penY_ = 0, rowH_ = 0;
  bool atlasFull_ = false;
  std::vector<Face> faces_;
  std::unordered_map<std::string, int> faceIndex_;
  std::unordered_map<uint64_t, int> cpFace_;
  std::unordered_map<GlyphKey, CachedGlyph, GlyphKeyHash> glyphs_;
  // HarfBuzz objects are cached per (face, scale): creating/destroying them
  // per shaped run dominated text layout cost. Like faces, they live until
  // process exit (bounded by distinct face+size combinations).
  struct HBFont { hb_face_t* face = nullptr; hb_font_t* font = nullptr; };
  std::unordered_map<uint64_t, HBFont> hbFonts_;
  hb_buffer_t* hbBuffer_ = nullptr;
  std::vector<uint8_t> glyphTmp_;
  int primary_[2] = {-1, -1};
  bool hasPrimary_[2] = {false, false};
  void* ftLib_ = nullptr;
};

} // namespace gf
