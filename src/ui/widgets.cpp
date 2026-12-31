#include "app/app.h"
#include "ui/theme.h"

#include <algorithm>
#include <cmath>

namespace gf {

void drawPressOverlay(App& app, const Rect& r, float radius) {
  if (!app.hover(r)) return;
  app.hoverPointer = true; // hand cursor over clickable elements, like the web client
  // Keep the pressed (dark) tint on the release frame too: the click
  // fires this same frame, and switching to the light hover tint (or
  // dropping the overlay) for that one frame made every button flash.
  if (app.mouseDown || app.mouseUpThisFrame) app.p.rect(r.x, r.y, r.w, r.h, Color(0, 0, 0, 0.25f), radius);
  else app.p.rect(r.x, r.y, r.w, r.h, Color(1, 1, 1, 0.25f), radius);
}

void drawPanel(App& app, const Rect& r, const Color& bg, float radius, float border, const Color& borderColor) {
  app.p.rect(r.x, r.y, r.w, r.h, bg, radius, border, borderColor);
}

// Draws a background image covering a rectangle (like CSS background-size: cover).
void drawBackdropImage(App& app, const std::string& imagePath) {
  Texture t = app.images.asset(imagePath);
  if (t == kNoTexture) return;
  float w = (float)app.vk.textureWidth(t), h = (float)app.vk.textureHeight(t);
  if (w <= 0 || h <= 0) return;
  const float W = 1080.0f, H = 660.0f;
  float scale = std::max(W / w, H / h);
  float dw = w * scale, dh = h * scale;
  // Clip to the body region (0,30,1080,660) and draw the scaled image.
  float dx = (W - dw) * 0.5f;
  float dy = 30.0f + (H - dh) * 0.5f;
  app.p.pushClip(0, 30, W, H);
  // Dark mode: backdrop art is heavily dimmed/desaturated behind the UI,
  // matching the mod's grayscale+contrast+low-opacity backdrop filter.
  Color tint = theme::darkMode ? Color(0.42f, 0.46f, 0.54f, 0.30f) : Color(1, 1, 1, 1);
  app.p.image(t, dx, dy, dw, dh, tint);
  app.p.popClip();
}

bool textField(App& app, const std::string& id, const Rect& r, std::string& value, size_t maxLen, float fontSize,
               const Color& bg, const Color& edge, bool centered, bool shadowed, const std::string& placeholder) {
  (void)shadowed;
  bool active = app.activeFieldId == id && app.activeBuffer == &value;
  auto& p = app.p;
  float padX = 5;
  float lh = r.h - 4;
  float size = fontSize;
  float innerW = std::max(10.0f, r.w - 2 * padX - 2);

  auto chars = splitUtf8(value);
  int cpCount = (int)chars.size();
  int caret = active ? std::clamp(app.caretPos < 0 ? cpCount : app.caretPos, 0, cpCount) : cpCount;
  float textW = p.measure(value, size, false);

  // Width up to the caret (single shaping of the prefix).
  auto prefixWidth = [&](int cp) -> float {
    if (cp <= 0) return 0;
    if (cp >= cpCount) return textW;
    std::string pre;
    for (int i = 0; i < cp; i++) pre += chars[i];
    return p.measure(pre, size, false);
  };
  float caretX = prefixWidth(caret);

  // Horizontal scroll: keep the caret (and therefore the tail while typing at
  // the end) visible inside the box.
  float scroll = 0;
  if (textW > innerW) scroll = std::clamp(caretX - innerW, 0.0f, textW - innerW);
  float tx = r.x + padX;
  if (centered && textW <= innerW) tx = r.x + (r.w - textW) * 0.5f;
  else tx = r.x + padX - scroll;

  auto cpIndexAtX = [&](float mx) -> int {
    int best = 0;
    float bestD = 1e30f, acc = 0;
    for (int i = 0; i <= cpCount; i++) {
      float boundary = tx + acc;
      float d = std::fabs(mx - boundary);
      if (d < bestD) { bestD = d; best = i; }
      if (i < cpCount) acc += p.measure(chars[i], size, false);
    }
    return best;
  };

  bool inside = contains(r, app.mx, app.my);
  if (inside) app.hoverTextCursor = true; // I-beam over text fields
  bool shiftHeld = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
  if (app.mouseDown && app.interactive() && inside) {
    if (!active) {
      app.activeFieldId = id;
      app.activeBuffer = &value;
      app.activeMaxLen = maxLen;
      app.activeSubmit = nullptr;
      SDL_StartTextInput(app.window);
      active = true;
    }
    int cp = cpIndexAtX(app.mx);
    if (!app.fieldDragging) {
      // Fresh press: place the caret here (extending an existing selection
      // only when Shift is held).
      if (!shiftHeld || app.selAnchorPos < 0) app.selAnchorPos = cp;
      app.fieldDragging = true;
    }
    app.caretPos = cp;
  } else if (active && app.fieldDragging && app.mouseDown) {
    app.caretPos = cpIndexAtX(app.mx);
  }
  if (active && app.mouseUpThisFrame) app.fieldDragging = false;
  if (!active && app.activeBuffer == &value) app.fieldDragging = false;

  p.rect(r.x, r.y, r.w, r.h, bg, centered ? 0 : 5, centered ? 0 : 2, edge);
  p.pushClip(r.x + 2, r.y + 1, r.w - 4, r.h - 2);
  if (active && app.selAnchorPos >= 0 && app.selAnchorPos != caret) {
    int lo = std::min(app.selAnchorPos, caret), hi = std::max(app.selAnchorPos, caret);
    float x0 = tx + prefixWidth(lo), x1 = tx + prefixWidth(hi);
    p.rect(x0, r.y + 3, std::max(2.0f, x1 - x0), r.h - 6, Color(0.35f, 0.55f, 0.95f, 0.45f), 2);
  }
  if (value.empty() && !placeholder.empty()) {
    p.text(placeholder, tx, r.y + 2, size, false, theme::gray, lh);
  } else {
    p.text(value, tx, r.y + 2, size, false, theme::brand, lh);
  }
  if (active) {
    float cx = tx + caretX + 1;
    p.rect(cx, r.y + 5, 2, r.h - 10, theme::brand);
  }
  p.popClip();
  return active;
}

} // namespace gf
