#include "app/app.h"
#include "ui/bubble.h"
#include "ui/modview.h"
#include "ui/theme.h"

#include <algorithm>
#include <cmath>

namespace gf {

static std::string replaceAllStr(std::string s, const std::string& from, const std::string& to) {
  if (from.empty()) return s;
  size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
  return s;
}

static std::string highlightElements(const App& app, std::string markup) {
  for (auto& e : app.data.elements()) {
    std::string name = app.data.text("elementNames", e.key);
    if (name.empty()) name = e.key;
    markup = replaceAllStr(markup, "{{" + e.key + "}}", name);
  }
  return markup;
}

static std::string pageLabel(const App& app, const std::string& key) {
  if (key.rfind("mod:", 0) == 0) {
    size_t c2 = key.find(':', 4);
    if (c2 != std::string::npos) {
      std::string name = key.substr(c2 + 1);
      std::string label = app.data.modText(key.substr(4, c2 - 4), name);
      return label.empty() ? name : label;
    }
  }
  std::string label = app.data.text("reference", key);
  return label.empty() ? key : label;
}

static bool contentOn(App& app, const std::string& mod) {
  return mod.empty() || app.data.isModOn(mod);
}

static bool itemAvailable(App& app, const ItemDef& item) {
  std::vector<std::string> modes;
  if (!app.roomMode.empty()) modes.push_back(app.roomMode);
  else modes = app.data.menuModes();
  for (auto& mode : modes) {
    RoomSetup setup = app.data.setupForMode(mode);
    if (std::find(setup.hiddenCards.begin(), setup.hiddenCards.end(), item.key) != setup.hiddenCards.end()) continue;
    if (!item.modes.empty() && std::find(item.modes.begin(), item.modes.end(), mode) == item.modes.end()) continue;
    return true;
  }
  return false;
}

static std::vector<std::string> biblePages(App& app) {
  std::vector<std::string> pages = {"elements", "curses"};
  for (auto& cat : app.data.categories()) {
    if (cat.base.empty()) { pages.push_back(cat.key); continue; }
    if (!contentOn(app, cat.mod)) continue;
    bool has = false;
    for (auto& item : app.data.cards()) if (item.shownCategory() == cat.key && itemAvailable(app, item)) { has = true; break; }
    if (has) pages.push_back(cat.key);
  }
  if (app.modRuntime) {
    for (auto& m : app.data.mods()) {
      if (!contentOn(app, m.id)) continue;
      for (auto& name : app.modRuntime->biblePages(m.id)) pages.push_back("mod:" + m.id + ":" + name);
    }
  }
  return pages;
}

static std::string noteText(App& app, const std::string& key) {
  std::string text = highlightElements(app, app.data.text("reference", key));
  const Rules& r = app.data.rules();
  auto replaceFirstNumber = [](std::string& s, int value) {
    for (size_t i = 0; i < s.size(); i++) {
      if (s[i] >= '0' && s[i] <= '9') {
        size_t j = i;
        while (j < s.size() && s[j] >= '0' && s[j] <= '9') j++;
        s.replace(i, j - i, std::to_string(value));
        return;
      }
    }
  };
  if (key == "diseasesNote" && r.diseaseWorsenPercent != 5) replaceFirstNumber(text, r.diseaseWorsenPercent);
  else if (key == "devilsNote" && r.devilPercent != 25) replaceFirstNumber(text, r.devilPercent);
  else if (key == "guardianAttackNote" && r.guardianActionPercent != 25) replaceFirstNumber(text, r.guardianActionPercent);
  else if (key == "guardiansNote" && r.guardianLeavePercent != 10) replaceFirstNumber(text, r.guardianLeavePercent);
  return replaceAllStr(text, "<br>", "\n");
}

static void drawNote(App& app, const std::string& key, float x, float y, float w) {
  auto& p = app.p;
  p.rect(x, y, w, 30, theme::noteGreen, 5, 1, theme::brand);
  p.text(noteText(app, key), x + 9, y, 16, false, theme::text, 28, Align::Left, w - 14, true);
}

static float drawNotes(App& app, const std::vector<std::string>& keys, float x, float y, float w) {
  for (auto& k : keys) {
    drawNote(app, k, x, y, w);
    y += 40;
  }
  return y;
}

static void drawCurseBubble(App& app, const std::string& curse, float x, float y) {
  auto& p = app.p;
  Color col = theme::curseColor(app.data, curse);
  p.rect(x, y, 300, 90, theme::page, 5);
  Texture art = app.images.asset("/images/curses/medium/" + curse + ".webp");
  p.image(art, x + 15, y + 29, 60, 32);
  p.rect(x + 90, y + 5, 205, 33, theme::mintPale, 5);
  p.rect(x + 91, y + 6, 203, 31, Color(0, 0, 0, 0), 4, 1, theme::page);
  p.text(app.data.text("curseNames", curse), x + 97, y + 5, 20, true, col, 34, Align::Left, 192, true, false, theme::neutral);
  p.rect(x + 90, y + 39, 205, 46, theme::mintPale, 5);
  std::string desc = replaceAllStr(highlightElements(app, app.data.text("curseDescriptions", curse)), "<br>", "\n");
  p.pushClip(x + 90, y + 39, 205, 46);
  p.text(desc, x + 95, y + 43, 15, false, col, 20, Align::Left, 196, false, true);
  p.popClip();
}

static std::string formatRate(double value) {
  double rounded = std::round(value * 10.0) / 10.0;
  char buf[64];
  snprintf(buf, sizeof(buf), "%.1f", rounded);
  std::string s = buf;
  if (s.size() > 2 && s.substr(s.size() - 2) == ".0") s.resize(s.size() - 2);
  return s;
}

static std::string itemRateText(App& app, const ItemDef& item) {
  std::string mode = app.roomMode.empty() ? "training" : app.roomMode;
  RoomSetup setup = app.data.setupForMode(mode);
  auto isInMode = [&](const ItemDef& c) {
    if (!c.modes.empty() && std::find(c.modes.begin(), c.modes.end(), mode) == c.modes.end()) return false;
    return std::find(setup.hiddenCards.begin(), setup.hiddenCards.end(), c.key) == setup.hiddenCards.end();
  };
  const Rules& rules = setup.rules;
  auto title = [&](const std::string& key) { return app.data.text("reference", key); };
  if (item.category == "devils") {
    double total = 0;
    for (auto& c : app.data.cards()) if (c.category == "devils" && isInMode(c)) total += c.appearanceRate;
    if (total <= 0) return "";
    double share = item.appearanceRate / total * rules.devilPercent;
    return title("appearanceRate") + ": " + app.fmt(title("ratePercent"), "rate", formatRate(share));
  }
  if (item.category == "guardians" && item.guardianAttackRate > 0) {
    double total = 0;
    for (auto& c : app.data.cards()) if (c.category == "guardians" && c.guardian == item.guardian && isInMode(c)) total += c.guardianAttackRate;
    if (total <= 0) return "";
    double share = item.guardianAttackRate / total * 100.0;
    return title("guardianAttackRate") + ": " + app.fmt(title("ratePercent"), "rate", formatRate(share));
  }
  if (item.giftRate > 0) {
    double total = 0;
    for (auto& c : app.data.cards()) if (isInMode(c)) total += c.giftRate;
    return title("giftRate") + ": " + std::to_string(item.giftRate) + "/" + formatRate(total);
  }
  return "";
}

static const char* groupBreak(const ItemDef& item) {
  const std::string& cat = item.category;
  if (cat == "trade") { if (item.ability == "sacrifice") return "section"; }
  else if (cat == "weapons") { if (item.ability == "atkBy2xMP" || item.ability == "danger") return "section"; }
  else if (cat == "armor") { if (item.def == 30 || item.guardian == "venus") return "section"; }
  else if (cat == "sundries") {
    if (item.abilityValue == 20) return "section";
    if (item.ability == "removeAllCurses" || item.ability == "callPhenomenon") return "section";
  } else if (cat == "miracles") {
    if (item.atk == 25 || item.curse == "darkcloud" || item.atk == 30) return "section";
  } else if (cat == "devils") { if (item.abilityValue == 30) return "section"; }
  return nullptr;
}

struct TileLayout { const ItemDef* item; float x, y; };

static float drawElementsPage(App& app, float contentX, float contentY, float scroll) {
  auto& p = app.p;
  struct Row { std::string key; bool none = false; };
  std::vector<Row> rows;
  rows.push_back({"", true});
  for (auto& e : app.data.elements()) if (contentOn(app, e.mod)) rows.push_back({e.key, false});
  // Total height from the same increments the layout below uses, so the
  // bottom is exactly reachable (no overscroll into blank space).
  float rowsH = 0;
  for (auto& row : rows) rowsH += ((!row.none && row.key == "darkness") ? 65.0f : 36.0f) - 1.0f;
  float totalH = 100 + rowsH + 51 + 2 * 40 + 16.0f; // + bottom padding
  float x = contentX, y = contentY + 100 - scroll, w = 750;
  p.pushClip(contentX - 4, contentY, 812, 630);
  for (size_t i = 0; i < rows.size(); i++) {
    const Row& row = rows[i];
    bool tall = !row.none && row.key == "darkness";
    float h = tall ? 65 : 36;
    p.rect(x, y, w, h, theme::noteGreen, 3, 1, theme::brand);
    if (!row.none) {
      Texture icon = app.images.asset("/images/elements/" + row.key + ".webp");
      p.image(icon, x + 7, y + 7, 20, 20);
    }
    std::string desc = highlightElements(app, app.data.text("elementDescriptions", row.key));
    desc = replaceAllStr(desc, "<br>", "\n");
    if (tall) p.text(desc, x + 33, y + 4, 18, false, theme::text, 29, Align::Left, 700, false, true);
    else p.text(desc, x + 33, y + 3, 18, false, theme::text, 30, Align::Left, 700, true);
    y += h - 1;
  }
  y += 51;
  y = drawNotes(app, {"elementsNote", "lightNote"}, x, y, w);
  p.popClip();
  return std::max(0.0f, totalH - 630.0f);
}

static float drawCursesPage(App& app, float contentX, float contentY, float scroll) {
  auto& p = app.p;
  const Rules& rules = app.data.rules();
  std::vector<std::string> diseases;
  for (auto& d : rules.diseases) diseases.push_back(d.id);
  std::vector<std::string> others;
  for (auto& c : app.data.curses()) {
    if (!contentOn(app, c.mod)) continue;
    bool isDisease = std::find(diseases.begin(), diseases.end(), c.key) != diseases.end();
    if (isDisease) continue;
    if (c.key == "cold" || c.key == "fever" || c.key == "hell" || c.key == "heaven") continue;
    others.push_back(c.key);
  }
  // Layout below: 100 title, 100 per disease bubble, 10 gap, 3 notes.
  float diseaseCount = std::min((size_t)4, diseases.size());
  float totalH = 100 + diseaseCount * 100 + 10 + 3 * 40 + 16.0f; // + bottom padding
  p.pushClip(contentX - 4, contentY, 812, 630);
  float top = contentY + 100 - scroll;
  float leftX = contentX, rightX = contentX + 350;
  float y = top;
  for (size_t i = 0; i < diseases.size() && i < 4; i++) {
    drawCurseBubble(app, diseases[i], leftX, y);
    y += 100;
  }
  y += 10;
  y = drawNotes(app, {"diseasesNote", "diseaseUpgradeNote"}, leftX, y, 800);
  y = drawNotes(app, {"fogNote"}, leftX, y, 800);
  y = top;
  for (size_t i = 0; i < others.size() && i < 4; i++) {
    drawCurseBubble(app, others[i], rightX, y);
    y += 100;
  }
  p.popClip();
  return std::max(0.0f, totalH - 630.0f);
}

static float drawCatalogPage(App& app, const std::string& catKey, float contentX, float contentY, float scroll) {
  auto& p = app.p;
  // With a search query, match card names/keys across every category
  // (deck-building and similar mods bury cards deep in the catalog);
  // without one, show the current category page as before.
  std::string query = app.bibleSearch;
  std::string queryLower = toLower(query);
  bool searching = !query.empty();
  std::vector<const ItemDef*> items;
  for (auto& c : app.data.cards()) {
    if (!searching && c.shownCategory() != catKey) continue;
    if (!itemAvailable(app, c)) continue;
    if (searching) {
      bool hit = toLower(c.name).find(queryLower) != std::string::npos ||
                 c.name.find(query) != std::string::npos ||
                 toLower(c.key).find(queryLower) != std::string::npos ||
                 c.key.find(query) != std::string::npos;
      if (!hit) continue;
    }
    items.push_back(&c);
  }
  // Lay the tiles out in wrapping rows.
  std::vector<TileLayout> tiles;
  float x = 0, y = 0;
  std::string breakAfter;
  bool hasTiles = false;
  for (auto* item : items) {
    if (hasTiles && (x + 80 > 800 || !breakAfter.empty())) {
      float gap = breakAfter == "section" ? 15.0f : 5.0f;
      y += 80 + gap;
      x = 0;
      breakAfter.clear();
    }
    tiles.push_back({item, x, y});
    x += 80 + 5;
    hasTiles = true;
    const char* br = groupBreak(*item);
    if (br) breakAfter = br;
  }
  float tilesH = hasTiles ? y + 80 : 0;
  static const std::vector<std::pair<std::string, std::vector<std::string>>> noteMap = {
    {"trade", {"discardNote", "sacrificeNote"}},
    {"armor", {"bounceNote"}},
    {"miracles", {"miraclesNote", "usedMiraclesNote"}},
    {"devils", {"devilsNote"}},
  };
  std::vector<std::string> notes;
  for (auto& nm : noteMap) if (nm.first == catKey) notes = nm.second;
  // Region height first (the clamp used to use a different 540 then
  // recompute 530, overscrolling by the difference), then the true
  // content height: tiles, a 10px gap, and 40px per note.
  float regionTop = contentY + 90 + 10; // catalog grid starts after 90px preview + 10 gap
  float regionH = contentY + 630 - regionTop;
  float totalH = tilesH + (notes.empty() ? 0.0f : 10.0f + notes.size() * 40.0f) + 16.0f;

  // Preview area: hovered tile shows its card bubble and rate.
  int hovered = -1;
  p.pushClip(contentX - 4, regionTop, 812, regionH);
  for (auto& t : tiles) {
    Rect r{contentX + t.x, regionTop + t.y - scroll, 80, 80};
    Texture img = app.images.asset(app.data.itemImagePath(*t.item));
    p.image(img, r.x, r.y, 80, 80);
    if (app.hover(r) && r.y >= regionTop - 80 && r.y + 80 <= contentY + 630 + 80) hovered = t.item->id;
  }
  if (tiles.empty()) {
    p.text(app.data.nativeText("bible.noCards"), contentX + 10, regionTop + 16, 22, false, theme::text, 30);
  }
  y = regionTop + tilesH + 10 - scroll;
  for (auto& k : notes) {
    drawNote(app, k, contentX, y, 760);
    y += 40;
  }
  p.popClip();
  // Hover preview (only when the pointer is actually over the tile).
  if (hovered > 0) {
    const ItemDef& item = app.data.card(hovered);
    drawItemBubble(app, item, contentX, contentY);
    std::string rate = itemRateText(app, item);
    if (!rate.empty()) {
      p.rect(contentX + 320, contentY + 54, 380, 30, theme::noteGreen, 5, 1, theme::brand);
      p.text(rate, contentX + 329, contentY + 54, 16, false, theme::text, 28, Align::Left, 364, true);
    }
  }
  return std::max(0.0f, totalH - regionH);
}

void drawBible(App& app) {
  auto& p = app.p;
  // The Bible page has a pale green paper background with brand side borders.
  p.rect(0, 30, 1080, 660, theme::chatGreen);
  p.rect(0, 30, 10, 660, theme::brand);
  p.rect(1070, 30, 10, 660, theme::brand);
  auto pages = biblePages(app);
  if (pages.empty()) return;
  app.biblePage = std::clamp(app.biblePage, 0, (int)pages.size() - 1);
  float wheel = app.wheelDelta;
  app.wheelDelta = 0;

  // Index on the left (scrolls with the wheel over the index column, so
  // pages appended by mods at the end stay reachable).
  {
    float total = 0;
    bool prevL = false;
    for (size_t i = 0; i < pages.size(); i++) {
      bool large = i < 2;
      float h = large ? 70 : 50;
      bool section = pages[i] == "trade" || pages[i] == "devils" || pages[i] == "guardians" || pages[i] == "phenomena";
      if (section) total += prevL ? 15 : 10;
      total += h + 5;
      prevL = large;
    }
    if (app.mx < 260) {
      app.bibleIndexScroll = std::clamp(app.bibleIndexScroll - wheel * 60.0f, 0.0f, std::max(0.0f, total - 645.0f));
      wheel = 0;
    }
    app.bibleIndexScroll = std::clamp(app.bibleIndexScroll, 0.0f, std::max(0.0f, total - 645.0f));
  }
  float ix = 20, iy = 45 - app.bibleIndexScroll;
  const float iw = 220;
  bool prevLarge = false;
  for (size_t i = 0; i < pages.size(); i++) {
    const std::string& key = pages[i];
    bool large = i < 2;
    float h = large ? 70 : 50;
    bool section = key == "trade" || key == "devils" || key == "guardians" || key == "phenomena";
    if (section) iy += prevLarge ? 15 : 10;
    Rect r{ix, iy, iw, h};
    bool current = (int)i == app.biblePage;
    Color idxBg = theme::darkMode ? (current ? Color::hex(0x2763a5) : Color::hex(0x28303e))
                                  : (current ? theme::blueLight : theme::blue);
    Color idxText = theme::darkMode ? (current ? Color::hex(0xffffff) : theme::text) : theme::lavender;
    p.rect(r.x, r.y, r.w, r.h, idxBg, 5);
    p.rect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, Color(0, 0, 0, 0), 3, 1, theme::lavender);
    p.text(pageLabel(app, key), r.x + 10, r.y, large ? 40 : 30, false, idxText, h, Align::Center, r.w - 20, true);
    drawPressOverlay(app, r, 5);
    if (app.clicked(r) && !current && r.y + r.h > 30 && r.y < 690) {
      app.play("reference");
      app.biblePage = (int)i;
      app.bibleScroll = 0;
      app.wheelDelta = 0;
      // No return: fall through so the new page's content is drawn in this
      // same frame. Returning here presented one blank frame (background +
      // index only), which read as the page icons blinking on every switch.
      // The click itself is in the index column, clear of the content area.
    }
    iy += h + 5;
    prevLarge = large;
  }

  // Index scrollbar (drawn after the entries so clicks still land first).
  {
    float indexTotal = 0;
    bool prevL = false;
    for (size_t i = 0; i < pages.size(); i++) {
      bool large = i < 2;
      bool section = pages[i] == "trade" || pages[i] == "devils" || pages[i] == "guardians" || pages[i] == "phenomena";
      if (section) indexTotal += prevL ? 15 : 10;
      indexTotal += (large ? 70 : 50) + 5;
      prevL = large;
    }
    app.bibleIndexScroll = drawScrollbar(app, "bible-index", Rect{246, 45, 10, 645}, app.bibleIndexScroll,
                                         std::max(0.0f, indexTotal - 645.0f));
  }

  // Content area. Wheel over the content uses last frame's measured max
  // scroll (stable now that page heights come from the real layout).
  if (wheel != 0.0f) {
    app.bibleScroll = std::clamp(app.bibleScroll - wheel * 60.0f, 0.0f, app.bibleContentMax);
    wheel = 0;
  }
  float cx = 260, cy = 45, cw = 800, ch = 630;
  p.pushClip(cx, cy, cw, ch);
  const std::string& page = pages[app.biblePage];
  float pageMax = 0;
  if (page.rfind("mod:", 0) == 0) {
    size_t c2 = page.find(':', 4);
    std::string modId = page.substr(4, c2 - 4), name = page.substr(c2 + 1);
    if (app.modRuntime) {
      ModVNode node = app.modRuntime->renderBible(modId, name);
      if (!node.type.empty()) {
        float h = drawModVNode(app, node, cx + 16, cy + 12 - app.bibleScroll, cw - 32, 24);
        pageMax = std::max(0.0f, 12 + h + 16.0f - ch);
      }
    }
  } else if (page == "elements") pageMax = drawElementsPage(app, cx, cy, app.bibleScroll);
  else if (page == "curses") pageMax = drawCursesPage(app, cx, cy, app.bibleScroll);
  else pageMax = drawCatalogPage(app, page, cx, cy, app.bibleScroll);
  p.popClip();
  app.bibleContentMax = pageMax;
  app.bibleScroll = std::clamp(app.bibleScroll, 0.0f, pageMax);
  app.bibleScroll = drawScrollbar(app, "bible-content", Rect{1048, cy, 10, ch}, app.bibleScroll, pageMax);

  // Card search on catalog pages (also covers cards added by mods).
  if (page != "elements" && page != "curses") {
    Rect sf{cx + cw - 390, cy, 390, 36};
    textField(app, "bible.search", sf, app.bibleSearch, 64, 22, theme::input, theme::olive, false, false, app.data.nativeText("bible.searchCards"));
    if (app.bibleSearch != app.bibleSearchLast) {
      app.bibleSearchLast = app.bibleSearch;
      app.bibleScroll = 0;
    }
  }
}

} // namespace gf
