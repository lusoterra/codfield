#include "app/app.h"
#include "ui/theme.h"

namespace gf {

void drawPressOverlay(App& app, const Rect& r, float radius) {
  if (!app.hover(r)) return;
  if (app.mouseDown) app.p.rect(r.x, r.y, r.w, r.h, Color(0, 0, 0, 0.25f), radius);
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
  app.p.image(t, dx, dy, dw, dh);
  app.p.popClip();
}

bool textField(App& app, const std::string& id, const Rect& r, std::string& value, size_t maxLen, float fontSize,
               const Color& bg, const Color& edge, bool centered, bool shadowed) {
  bool active = app.activeFieldId == id;
  if (app.clicked(r) && app.interactive() && !active) {
    app.activeFieldId = id;
    app.activeBuffer = &value;
    app.activeMaxLen = maxLen;
    app.activeSubmit = nullptr;
    SDL_StartTextInput(app.window);
    active = true;
  }
  app.p.rect(r.x, r.y, r.w, r.h, bg, centered ? 0 : 5, centered ? 0 : 2, edge);
  float padX = 5;
  float lh = r.h - 4;
  float size = fontSize;
  float textW = app.p.measure(value, size, false);
  float tx = r.x + padX;
  float innerW = r.w - 2 * padX - 2;
  if (textW > innerW) {
    // Scroll horizontally so the tail and the caret stay visible instead of
    // being clipped away while typing blind.
    tx = r.x + padX - (textW - innerW);
  } else if (centered) {
    tx = r.x + (r.w - textW) * 0.5f;
  }
  app.p.pushClip(r.x + 2, r.y + 1, r.w - 4, r.h - 2);
  app.p.text(value, tx, r.y + 2, size, false, theme::brand, lh);
  if (active) {
    float cx = tx + textW + 1;
    app.p.rect(cx, r.y + 5, 2, r.h - 10, theme::brand);
  }
  app.p.popClip();
  return active;
}

} // namespace gf
