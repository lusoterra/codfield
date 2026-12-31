#include "app/app.h"
#include "ui/icons.h"
#include "ui/modview.h"
#include "ui/theme.h"

namespace gf {

// Forward declarations: the shared whole-page scroll helpers are defined
// below (used by Privacy/Credits too) but Settings needs them first.
static float pageScrollUpdate(App& app, float viewportH);
static void finishPageScroll(App& app, float totalH, float viewportH);

void drawSettings(App& app) {
  auto& p = app.p;
  // The settings page has a cream background instead of a picture.
  p.rect(0, 30, 1080, 660, theme::cream);

  // The whole page scrolls as one: language, window position, account
  // buttons, interface mods and menu modes are all in the same flow, so
  // nothing stays cramped at a fixed size. The scrollbar is drawn at the
  // end, after the clip is popped.
  float scroll = pageScrollUpdate(app, 660.0f);
  p.pushClip(0, 30, 1080, 660);
  const float BY = 30;
  float y = BY + 50 - scroll;
  auto visibleRow = [&](float ry, float rh) { return ry + rh > 30 && ry < 690; };

  // Language control: icon + select box, aligned left at 390.
  {
    Texture li = app.images.svg(icons::LANGUAGE_ICON, 96, 96);
    p.icon(li, 390, y, 40, 40, theme::olive);
    Rect sel{440, y, 200, 40};
    p.rect(sel.x, sel.y, sel.w, sel.h, theme::input, 5, 2, theme::olive);
    std::string langName = app.data.text("langNames", app.data.language());
    if (langName.empty()) langName = app.data.language();
    p.text(langName, sel.x + 5, sel.y, 25, false, theme::brand, 40, Align::Left, sel.w - 40, true);
    // Drop-down chevron at the right edge of the select box.
    Texture chev = app.images.svg(icons::CHEVRON_DOWN_ICON, 96, 96);
    p.icon(chev, sel.x + sel.w - 30, sel.y + 6, 28, 28, theme::olive);
    drawPressOverlay(app, sel, 5);
    if (visibleRow(sel.y, sel.h) && app.clicked(sel)) { app.play("click"); app.openDialog(Dialog::Language); }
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
      if (visibleRow(r.y, r.h) && app.clicked(r) && app.config.windowAtTop != value) {
        app.play("click");
        app.config.windowAtTop = value;
        app.saveConfig();
      }
    };
    seg(590, app.data.nativeText("settings.windowCenter"), !app.config.windowAtTop, false);
    seg(742, app.data.nativeText("settings.windowTop"), app.config.windowAtTop, true);
    y += 40 + 20;
  }

  // Auto-save finished battles as replay files (on by default).
  {
    p.text(app.data.nativeText("settings.saveReplays"), 390, y, 22, true, theme::olive, 40);
    auto seg = [&](float sx, const std::string& label, bool on, bool value) {
      Rect r{sx, y, 140, 40};
      p.rect(r.x, r.y, r.w, r.h, on ? theme::mint : theme::neutral, 8, 1, theme::olive);
      p.text(label, r.x + 6, r.y, 21, true, on ? theme::brand : theme::gray, 40, Align::Center, r.w - 12, true);
      drawPressOverlay(app, r, 8);
      if (visibleRow(r.y, r.h) && app.clicked(r) && app.config.autoSaveReplays != value) {
        app.play("click");
        app.config.autoSaveReplays = value;
        app.saveConfig();
      }
    };
    seg(590, app.data.nativeText("settings.on"), app.config.autoSaveReplays, true);
    seg(742, app.data.nativeText("settings.off"), !app.config.autoSaveReplays, false);
    y += 40 + 20;
  }

  // Grid of action buttons: 700 wide, two columns, gap 20.
  float gx = (1080 - 700) / 2.0f;
  auto action = [&](const Rect& r, const std::string& label, const std::function<void()>& fn) {
    p.rect(r.x, r.y, r.w, r.h, theme::leaf, 5);
    p.rect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, Color(0, 0, 0, 0), 3, 1, theme::leaf);
    p.text(label, r.x + 10, r.y, 25, false, theme::cream, 40, Align::Center, r.w - 20, true);
    drawPressOverlay(app, r, 5);
    if (visibleRow(r.y, r.h) && app.clicked(r)) { app.play("click"); fn(); }
  };
  action(Rect{gx, y, 340, 40}, app.data.nativeText("settings.credits"), [&app] { app.creditsOpen = true; app.pageScroll = 0; });
  action(Rect{gx + 360, y, 340, 40}, app.data.text("settings", "privacyPolicy"), [&app] { app.privacyOpen = true; app.pageScroll = 0; });
  y += 40 + 20;
  action(Rect{gx, y, 340, 40}, app.data.nativeText("settings.copyAccount"), [&app] {
    if (!app.api.identity().valid()) { app.showToast(app.data.nativeText("settings.noAccount"), 3.0); return; }
    // Show the string first (selectable, Ctrl+C) instead of copying
    // blind: the user can see exactly what lands on the clipboard.
    app.accountCopyText = app.exportAccountJson();
    app.openDialog(Dialog::CopyAccount);
  });
  action(Rect{gx + 360, y, 340, 40}, app.data.nativeText("settings.exportAccount"), [&app] {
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
  // Part of the whole-page scroll now (no nested clip or truncated
  // height measurement - that truncation is what made scrolling near
  // the bottom jump and stop early).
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
      if (visibleRow(y, 40) && app.clicked(row)) {
        app.play("click");
        // Store the change relative to defaults using the same ModChanges format as the browser client.
        if (!app.config.hasPlayerMods || !app.config.playerMods.is_object()) app.config.playerMods = ojson::object();
        if (!app.config.playerMods.contains("mods") || !app.config.playerMods["mods"].is_object()) app.config.playerMods["mods"] = ojson::object();
        app.config.playerMods["mods"][id] = !on;
        app.config.hasPlayerMods = true;
        app.saveConfig();
        app.data.refreshPlayerChoice(); // reapplies the theme on the next frame
        return;
      }
      y += 44;
      if (on) {
        // The mod's own settings, like the web client's ModList options.
        const ojson& vals = app.data.modSettings(id);
        for (auto& [key, def] : m->settings) {
          std::string label = app.data.modText(id, "settings." + key);
          if (label.empty()) label = key;
          p.text(label, gx + 24, y, 21, false, theme::text, 32, Align::Left, 340, true);
          ojson val;
          if (vals.is_object() && vals.contains(key)) val = vals[key];
          else if (def.type == ModSettingDef::Type::Bool) val = def.boolean;
          else if (def.type == ModSettingDef::Type::Number) val = def.number;
          else val = def.str;
          auto storeSetting = [&](const ojson& v) {
            if (!app.config.hasPlayerMods || !app.config.playerMods.is_object()) app.config.playerMods = ojson::object();
            if (!app.config.playerMods.contains("settings") || !app.config.playerMods["settings"].is_object()) app.config.playerMods["settings"] = ojson::object();
            if (!app.config.playerMods["settings"].contains(id) || !app.config.playerMods["settings"][id].is_object()) app.config.playerMods["settings"][id] = ojson::object();
            app.config.playerMods["settings"][id][key] = v;
            app.config.hasPlayerMods = true;
            app.saveConfig();
            app.data.refreshPlayerChoice();
          };
          if (def.type == ModSettingDef::Type::Bool) {
            bool cur = val.is_boolean() && val.get<bool>();
            Rect b{gx + 560, y, 110, 34};
            p.rect(b.x, b.y, b.w, b.h, theme::brandBlue, 17);
            p.text(cur ? app.data.nativeText("settings.on") : app.data.nativeText("settings.off"), b.x, b.y, 20, true, theme::mint, b.h, Align::Center, b.w);
            drawPressOverlay(app, b, 17);
            if (visibleRow(y, 40) && app.clicked(b)) { app.play("click"); storeSetting(!cur); return; }
          } else if (def.type == ModSettingDef::Type::Number) {
            double cur = val.is_number() ? val.get<double>() : def.number;
            Rect minus{gx + 470, y, 36, 34}, plus{gx + 634, y, 36, 34};
            p.rect(minus.x, minus.y, minus.w, minus.h, theme::brandBlue, 8);
            p.text("-", minus.x, minus.y, 24, true, theme::mint, minus.h, Align::Center, minus.w);
            p.rect(plus.x, plus.y, plus.w, plus.h, theme::brandBlue, 8);
            p.text("+", plus.x, plus.y, 24, true, theme::mint, plus.h, Align::Center, plus.w);
            p.text(std::to_string((long long)cur), gx + 506, y, 22, true, theme::brand, 34, Align::Center, 128);
            drawPressOverlay(app, minus, 8);
            drawPressOverlay(app, plus, 8);
            if (visibleRow(y, 40) && app.clicked(minus)) { app.play("click"); storeSetting(std::max(def.min, cur - 1)); return; }
            if (visibleRow(y, 40) && app.clicked(plus)) { app.play("click"); storeSetting(std::min(def.max, cur + 1)); return; }
          } else {
            std::string cur = val.is_string() ? val.get<std::string>() : def.str;
            std::string shown = app.data.modText(id, "settings." + key + "." + cur);
            if (shown.empty()) shown = cur;
            Rect b{gx + 470, y, 200, 34};
            p.rect(b.x, b.y, b.w, b.h, theme::brandBlue, 8);
            p.text(shown, b.x, b.y, 19, true, theme::mint, b.h, Align::Center, b.w - 12, true);
            drawPressOverlay(app, b, 8);
            if (visibleRow(y, 40) && app.clicked(b)) {
              app.play("click");
              int idx2 = 0;
              for (int i = 0; i < (int)def.options.size(); i++) if (def.options[i] == cur) idx2 = i;
              if (!def.options.empty()) storeSetting(def.options[(idx2 + 1) % (int)def.options.size()]);
              return;
            }
          }
          y += 38;
        }
      }
    }
  }

  // Modes shown in the menu (the web client's MenuModes in Settings).
  {
    std::vector<const ModeInfo*> optional;
    for (auto& m : app.data.modes())
      if (app.data.modeCanHide(m.key)) optional.push_back(&m);
    if (!optional.empty()) {
      p.text(app.data.nativeText("settings.modes"), gx, y, 28, true, theme::olive, 36);
      y += 42;
      auto shownModes = app.data.menuModes();
      for (auto* m : optional) {
        bool shown = std::find(shownModes.begin(), shownModes.end(), m->key) != shownModes.end();
        Rect row{gx, y, 700, 38};
        p.rect(row.x, row.y, row.w, row.h, shown ? theme::mint : theme::neutral, 8, 1, theme::olive);
        std::string nm = app.data.modeName(m->key);
        if (nm.empty()) nm = m->key;
        p.text(nm, row.x + 12, row.y, 24, true, theme::brand, 38, Align::Left, 560, true);
        std::string state = shown ? app.data.nativeText("settings.on") : app.data.nativeText("settings.off");
        p.text(state, row.x + row.w - 88, row.y, 24, true, shown ? theme::green : theme::gray, 38, Align::Center, 76, true);
        drawPressOverlay(app, row, 8);
        if (visibleRow(y, 40) && app.clicked(row)) {
          app.play("click");
          if (!app.config.hasModes || !app.config.modes.is_object()) app.config.modes = ojson::object();
          // Only the difference from the default is stored, like the browser.
          if (shown == app.data.isModeShownByDefault(m->key)) app.config.modes[m->key] = !shown;
          else app.config.modes.erase(m->key);
          app.config.hasModes = true;
          app.saveConfig();
          return;
        }
        y += 44;
      }
    }
  }
    p.popClip();
    float totalH = (y + scroll - 30) + 24.0f; // bottom padding so the last row clears the edge
    finishPageScroll(app, totalH, 660.0f);
    app.pageScroll = drawScrollbar(app, "settings", Rect{1054, 38, 12, 644}, app.pageScroll,
                                   std::max(0.0f, totalH - 660.0f));
}

// Whole-page scroll for the cream pages (Settings/Credits/Privacy):
// app.pageScrollMax holds the total content height measured last frame,
// the viewport is the 660px body, and the wheel moves one clamped step.
// Callers assign the new total (with bottom padding) at the end of the
// draw so the clamp is stable frame to frame and the bottom is fully
// reachable.
static float pageScrollUpdate(App& app, float viewportH) {
  float wheel = app.wheelDelta;
  app.wheelDelta = 0;
  float maxScroll = std::max(0.0f, app.pageScrollMax - viewportH);
  app.pageScroll = std::clamp(app.pageScroll - wheel * 60.0f, 0.0f, maxScroll);
  return app.pageScroll;
}

static void finishPageScroll(App& app, float totalH, float viewportH) {
  app.pageScrollMax = totalH;
  app.pageScroll = std::clamp(app.pageScroll, 0.0f, std::max(0.0f, totalH - viewportH));
}

void drawPrivacyPage(App& app) {
  auto& p = app.p;
  p.rect(0, 30, 1080, 660, theme::cream);
  float scroll = pageScrollUpdate(app, 660.0f);
  p.pushClip(0, 30, 1080, 660);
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
  p.popClip();
  float totalH = (y + scroll - 30) + 24.0f; // unscrolled height + bottom padding
  finishPageScroll(app, totalH, 660.0f);
  float maxScroll = std::max(0.0f, totalH - 660.0f);
  app.pageScroll = drawScrollbar(app, "privacy", Rect{1054, 38, 12, 644}, app.pageScroll, maxScroll);
}

void drawCreditsPage(App& app) {
  auto& p = app.p;
  p.rect(0, 30, 1080, 660, theme::cream);
  float scroll = pageScrollUpdate(app, 660.0f);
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
  // Streamed mods' additions before the credits link button (save-account's
  // save/load account buttons).
  if (app.modRuntime) {
    ModVNode added = app.modRuntime->renderAdded("CreditsButton", "{}", "before");
    if (!added.type.empty()) y += drawModVNode(app, added, 340, y, 400, 22) + 10;
  }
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
  // Unscrolled content height: y is already shifted by -scroll, so add
  // it back - measuring from the scrolled y made the maximum shrink as
  // you scrolled down and clamped you back up (the finicky bottom).
  float totalH = (y + scroll - 30) + 24.0f; // + bottom padding
  finishPageScroll(app, totalH, 660.0f);
  float maxScroll = std::max(0.0f, totalH - 660.0f);
  app.pageScroll = drawScrollbar(app, "credits", Rect{1054, 38, 12, 644}, app.pageScroll, maxScroll);
}

} // namespace gf
