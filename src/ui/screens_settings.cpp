#include "app/app.h"
#include "ui/icons.h"
#include "ui/theme.h"

namespace gf {

void drawSettings(App& app) {
  auto& p = app.p;
  // The settings page has a cream background instead of a picture.
  p.rect(0, 30, 1080, 660, theme::cream);

  const float BY = 30;
  float y = BY + 50;

  // Language control: icon + select box, aligned left at 390.
  {
    Texture li = app.images.svg(icons::LANGUAGE_ICON, 96, 96);
    p.icon(li, 390, y, 40, 40, theme::olive);
    Rect sel{440, y, 200, 40};
    p.rect(sel.x, sel.y, sel.w, sel.h, theme::input, 5, 2, theme::olive);
    std::string langName = app.data.text("langNames", app.data.language());
    if (langName.empty()) langName = app.data.language();
    p.text(langName, sel.x + 5, sel.y, 25, false, theme::brand, 40, Align::Left, sel.w - 40, true);
    // Drop-down arrow.
    p.rect(sel.x + sel.w - 28, sel.y + 16, 14, 8, theme::olive, 2);
    drawPressOverlay(app, sel, 5);
    if (app.clicked(sel)) { app.play("click"); app.openDialog(Dialog::Language); }
    y += 40 + 40;
  }

  // Grid of action buttons: 700 wide, two columns, gap 20.
  float gx = (1080 - 700) / 2.0f;
  auto action = [&](const Rect& r, const std::string& label, const std::function<void()>& fn) {
    p.rect(r.x, r.y, r.w, r.h, theme::leaf, 5);
    p.rect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, Color(0, 0, 0, 0), 3, 1, theme::leaf);
    p.text(label, r.x + 10, r.y, 25, false, theme::cream, 40, Align::Center, r.w - 20, true);
    drawPressOverlay(app, r, 5);
    if (app.clicked(r)) { app.play("click"); fn(); }
  };
  action(Rect{gx, y, 340, 40}, app.data.nativeText("settings.credits"), [&app] { app.showToast("Credits are in the README.", 2.0); });
  action(Rect{gx + 360, y, 340, 40}, app.data.text("settings", "privacyPolicy"), [&app] { app.showToast("https://godfield.net/privacy", 2.5); });
  y += 40 + 20;
  action(Rect{(1080 - 340) / 2.0f, y, 340, 40}, app.data.text("settings", "deleteAccount"), [&app] { app.showToast(app.data.nativeText("settings.deleteAccountToast"), 2.5); });
  y += 40 + 20;
  action(Rect{(1080 - 340) / 2.0f, y, 340, 40}, "Servers", [&app] { app.openDialog(Dialog::Servers); });
  y += 40 + 30;

  // Player mods (mods that only change the interface) from the server.
  auto pmods = app.data.playerModsForMenu();
  if (!pmods.empty()) {
    p.text(app.data.nativeText("settings.interfaceMods"), gx, y, 28, true, theme::olive, 36);
    y += 42;
    // Filter long mod lists (deck-building and similar mods) by searching
    // names/ids as you type.
    textField(app, "settings.modsSearch", Rect{gx, y, 700, 36}, app.modsSearch, 64, 22, theme::input, theme::olive, false, false, app.data.nativeText("settings.searchMods"));
    y += 44;
    std::string mq = toLower(app.modsSearch);
    for (auto& id : pmods) {
      const ModInfo* m = app.data.mod(id);
      if (!m) continue;
      if (!app.modsSearch.empty() &&
          toLower(m->name).find(mq) == std::string::npos &&
          m->name.find(app.modsSearch) == std::string::npos &&
          toLower(m->id).find(mq) == std::string::npos &&
          m->id.find(app.modsSearch) == std::string::npos)
        continue;
      bool on = std::find(app.data.playerMods().begin(), app.data.playerMods().end(), id) != app.data.playerMods().end();
      Rect row{gx, y, 700, 38};
      p.rect(row.x, row.y, row.w, row.h, on ? theme::mint : theme::neutral, 8, 1, theme::olive);
      p.text(m->name, row.x + 12, row.y, 24, true, theme::brand, 38, Align::Left, 560, true);
      std::string state = on ? app.data.nativeText("settings.on") : app.data.nativeText("settings.off");
      p.text(state, row.x + row.w - 88, row.y, 24, true, on ? theme::green : theme::gray, 38, Align::Center, 76, true);
      drawPressOverlay(app, row, 8);
      if (app.clicked(row)) {
        app.play("click");
        // Store the change relative to defaults using the same ModChanges format as the browser client.
        if (!app.config.hasPlayerMods || !app.config.playerMods.is_object()) app.config.playerMods = ojson::object();
        if (!app.config.playerMods.contains("mods") || !app.config.playerMods["mods"].is_object()) app.config.playerMods["mods"] = ojson::object();
        app.config.playerMods["mods"][id] = !on;
        app.config.hasPlayerMods = true;
        app.saveConfig();
        app.data.refreshPlayerChoice();
        theme::applyDarkMode(app.data.isModOn("dark-mode")); // instant, no restart needed
      }
      y += 44;
      if (y > 650) break;
    }
  }
}

} // namespace gf
