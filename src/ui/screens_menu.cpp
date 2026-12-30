#include "app/app.h"
#include "ui/theme.h"

namespace gf {

static void drawModeCard(App& app, const ModeInfo* mode, int baseIndex, const Rect& r, int players) {
  auto& p = app.p;
  // Dark mode: all cards share the surface ground with per-mode bright inks
  // (the mod's .mode-card overrides).
  Color ground = theme::darkMode ? Color::hex(0x1a1f29)
                                 : (baseIndex == 0 ? theme::lavender : baseIndex == 1 ? theme::brand : theme::roseWhisper);
  Color ink = theme::darkMode ? (baseIndex == 0 ? Color::hex(0x72b7f5) : baseIndex == 1 ? Color::hex(0x4fd1a1) : Color::hex(0xf58ab5))
                              : (baseIndex == 0 ? theme::brandBlue : baseIndex == 1 ? theme::mint : theme::pink);
  float frameInset = baseIndex == 1 ? 4.0f : 0.0f;
  float frameWidth = baseIndex == 1 ? 2.0f : 4.0f;
  // Card colours from the mode mods' own CSS (data-key rules), which the
  // browser applies but a native client has to reproduce: open-melee is a
  // light mint card, tournament a cream-yellow/orange one, dungeon lilac.
  // Their bases are all "private", so without this they would all render
  // as dark Hidden Melee cards.
  std::string key = mode ? mode->key : "";
  if (!theme::darkMode) {
    if (key == "open-melee") { ground = theme::mint; ink = theme::brand; frameInset = 0; frameWidth = 4; }
    else if (key == "tournament") { ground = Color::hex(0xffdd99); ink = Color::hex(0xa8551a); frameInset = 0; frameWidth = 4; }
    else if (key == "dungeon") { ground = Color::hex(0xeee4ff); ink = Color::hex(0x7744bb); frameInset = 0; frameWidth = 4; }
  } else {
    if (key == "tournament") ink = Color::hex(0xf7a35c);
    else if (key == "dungeon") ink = Color::hex(0xbf9cff);
  }
  float radius = 40.0f;
  p.rect(r.x, r.y, r.w, r.h, ground, radius);
  p.rect(r.x + frameInset, r.y + frameInset, r.w - 2 * frameInset, r.h - 2 * frameInset, Color(0, 0, 0, 0), radius - frameInset, frameWidth, ink);
  // Name: width 470, margin 0 5px 5px, font 70 bold, line-height 80.
  float nameX = r.x + 10 + 5, nameY = r.y + 15;
  std::string name = app.data.modeName(mode ? mode->key : "training");
  p.text(name, nameX, nameY, 70, true, ink, 80, Align::Center, 470, true);
  // Players strip: background ink, color ground, full inner width, height 50, font 30.
  float py = nameY + 80 + 5;
  p.rect(r.x + 10, py, r.w - 20, 50, ink);
  std::string count = app.fmt(app.data.text("menu", "userCount"), "count", std::to_string(players));
  p.text(count, r.x + 10 + 20, py, 30, false, ground, 50, Align::Right, r.w - 20 - 40, true);
  // Description: margin-top 8, font 22, line-height 30, centered, may wrap.
  std::string about = mode ? app.data.modeDescription(mode->key) : "";
  p.text(about, r.x + 10, py + 50 + 8, 22, false, ink, 30, Align::Center, r.w - 20, false, true);
  drawPressOverlay(app, r, radius);
}

void drawMenu(App& app) {
  drawBackdropImage(app, "/images/screens/menu.webp");
  auto keys = app.data.menuModes();
  // The open-melee mod's stylesheet orders its card second and Training
  // first (order: -1 / -2); reproduce that ordering when the mode exists.
  bool hasOpenMelee = app.data.mode("open-melee") != nullptr &&
      std::find(keys.begin(), keys.end(), "open-melee") != keys.end();
  if (hasOpenMelee) {
    std::vector<std::string> ordered;
    auto take = [&](const char* k) {
      auto it = std::find(keys.begin(), keys.end(), k);
      if (it != keys.end()) ordered.push_back(*it);
    };
    take("training");
    take("open-melee");
    for (auto& k : keys) if (std::find(ordered.begin(), ordered.end(), k) == ordered.end()) ordered.push_back(k);
    keys = ordered;
  }
  int n = (int)keys.size();
  bool crowded = n > 3;
  auto countOf = [&](const std::string& key) {
    if (app.userCount.is_object() && app.userCount.contains(key) && app.userCount[key].is_number())
      return app.userCount[key].get<int>();
    return 0;
  };
  if (!crowded) {
    float y = 30 + 20;
    for (int i = 0; i < n; i++) {
      const ModeInfo* m = app.data.mode(keys[i]);
      int base = m ? m->index : 0;
      Rect r{(1080 - 500) / 2.0f, y, 500, 200};
      drawModeCard(app, m, base, r, countOf(keys[i]));
      if (app.clicked(r)) { app.play("click"); app.chooseModeCard(keys[i]); return; }
      y += 210;
    }
    return;
  }
  // With exactly four cards the open-melee stylesheet stretches Training
  // and Royal Duel across the full row (grid-column: 1 / -1), centered.
  if (n == 4 && hasOpenMelee) {
    float totalH = 3 * 200.0f + 2 * 10.0f;
    float startY = 30 + 20 + std::max(0.0f, (640.0f - totalH) * 0.5f);
    auto cardAt = [&](int i, const Rect& r) {
      const ModeInfo* m = app.data.mode(keys[i]);
      drawModeCard(app, m, m ? m->index : 0, r, countOf(keys[i]));
      if (app.clicked(r)) { app.play("click"); app.chooseModeCard(keys[i]); return true; }
      return false;
    };
    if (cardAt(0, Rect{(1080 - 500) / 2.0f, startY, 500, 200})) return;
    if (cardAt(1, Rect{30, startY + 210, 500, 200})) return;
    if (cardAt(2, Rect{550, startY + 210, 500, 200})) return;
    if (cardAt(3, Rect{(1080 - 500) / 2.0f, startY + 420, 500, 200})) return;
    return;
  }
  // Crowded grid: two 500px columns, 10px row gap, 20px column gap, centered vertically in 640px.
  int rows = (n + 1) / 2;
  float totalH = rows * 200.0f + (rows - 1) * 10.0f;
  float startY = 30 + 20 + std::max(0.0f, (640.0f - totalH) * 0.5f);
  float colX[2] = {(1080 - (2 * 500 + 20)) / 2.0f, (1080 - (2 * 500 + 20)) / 2.0f + 520};
  for (int i = 0; i < n; i++) {
    int row = i / 2, col = i % 2;
    bool lastOdd = (n % 2 == 1) && (i == n - 1);
    Rect r{lastOdd ? (1080 - 500) / 2.0f : colX[col], startY + row * 210.0f, 500, 200};
    const ModeInfo* m = app.data.mode(keys[i]);
    int base = m ? m->index : 0;
    drawModeCard(app, m, base, r, countOf(keys[i]));
    if (app.clicked(r)) { app.play("click"); app.chooseModeCard(keys[i]); return; }
  }
}

} // namespace gf
