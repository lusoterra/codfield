#include "gfx/painter.h"

#include <algorithm>
#include <cmath>

namespace gf {

bool Painter::init(VkRenderer* vk, TextEngine* text, std::string* error) {
  vk_ = vk;
  text_ = text;
  const uint8_t white[4] = {255, 255, 255, 255};
  white_ = vk_->createTextureRGBA(white, 1, 1);
  if (white_ == kNoTexture) { if (error) *error = "white texture failed"; return false; }
  return true;
}

void Painter::beginFrame() {
  clips_.clear();
  scale_ = 1; originX_ = 0; originY_ = 0;
  appliedScissorValid_ = false;
  if (text_) text_->beginFrame();
}

void Painter::setTransform(float scale, float originX, float originY) {
  scale_ = scale; originX_ = originX; originY_ = originY;
  appliedScissorValid_ = false;
}

void Painter::applyScissor() {
  Rect r{0, 0, vk_->extent().width / scale_, vk_->extent().height / scale_};
  if (!clips_.empty()) r = clips_.back();
  Rect physical{originX_ + r.x * scale_, originY_ + r.y * scale_, r.w * scale_, r.h * scale_};
  if (appliedScissorValid_ && physical.x == appliedScissor_.x && physical.y == appliedScissor_.y &&
      physical.w == appliedScissor_.w && physical.h == appliedScissor_.h)
    return;
  appliedScissor_ = physical;
  appliedScissorValid_ = true;
  vk_->setScissor(physical);
}

void Painter::pushClip(float x, float y, float w, float h) {
  Rect r{x, y, w, h};
  if (!clips_.empty()) {
    const Rect& c = clips_.back();
    float x0 = std::max(c.x, r.x), y0 = std::max(c.y, r.y);
    float x1 = std::min(c.x + c.w, r.x + r.w), y1 = std::min(c.y + c.h, r.y + r.h);
    r = {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
  }
  clips_.push_back(r);
  applyScissor();
}

void Painter::popClip() {
  if (!clips_.empty()) clips_.pop_back();
  applyScissor();
}

void Painter::emitQuad(Texture tex, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Color tint) {
  float px0 = originX_ + x0 * scale_, py0 = originY_ + y0 * scale_;
  float px1 = originX_ + x1 * scale_, py1 = originY_ + y1 * scale_;
  Vertex v[6];
  auto set = [&](Vertex& a, float x, float y, float u, float vv) {
    a = Vertex{};
    a.x = x; a.y = y; a.u = u; a.v = vv;
    a.r = tint.r; a.g = tint.g; a.b = tint.b; a.a = tint.a;
  };
  set(v[0], px0, py0, u0, v0);
  set(v[1], px1, py0, u1, v0);
  set(v[2], px1, py1, u1, v1);
  set(v[3], px0, py0, u0, v0);
  set(v[4], px1, py1, u1, v1);
  set(v[5], px0, py1, u0, v1);
  applyScissor();
  vk_->draw(tex, v, 6);
}

void Painter::emitRounded(float x, float y, float w, float h, float radius, float border, Color color, Color borderColor,
                          float mode, float softness, bool expand) {
  float pad = expand ? std::max(1.5f, softness) : 0.0f;
  float px0 = originX_ + x * scale_ - pad;
  float py0 = originY_ + y * scale_ - pad;
  float px1 = originX_ + (x + w) * scale_ + pad;
  float py1 = originY_ + (y + h) * scale_ + pad;
  float cx = (px0 + px1) * 0.5f, cy = (py0 + py1) * 0.5f;
  float hx = w * scale_ * 0.5f, hy = h * scale_ * 0.5f;
  float rad = radius * scale_;
  float bd = border * scale_;
  Vertex v[6];
  auto set = [&](Vertex& a, float px, float py) {
    a = Vertex{};
    a.x = px; a.y = py;
    a.lx = px - cx; a.ly = py - cy; a.hx = hx; a.hy = hy;
    a.mode = mode; a.radius = rad; a.border = bd; a.softness = softness;
    a.r = color.r; a.g = color.g; a.b = color.b; a.a = color.a;
    a.r2 = borderColor.r; a.g2 = borderColor.g; a.b2 = borderColor.b; a.a2 = borderColor.a;
  };
  set(v[0], px0, py0);
  set(v[1], px1, py0);
  set(v[2], px1, py1);
  set(v[3], px0, py0);
  set(v[4], px1, py1);
  set(v[5], px0, py1);
  applyScissor();
  vk_->draw(white_, v, 6);
}

void Painter::rect(float x, float y, float w, float h, Color color, float radius, float border, Color borderColor) {
  if (w <= 0 || h <= 0) return;
  emitRounded(x, y, w, h, radius, border, color, borderColor, 1.0f, 0.0f, true);
}

void Painter::shadow(float x, float y, float w, float h, float radius, float blur, Color color) {
  if (w <= 0 || h <= 0) return;
  emitRounded(x, y, w, h, radius, 0, color, color, 2.0f, std::max(0.5f, blur * scale_ * 0.5f), true);
}

void Painter::image(Texture tex, float x, float y, float w, float h, Color tint) {
  if (tex == kNoTexture || w <= 0 || h <= 0) return;
  emitQuad(tex, x, y, x + w, y + h, 0, 0, 1, 1, tint);
}

float Painter::measure(std::string_view s, float size, bool bold) {
  return text_->measure(s, size * scale_, bold) / scale_;
}

float Painter::fitSize(std::string_view s, float size, bool bold, float boxW) {
  if (boxW <= 0 || s.empty()) return size;
  if (std::round(measure(s, size, bold)) < boxW) return size;
  // Width grows monotonically with size, so binary-search the largest fitting
  // size instead of measuring once per pixel step (dozens of measures).
  float lo = 11.0f, hi = size; // hi does not fit
  while (hi - lo > 0.5f) {
    float mid = (lo + hi) * 0.5f;
    if (std::round(measure(s, mid, bold)) >= boxW) hi = mid;
    else lo = mid;
  }
  return lo;
}

void Painter::wrapLines(std::string_view s, float size, bool bold, float maxW, std::vector<std::string>& out) {
  size_t pos = 0;
  while (pos <= s.size()) {
    size_t nl = s.find('\n', pos);
    std::string_view paragraph = nl == std::string_view::npos ? s.substr(pos) : s.substr(pos, nl - pos);
    if (maxW <= 0) { out.emplace_back(paragraph); }
    else {
      std::string line;
      // Greedy wrap: break at spaces; if a word is too long, break at characters.
      // Each candidate is measured once and the width reused, and overlong
      // words accumulate single-codepoint widths instead of re-measuring
      // every growing prefix (quadratic on long spaceless text).
      size_t i = 0;
      while (i < paragraph.size()) {
        size_t j = paragraph.find(' ', i);
        std::string_view word = j == std::string_view::npos ? paragraph.substr(i) : paragraph.substr(i, j - i);
        float wordW = measure(word, size, bold);
        std::string candidate;
        float candidateW = wordW;
        if (line.empty()) {
          candidate = std::string(word);
        } else {
          candidate = line + " " + std::string(word);
          candidateW = measure(candidate, size, bold);
        }
        if (!line.empty() && candidateW > maxW) {
          out.push_back(line);
          line.clear();
          candidate = std::string(word);
          candidateW = wordW;
        }
        if (candidateW > maxW && line.empty()) {
          std::string cur;
          float curW = 0;
          for (auto& ch : splitUtf8(word)) {
            float chw = measure(ch, size, bold);
            if (!cur.empty() && curW + chw > maxW) { out.push_back(cur); cur.clear(); curW = 0; }
            cur += ch;
            curW += chw;
          }
          line = cur;
        } else {
          line = candidate;
        }
        if (j == std::string_view::npos) break;
        i = j + 1;
        if (i == paragraph.size()) break;
      }
      out.push_back(line);
    }
    if (nl == std::string_view::npos) break;
    pos = nl + 1;
  }
}

float Painter::drawLine(std::string_view line, float x, float y, float size, bool bold, Color color, float lh, Align align, float boxW) {
  float physSize = size * scale_;
  float asc = text_->ascent(physSize, bold) / scale_;
  float desc = text_->descent(physSize, bold) / scale_;
  float baseline = y + (lh - (asc + desc)) * 0.5f + asc;
  glyphScratch_.clear();
  float width = text_->shape(line, physSize, bold, glyphScratch_) / scale_;
  const std::vector<TextGlyph>& glyphs = glyphScratch_;
  float startX = x;
  if (align == Align::Center) startX = x + (boxW - width) * 0.5f;
  else if (align == Align::Right) startX = x + boxW - width;

  // Glyphs are rasterized supersampled at fractional pen positions (like a
  // browser). Do not snap glyphs to whole pixels: rounding each glyph
  // independently destroys fractional advances and kerning, making letter
  // spacing uneven. The shader gamma-corrects coverage (mode 3). The light
  // comparison modes use plain coverage (mode 4), and light-snap rounds the
  // quad origin to whole device pixels to show what snapping costs.
  bool plain = text_->plainCoverage();
  bool snap = text_->snapGlyphs();
  float pxOrigin = originX_ + startX * scale_;
  float pyBaseline = originY_ + baseline * scale_;
  for (auto& g : glyphs) {
    Vertex v[6];
    auto set = [&](Vertex& a, float px, float py, float u, float vv) {
      a = Vertex{};
      a.x = px; a.y = py; a.u = u; a.v = vv;
      a.r = color.r; a.g = color.g; a.b = color.b; a.a = color.a;
      a.mode = plain ? 4.0f : 3.0f;
    };
    float x0 = pxOrigin + g.x;
    float y0 = pyBaseline + g.y;
    if (snap) { x0 = std::round(x0); y0 = std::round(y0); }
    float x1 = x0 + g.w, y1 = y0 + g.h;
    set(v[0], x0, y0, g.u0, g.v0);
    set(v[1], x1, y0, g.u1, g.v0);
    set(v[2], x1, y1, g.u1, g.v1);
    set(v[3], x0, y0, g.u0, g.v0);
    set(v[4], x1, y1, g.u1, g.v1);
    set(v[5], x0, y1, g.u0, g.v1);
    applyScissor();
    vk_->draw(text_->atlasTexture(), v, 6);
  }
  return width;
}

float Painter::text(std::string_view s, float x, float y, float size, bool bold, Color color, float lh,
                    Align align, float boxW, bool fit, bool wrap, Color outline, float outlineWidth) {
  if (s.empty()) return 0;
  if (lh <= 0) lh = size * 1.2f;
  if (fit && boxW > 0) size = fitSize(s, size, bold, boxW);
  auto drawPass = [&](Color passColor, float dx, float dy) {
    float curY = y + dy;
    if (wrap && boxW > 0) {
      std::vector<std::string> lines;
      wrapLines(s, size, bold, boxW, lines);
      for (auto& line : lines) {
        drawLine(line, x + dx, curY, size, bold, passColor, lh, align, boxW);
        curY += lh;
      }
    } else {
      // No-wrap path iterates string_view segments without copying each line.
      size_t pos = 0;
      while (true) {
        size_t nl = s.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos) ? s.substr(pos) : s.substr(pos, nl - pos);
        drawLine(line, x + dx, curY, size, bold, passColor, lh, align, boxW);
        curY += lh;
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
      }
    }
    return curY - y - dy;
  };
  if (outline.a > 0 && outlineWidth > 0) {
    // Eight-pass halo, matching the web client's text-shadow outlines
    // (e.g. red damage numbers get a light neutral outline).
    float w = outlineWidth;
    const float offs[8][2] = {{-w, -w}, {-w, 0}, {-w, w}, {0, -w}, {0, w}, {w, -w}, {w, 0}, {w, w}};
    for (auto& o : offs) drawPass(outline, o[0], o[1]);
  }
  return drawPass(color, 0, 0);
}

} // namespace gf
