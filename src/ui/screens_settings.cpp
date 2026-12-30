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
    y += 40 + 20;
  }

  // Window position: the 1080x720 frame centered in the window (default),
  // or anchored to the top like the web client's stage. Applies instantly.
  {
    p.text(app.data.nativeText("settings.windowPosition"), 390, y, 22, true, theme::olive, 40);
    auto seg = [&](float sx, const std::string& label, bool on, bool value) {
      Rect r{sx, y, 140, 40};
      p.rect(r.x, r.y, r.w, r.h, on ? theme::mint : theme::neutral, 8, 1, theme::olive);
      p.text(label, r.x + 6, r.y, 21, true, on ? theme::brand : theme::gray, 40, Align::Center, r.w - 12, true);
      drawPressOverlay(app, r, 8);
      if (app.clicked(r) && app.config.windowAtTop != value) {
        app.play("click");
        app.config.windowAtTop = value;
        app.saveConfig();
      }
    };
    seg(590, app.data.nativeText("settings.windowCenter"), !app.config.windowAtTop, false);
    seg(742, app.data.nativeText("settings.windowTop"), app.config.windowAtTop, true);
    y += 40 + 20;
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
  action(Rect{gx, y, 340, 40}, app.data.nativeText("settings.credits"), [&app] { app.creditsOpen = true; app.pageScroll = 0; });
  action(Rect{gx + 360, y, 340, 40}, app.data.text("settings", "privacyPolicy"), [&app] { app.privacyOpen = true; app.pageScroll = 0; });
  y += 40 + 20;
  action(Rect{gx, y, 340, 40}, app.data.nativeText("settings.copyAccount"), [&app] {
    if (!app.api.identity().valid()) { app.showToast(app.data.nativeText("settings.noAccount"), 3.0); return; }
    if (SDL_SetClipboardText(app.exportAccountJson().c_str())) app.showToast(app.data.nativeText("settings.accountCopied"), 2.5);
  });
  action(Rect{gx + 360, y, 340, 40}, app.data.nativeText("settings.downloadAccount"), [&app] {
    if (!app.api.identity().valid()) { app.showToast(app.data.nativeText("settings.noAccount"), 3.0); return; }
    app.pendingExportJson = app.exportAccountJson();
    app.pickAccountFileForExport();
  });
  y += 40 + 20;
  // Delete and import side by side. (No Server button here: the pill in
  // the top-left bar already opens the server list.)
  action(Rect{gx, y, 340, 40}, app.data.text("settings", "deleteAccount"), [&app] { app.openDialog(Dialog::DeleteAccount); });
  action(Rect{gx + 360, y, 340, 40}, app.data.nativeText("settings.importAccount"), [&app] {
    app.accountImportInput.clear();
    app.openDialog(Dialog::ImportAccount);
  });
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

static float pageScrollUpdate(App& app, float contentBottom) {
  float wheel = app.wheelDelta;
  app.wheelDelta = 0;
  app.pageScroll = std::clamp(app.pageScroll - wheel * 60.0f, 0.0f, std::max(0.0f, app.pageScrollMax - 630.0f));
  app.pageScrollMax = contentBottom;
  return app.pageScroll;
}

void drawPrivacyPage(App& app) {
  auto& p = app.p;
  p.rect(0, 30, 1080, 660, theme::cream);
  float scroll = pageScrollUpdate(app, app.pageScrollMax);
  float y = 30 + 24 - scroll;
  auto heading = [&](const std::string& text) {
    p.text(text, 60, y, 32, true, theme::leaf, 44);
    y += 52;
  };
  heading(app.data.text("settings", "privacyPolicy"));
  for (const char* key : {"app.privacy1", "app.privacy2", "app.privacy3"}) {
    float h = p.text(app.data.nativeText(key), 60, y, 22, false, theme::text, 32, Align::Left, 960, false, true);
    y += h + 26;
  }
  app.pageScrollMax = y - 30;
}

void drawCreditsPage(App& app) {
  auto& p = app.p;
  p.rect(0, 30, 1080, 660, theme::cream);
  float scroll = pageScrollUpdate(app, app.pageScrollMax);
  float y = 30 + 16 - scroll;
  // Title box, like the web client's credits page.
  Rect title{340, y, 400, 76};
  p.rect(title.x, title.y, title.w, title.h, Color(0, 0, 0, 0), 14, 2, theme::leaf);
  p.text(app.data.app("title"), title.x + 10, title.y, 34, true, theme::leaf, title.h, Align::Center, title.w - 20, true);
  y += 100;
  auto credit = [&](const std::string& label, const std::string& value, bool major, float space) {
    float nameH = major ? 36 : 28, valH = major ? 48 : 34;
    p.text(label, 20, y, major ? 27 : 21, false, theme::leaf, nameH, Align::Center, 1040);
    p.text(value, 20, y + nameH, major ? 38 : 26, true, theme::leaf, valH, Align::Center, 1040, true);
    y += nameH + valH + space;
  };
  credit(app.data.text("settings", "design"), app.data.text("settings", "designCredit"), true, 6);
  {
    Rect b{410, y, 260, 56};
    p.rect(b.x, b.y, b.w, b.h, theme::leaf, 14);
    p.text("X @guuji", b.x, b.y, 25, false, theme::cream, b.h, Align::Center, b.w);
    drawPressOverlay(app, b, 14);
    if (app.clicked(b)) SDL_OpenURL("https://x.com/guuji");
    y += 86;
  }
  credit(app.data.text("settings", "art"), app.data.text("settings", "artCredit"), true, 24);
  credit(app.data.text("settings", "soundMaterials"), app.data.text("settings", "soundMaterialsCredit"), false, 18);
  for (const char* lang : {"pt", "zhHans", "fr", "zhHant", "ko", "ru", "es", "tr"}) {
    std::string key = std::string(lang) + "Translation";
    credit(app.data.text("settings", key), app.data.text("settings", key + "Credit"), false, 18);
  }
  credit(app.data.nativeText("settings.nativeClient"), "Lev", true, 24);
  p.text(app.data.text("settings", "licenses"), 60, y, 28, true, theme::leaf, 40);
  y += 48;
  static const char* licenseLines[] = {
      "SDL3 - zlib",
      "Vulkan (headers & loader) - Apache-2.0",
      "FreeType - FTL",
      "HarfBuzz - MIT",
      "Fontconfig - MIT",
      "libcurl - MIT",
      "libwebp - BSD-3-Clause",
      "Cairo - LGPL-2.1-or-later / MPL-2.0",
      "librsvg - LGPL-2.1-or-later",
      "nlohmann-json - MIT",
      "stb_image / stb_image_write - MIT or public domain",
      "miniaudio - MIT or public domain",
      "Roboto font - Apache-2.0 (bundled from Dogfield assets)",
  };
  for (const char* line : licenseLines) {
    p.text(line, 60, y, 20, false, theme::text, 28);
    y += 30;
  }
  y += 12;
  float noteH = p.text(app.data.nativeText("credits.assetsNote"), 60, y, 20, false, theme::text, 28, Align::Left, 960, false, true);
  y += noteH + 20;
  app.pageScrollMax = y - 30;
}

} // namespace gf
