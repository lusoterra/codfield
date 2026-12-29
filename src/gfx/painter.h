#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "gfx/text.h"
#include "gfx/vk.h"

namespace gf {

enum class Align { Left, Center, Right };

class Painter {
 public:
  bool init(VkRenderer* vk, TextEngine* text, std::string* error);
  void beginFrame();
  void setTransform(float scale, float originX, float originY);
  float scale() const { return scale_; }
  float originX() const { return originX_; }
  float originY() const { return originY_; }
  float toDesignX(float px) const { return (px - originX_) / scale_; }
  float toDesignY(float py) const { return (py - originY_) / scale_; }

  void rect(float x, float y, float w, float h, Color color, float radius = 0, float border = 0, Color borderColor = Color(0, 0, 0, 0));
  void shadow(float x, float y, float w, float h, float radius, float blur, Color color);
  void image(Texture tex, float x, float y, float w, float h, Color tint = Color(1, 1, 1, 1));
  void icon(Texture tex, float x, float y, float w, float h, Color color = Color(1, 1, 1, 1)) { image(tex, x, y, w, h, color); }

  // y is the top of the line box. lh is line height in design px (0 = normal).
  // Returns the total height consumed.
  float text(std::string_view s, float x, float y, float size, bool bold, Color color, float lh = 0,
             Align align = Align::Left, float boxW = 0, bool fit = false, bool wrap = false,
             Color outline = Color(0, 0, 0, 0), float outlineWidth = 1.0f);
  float measure(std::string_view s, float size, bool bold);
  float fitSize(std::string_view s, float size, bool bold, float boxW);

  void pushClip(float x, float y, float w, float h);
  void popClip();

 private:
  void applyScissor();
  void emitRounded(float x, float y, float w, float h, float radius, float border, Color color, Color borderColor, float mode, float softness, bool expand);
  void emitQuad(Texture tex, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Color tint);
  float drawLine(std::string_view line, float x, float y, float size, bool bold, Color color, float lh, Align align, float boxW);
  void wrapLines(std::string_view s, float size, bool bold, float maxW, std::vector<std::string>& out);

  VkRenderer* vk_ = nullptr;
  TextEngine* text_ = nullptr;
  Texture white_ = kNoTexture;
  float scale_ = 1, originX_ = 0, originY_ = 0;
  std::vector<Rect> clips_;
  std::vector<TextGlyph> glyphScratch_; // reused by drawLine (no per-label alloc)
  Rect appliedScissor_{};
  bool appliedScissorValid_ = false;
};

} // namespace gf
