#pragma once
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
  float x, y;      // top-left relative to text origin (origin = left, baseline)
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
// Default glyph pipeline ("super"): rasterized at `supersample_` times the
// on-screen pixel size (unhinted) and placed at fractional pen positions,
// so bilinear downsampling in the shader produces browser-style grayscale
// coverage instead of snapped, jittery glyphs. The "light" modes rasterize
// 1:1 with FreeType light hinting for A/B comparison.
class TextEngine {
 public:
  // `bundledFont` (may be empty) is a variable font kept as the last-resort
  // primary face when no system font can be resolved at all.
  bool init(VkRenderer* vk, const std::string& bundledFont, std::string* error);
  void shutdown();
  // Resets the atlas when the previous frame overflowed it. Call once per frame.
  void beginFrame();

  // Shapes and rasterizes text. Appends glyph quads to `out` (positions relative to pen at baseline).
  // Returns the advance width in pixels.
  float shape(std::string_view text, float size, bool bold, std::vector<TextGlyph>& out);

  float measure(std::string_view text, float size, bool bold);
  float ascent(float size, bool bold);
  float descent(float size, bool bold);
  float lineHeight(float size, bool bold);

  Texture atlasTexture() const { return atlas_; }
  int atlasSize() const { return atlasSize_; }

  // Rendering mode (GODFIELD_TEXT_MODE): plainCoverage selects the shader's
  // uncorrected coverage path used by the 1:1 light-hinted modes, and
  // snapGlyphs turns on whole-pixel glyph placement for light-snap.
  bool plainCoverage() const { return mode_ != Mode::Super; }
  bool snapGlyphs() const { return mode_ == Mode::LightSnap; }
  const char* modeName() const {
    return mode_ == Mode::Super ? "super" : mode_ == Mode::Light ? "light" : "light-snap";
  }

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
    float bearingX = 0, bearingY = 0, advance = 0;
    bool empty = true;
    bool rasterized = false;
  };
  int openFace(const std::string& path, int index, float varWeight = 0);
  int primaryFace(bool bold);
  int faceForCodepoint(uint32_t cp, bool bold);
  // Shapes with HarfBuzz only; when rasterize is false no glyph bitmaps are
  // produced or cached and `out` is ignored (used for measuring).
  float shapeImpl(std::string_view text, float size, bool bold, std::vector<TextGlyph>& out, bool rasterize);

  // Rendering mode, from GODFIELD_TEXT_MODE at init (default "super").
  // Super: 4x supersampled unhinted glyphs, mip-biased sampling, mask-gamma
  //   correction in the shader (browser-parity default).
  // Light: 1:1 device-size glyphs with FreeType light hinting (the engine
  //   SDL_ttf's TTF_HINTING_LIGHT drives), plain coverage, fractional pens.
  // LightSnap: Light with glyph quads snapped to whole device pixels.
  enum class Mode { Super, Light, LightSnap };
  Mode mode_ = Mode::Super;
  int supersample_ = 4; // atlas texels per screen pixel for the current mode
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
  std::unordered_map<uint64_t, CachedGlyph> glyphs_;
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
