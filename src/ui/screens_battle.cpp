#include "app/app.h"
#include "game/engine.h"
#include "ui/bubble.h"
#include "ui/icons.h"
#include "ui/modview.h"
#include "ui/theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gf {

static constexpr float BY = 30;
static constexpr float BODY_H = 660;
static constexpr float BOARD_W = 680;
static constexpr float HALF = 340;
static constexpr float BOARD_H = 405;

static std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
  if (from.empty()) return s;
  size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
  return s;
}
static std::string fillText(const std::string& t, const std::string& field, int value) {
  return replaceAll(t, "{{" + field + "}}", std::to_string(value));
}
static std::string fillText(const std::string& t, const std::string& field, const std::string& value) {
  return replaceAll(t, "{{" + field + "}}", value);
}
static float easeOut(float t) { t = std::clamp(t, 0.0f, 1.0f); return 1 - (1 - t) * (1 - t); }
static float easeIn(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t; }
static float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
static float elapsedMs(App& app, const EffectState& e) { return (float)std::max(0.0, (double)app.frameNow - e.start); }

static float cardOffset(int count, int index) {
  if (count <= 0) return 0;
  float offset = count * 100 <= 300 ? index * 100.0f : index * 200.0f / (count - 1);
  return std::trunc(offset);
}

// ---------------------------------------------------------------- item summary / bubble

struct ItemSummary {
  std::string primary, secondary, markup;
};

struct PreviewState {
  int modelId = -1;
  BubbleOpts opts;
};

static ItemSummary summarizeItem(const GameData& d, const ItemDef& item, const BubbleOpts& o) {
  ItemSummary s;
  auto game = [&](const std::string& k) { return d.game(k); };
  auto abilityText = [&](const std::string& k) { return d.text("abilities", k); };
  auto curseName = [&](const std::string& k) { return d.text("curseNames", k); };
  if (item.atk > 0) {
    if (item.isArmor() || item.isSundry()) s.secondary = d.attackSummary(item.atk, 0, item.isPlusAtk);
    else s.primary = d.attackSummary(item.atk, item.hitRate, item.isPlusAtk);
  }
  if (item.def > 0) {
    std::string def = fillText(game("def"), "def", item.def);
    if (item.isWeapon()) s.secondary = def;
    else if (item.isArmor()) s.primary = def;
  }
  int damage = o.showDamage >= 0 ? o.showDamage : 0;
  bool isAttack = o.showAttackDamage;
  int cpTaken = o.cpTaken;
  int hitRate = o.hitRateOverride >= 0 ? o.hitRateOverride : 0;
  int mpBoost = o.mpBoost;
  const std::string& action = item.ability;
  std::string text = abilityText(action);
  std::string curse = item.curse.empty() ? "" : curseName(item.curse);
  int value = item.abilityValue;
  bool isPrimaryFree = s.primary.empty();
  auto waiting = [&]() { s.primary = game("counter"); s.secondary = text; };
  if (action.empty()) return s;
  if (action == "setElement") s.secondary = fillText(text, "element", d.text("elementNames", item.element));
  else if (action == "danger") s.secondary = abilityText("attackSomebody");
  else if (action == "attackDyingly") {
    if (damage > 0) s.primary = d.attackSummary(damage, hitRate, false);
    s.secondary = text;
  } else if (action == "atkBy2xMP") {
    s.primary = isAttack ? d.attackSummary(damage, 0, false) : game(action);
    s.secondary = abilityText("consumeAllMP");
  } else if (action == "dealDamage") s.primary = fillText(text, "damage", value);
  else if (action == "boostHP") s.primary = fillText(text, "hp", value);
  else if (action == "boostMP") s.primary = fillText(text, "mp", value);
  else if (action == "boostCP" || action == "takeCP") s.primary = fillText(text, "cp", value);
  else if (action == "boostHPOrDealDamage") {
    s.primary = fillText(abilityText("boostHP"), "hp", value);
    s.secondary = fillText(abilityText("orDealDamage"), "damage", value);
  } else if (action == "boostMPAndAddCurse") {
    s.primary = fillText(abilityText("boostMP"), "mp", value);
    s.secondary = curse;
  } else if (action == "boostCPToEnemy" || action == "boostCPOfEverybody") {
    s.primary = fillText(abilityText("boostCP"), "cp", value);
    s.secondary = text;
  } else if (action == "revive" || action == "setHPOfEverybody") s.markup = fillText(text, "hp", value);
  else if (action == "addCurse") s.primary = curse;
  else if (action == "addCurseOnDamage" || action == "selfCurse" || action == "selfCurseAndRedraw") {
    s.secondary = fillText(text, "curse", curse);
  } else if (action == "setCurseOfEverybody") s.markup = fillText(text, "curse", curse);
  else if (action == "counterAtk") {
    if (damage > 0) s.primary = d.attackSummary(damage, item.hitRate, false);
    else { waiting(); s.secondary = fillText(game("hitRate"), "hitRate", hitRate) + text; }
  } else if (action == "counter2xAtk") {
    if (damage > 0) s.primary = d.attackSummary(damage, 0, false);
    else waiting();
  } else if (action == "counterBoost2xMP") {
    if (mpBoost > 0) s.primary = fillText(abilityText("boostMP"), "mp", mpBoost);
    else waiting();
  } else if (action == "counterTakeCP") {
    if (cpTaken > 0) s.primary = fillText(abilityText("takeCP"), "cp", cpTaken);
    else waiting();
  } else if (action == "counterCurse") {
    if (!o.counterCurse.empty()) s.primary = curseName(o.counterCurse);
    else { waiting(); s.secondary = curse; }
  } else if (action == "boostSomething") {
    s.markup = replaceAll(text, "{{value}}", std::to_string(value));
  } else if (action == "blockWeapon" || action == "bounceMiracle" || action == "cutCost") {
    s.secondary = text;
  } else {
    std::string t = replaceAll(text, "{{value}}", std::to_string(value));
    if (isPrimaryFree) s.markup = t; else s.secondary = t;
  }
  return s;
}

static ojson liteItemJson(const ItemDef& item) {
  ojson j = ojson::object();
  j["key"] = item.key;
  j["name"] = item.name;
  j["price"] = item.price;
  j["cost"] = item.cost;
  j["element"] = item.element;
  j["atk"] = item.atk;
  j["def"] = item.def;
  j["hitRate"] = item.hitRate;
  j["ability"] = item.ability;
  j["category"] = item.category;
  j["imageName"] = item.imageName;
  return j;
}

static void drawItemBubbleNative(App& app, const ItemDef& item, float bx, float by, const BubbleOpts* o, float alpha) {
  auto& p = app.p;
  BubbleOpts opts = o ? *o : BubbleOpts{};
  ItemSummary sum = summarizeItem(app.data, item, opts);
  Color col = theme::itemColor(app.data, item).withAlpha(alpha);
  p.rect(bx, by, 300, 90, theme::page.withAlpha(alpha), 5);
  Texture art = app.images.asset(app.data.itemImagePath(item));
  p.image(art, bx + 5, by + 5, 80, 80, Color(1, 1, 1, alpha));
  if (opts.disguised) p.image(app.images.asset("/images/items/fake.webp"), bx + 5, by + 5, 80, 80, Color(1, 1, 1, 0.5f * alpha));
  // Title
  p.rect(bx + 90, by + 5, 205, 33, theme::mintPale.withAlpha(alpha), 5);
  p.rect(bx + 91, by + 6, 203, 31, Color(0, 0, 0, 0), 4, 1, theme::page.withAlpha(alpha));
  p.text(item.name, bx + 97, by + 5, 20, true, col, 34, Align::Left, 192, true);
  // Body
  p.rect(bx + 90, by + 39, 205, 46, theme::mintPale.withAlpha(alpha), 5);
  if (!item.element.empty()) {
    Texture et = app.images.asset("/images/elements/" + item.element + ".webp");
    p.image(et, bx + 93, by + 42, 20, 20, Color(1, 1, 1, alpha));
  }
  bool badgePrice = item.price > 0;
  bool badgeCost = !badgePrice && item.cost > 0;
  if (!sum.primary.empty()) {
    float w = (badgePrice || badgeCost) ? 125 : 170;
    p.text(sum.primary, bx + 118, by + 42, 20, true, col, 22, Align::Left, w, true);
  }
  if (!sum.secondary.empty()) {
    float w = badgeCost ? 150 : badgePrice ? 155 : 195;
    p.text(sum.secondary, bx + 95, by + 67, 15, false, col, 16, Align::Left, w, true);
  }
  if (!sum.markup.empty()) {
    float w = badgeCost ? 149 : badgePrice ? 157 : 206;
    p.pushClip(bx + 90, by + 39, 205, 46);
    std::string markup = replaceAll(sum.markup, "<br>", "\n");
    p.text(markup, bx + 95, by + 43, 15, false, col, 19, Align::Left, w, false, true);
    p.popClip();
  }
  if (badgePrice) {
    float px = bx + 90 + 160, py = by + 39 + 1;
    p.rect(px, py, 44, 44, theme::yellowPale.withAlpha(alpha), 22, 1, theme::khaki.withAlpha(alpha));
    std::string t = app.fmt(app.data.game("priceCP"), "price", std::to_string(item.price));
    p.text(t, px, py, 18, false, theme::text.withAlpha(alpha), 44, Align::Center, 44, true);
  } else if (badgeCost) {
    float px = bx + 90 + 153, py = by + 39 + 2;
    p.rect(px, py, 50, 42, theme::periwinkle.withAlpha(alpha), 5);
    p.text(app.data.game("cost"), px, py + 4, 16, false, theme::lavender.withAlpha(alpha), 19, Align::Center, 50, true);
    std::string t = app.fmt(app.data.game("costMP"), "mp", std::to_string(item.cost));
    p.text(t, px, py + 4 + 19, 16, false, theme::lavender.withAlpha(alpha), 19, Align::Center, 50, true);
  }
}

void drawItemBubble(App& app, const ItemDef& item, float bx, float by, const BubbleOpts* o, float alpha) {
  // Bubble wraps (flash-2013 appends an MP cost row inside the bubble)
  // compose around the native bubble; ItemBubble wraps (flash-2013's cost
  // context provider) compose around that.
  auto drawBubbleWrapped = [&]() {
    if (app.modRuntime && app.modRuntime->hasWrap("Bubble")) {
      ojson props = ojson::object();
      props["item"] = liteItemJson(item);
      ModVNode node = app.modRuntime->renderWrap("Bubble", props.dump());
      if (!node.type.empty()) {
        auto prevDrawer = app.nativeViewDrawer;
        app.nativeViewDrawer = [&app, &item, bx, by, o, alpha](float, float, float) {
          drawItemBubbleNative(app, item, bx, by, o, alpha);
          return 90.0f;
        };
        drawModVNode(app, node, bx, by, 300, 20);
        app.nativeViewDrawer = prevDrawer;
        return;
      }
    }
    drawItemBubbleNative(app, item, bx, by, o, alpha);
  };
  if (app.modRuntime && app.modRuntime->hasWrap("ItemBubble")) {
    ojson props = ojson::object();
    props["item"] = liteItemJson(item);
    ModVNode node = app.modRuntime->renderWrap("ItemBubble", props.dump());
    if (!node.type.empty()) {
      auto prevDrawer = app.nativeViewDrawer;
      app.nativeViewDrawer = [&drawBubbleWrapped](float, float, float) {
        drawBubbleWrapped();
        return 90.0f;
      };
      drawModVNode(app, node, bx, by, 300, 20);
      app.nativeViewDrawer = prevDrawer;
      return;
    }
  }
  drawBubbleWrapped();
}

// ---------------------------------------------------------------- name badge / stat bar

static Color nameColor(const GameData& d, const FighterState& f) {
  if (!f.hasUserId) return theme::indigo;
  if (f.hasAlias) return theme::brandBlue;
  return theme::brand;
}

static void drawNameBadge(App& app, const FighterState& f, float x, float y, float w = 280, float h = 30, float scale = 1.0f) {
  auto& p = app.p;
  p.rect(x, y, w, h, theme::teamGround(f.team), h * 0.5f, 1.0f, theme::teamLine(f.team));
  theme::drawTeamIcon(p, app.images, f.team, x + 7, y + (h - 20 * scale) * 0.5f, 20 * scale);
  p.text(f.shownName(), x + 30, y, 20 * scale, true, nameColor(app.data, f), h, Align::Center, w - 50, true);
}

static void drawStatBar(App& app, int team, int hp, int mp, int cp, float x, float y, float w = 440, float h = 50) {
  auto& p = app.p;
  p.rect(x, y, w, h, theme::teamGround(team), 25, 1, theme::teamLine(team));
  auto digits = [](int v) { return std::min(1.0f, 2.3f / std::max(1.0f, (float)std::to_string(v).size())); };
  auto cell = [&](const char* label, int value, float lx, float bx) {
    p.text(label, x + lx, y, 30, true, theme::slate, h, Align::Right, 60);
    p.text(std::to_string(value), x + bx, y, 40 * digits(value), true, theme::text, h, Align::Right, 70);
  };
  cell(app.data.game("hp").c_str(), hp, 10, 70);
  cell(app.data.game("mp").c_str(), mp, 150, 205);
  cell(app.data.game("cp").c_str(), cp, 280, 340);
}

// ---------------------------------------------------------------- panel looks

struct PanelLook {
  bool valid = false;
  std::string text;
  Color color = theme::text;
  Color background = theme::mintPale;
  std::string element; // empty = no element icon/frame color is text
  bool hasElement = false;
  bool framed = false;
};

static PanelLook panelLook(App& app, Battle& b, int side) {
  auto& d = app.data;
  PanelLook out;
  const PanelState& ps = b.board.panels[side];
  if (!ps.visible) return out;
  int attackSide = b.board.attackSide;
  if (ps.isAttack) {
    std::vector<const ItemDef*> items;
    for (auto& c : b.board.cards[attackSide]) if (c.hasFace && c.modelId > 0) items.push_back(&d.card(c.modelId));
    if (items.size() >= 2 && items[0]->ability == "callPhenomenon") items.erase(items.begin());
    if (items.empty()) {
      out.valid = true; out.text = d.game("pray"); out.color = Color::hex(0xddeeee); out.background = Color::hex(0x008888);
      return out;
    }
    int override = ps.attackOverride;
    int hitRate = ps.hasHitRateOverride ? ps.hitRateOverride : 0;
    if (!hasAttackValue(items, override)) return out;
    std::string element;
    if (!ps.isFiltered) element = getAttackElement(items);
    int displayHit = hitRate > 0 ? hitRate : items[0]->hitRate;
    out.valid = true;
    out.text = d.attackSummary(calculateAttackDamage(items, override), displayHit, false);
    out.color = theme::elementColor(d, element);
    out.background = theme::mintPale;
    out.element = element;
    out.hasElement = !element.empty();
    out.framed = true;
    return out;
  }
  // defense panel
  int targetSide = 1 - attackSide;
  std::vector<const ItemDef*> items;
  for (auto& c : b.board.cards[targetSide]) if (c.hasFace && c.modelId > 0) items.push_back(&d.card(c.modelId));
  if (items.empty()) {
    out.valid = true; out.text = d.game("forgive"); out.color = Color::hex(0xeedddd); out.background = Color::hex(0xaa4444);
    return out;
  }
  // Incoming attack info for the response.
  std::vector<const ItemDef*> attackItems;
  for (auto& c : b.board.cards[attackSide]) if (c.hasFace && c.modelId > 0) attackItems.push_back(&d.card(c.modelId));
  if (attackItems.size() >= 2 && attackItems[0]->ability == "callPhenomenon") attackItems.erase(attackItems.begin());
  const ItemDef* answer = nullptr;
  for (auto* m : items) if (m->ability != "filterAtkElement") { answer = m; break; }
  std::string response;
  if (answer && !attackItems.empty()) {
    const ItemDef& first = *attackItems[0];
    int category = first.ability == "categoryWeapons" ? 1 : d.categoryIndex(first.category);
    std::string element;
    if (!b.board.panels[attackSide].isFiltered) element = getAttackElement(attackItems);
    response = weaponResponseAction(*answer, category, element);
  }
  if (!response.empty()) {
    out.valid = true;
    out.text = d.game(response);
    out.color = theme::responseBackgroundColor(response);
    out.background = theme::responseTextColor(response);
    return out;
  }
  std::string element = getSharedElement(items);
  int sum = 0;
  for (auto* m : items) sum += m->def;
  out.valid = true;
  out.text = app.fmt(d.game("def"), "def", std::to_string(sum));
  out.color = theme::elementColor(d, element);
  out.background = theme::mintPale;
  out.element = element;
  out.hasElement = !element.empty();
  out.framed = true;
  return out;
}

static void drawPanel(App& app, Battle& b, int side) {
  PanelLook look = panelLook(app, b, side);
  if (!look.valid) return;
  auto& p = app.p;
  float x = 40 + side * HALF, y = BY + 365;
  p.rect(x, y, 260, 40, look.background, 10);
  if (look.framed) p.rect(x, y, 260, 40, Color(0, 0, 0, 0), 10, 4, theme::elementColor(app.data, look.element));
  if (look.hasElement) {
    Texture et = app.images.asset("/images/elements/" + look.element + ".webp");
    p.image(et, x + 10, y + 10, 20, 20);
  }
  p.text(look.text, x + 5, y, 28, true, look.color, 40, Align::Center, 250, true);
}

// ---------------------------------------------------------------- board / effects

static void drawBoard(App& app, Battle& b, PreviewState& preview) {
  auto& p = app.p;
  const double t = (double)app.frameNow;

  // Badges.
  for (int side = 0; side < 2; side++) {
    int id = b.board.badgeFighter[side];
    if (id >= 0) {
      FighterState* f = b.fighter(id);
      if (!f) continue;
      float x = 30 + side * HALF, y = BY + 15;
      if (b.board.badgeCover[side]) {
        p.rect(x, y, 280, 30, theme::violet.withAlpha(0.65f), 15);
      } else {
        drawNameBadge(app, *f, x, y, 280, 30);
      }
    }
  }
  // Guardian.
  if (b.board.hasGuardian && !b.board.guardian.empty()) {
    Texture gt = app.images.asset("/images/guardians/large/" + b.board.guardian + ".webp");
    p.image(gt, 20 + b.board.attackSide * HALF, BY + 55, 300, 300);
  }
  // Flash.
  if (b.board.flashSide >= 0) {
    float x = 20 + b.board.flashSide * HALF, y = BY + 160;
    p.rect(x, y, 300, 190, theme::yellow, 10);
    p.text(app.data.game("flash"), x + 20, y + 45, 70, true, theme::cream, 100, Align::Center, 260, true);
  }
  // Cards, sorted by key so that cards keep their z-order while sliding.
  struct CardRef { BoardCardState* card; int side; int index; int count; };
  std::vector<CardRef> refs;
  for (int side = 0; side < 2; side++) {
    int n = (int)b.board.cards[side].size();
    for (int i = 0; i < n; i++) refs.push_back({&b.board.cards[side][i], side, i, n});
  }
  std::sort(refs.begin(), refs.end(), [](const CardRef& a, const CardRef& b2) { return a.card->key < b2.card->key; });
  for (auto& ref : refs) {
    BoardCardState& c = *ref.card;
    // Attack/defense cards stack vertically (the offset is the Y translate
    // in the web client's board.css), not sideways.
    float x = 20 + ref.side * HALF;
    float y = BY + 60 + cardOffset(ref.count, ref.index);
    if (c.cover) {
      p.rect(x, y, 300, 90, theme::violet.withAlpha(0.65f), 5);
    } else if (c.hasFace && c.modelId > 0) {
      const ItemDef& item = app.data.card(c.modelId);
      BubbleOpts o;
      o.disguised = c.disguised;
      if (c.showDamage >= 0) { o.showDamage = c.showDamage; o.showAttackDamage = c.showAttackDamage; }
      if (c.hitRateOverride >= 0) o.hitRateOverride = c.hitRateOverride;
      o.mpBoost = c.mpBoost; o.cpTaken = c.cpTaken; o.counterCurse = c.counterCurse;
      if (preview.modelId < 0 && app.hover(Rect{x, y, 300, 90})) {
        preview.modelId = c.modelId;
        preview.opts = o;
      }
      if (c.fading && c.fadingModelId > 0) {
        float k = clamp01((float)((t - c.fadingStart) / 750.0));
        drawItemBubble(app, app.data.card(c.fadingModelId), x, y, &o, 1.0f - k);
      }
      drawItemBubble(app, item, x, y, &o);
    }
    if (c.glowType != 0) {
      double dur = c.glowType == 1 ? 500.0 : 1000.0;
      float k = clamp01((float)((t - c.glowStart) / dur));
      if (k < 1.0f) {
        float a = 1.0f - std::fabs(k * 2.0f - 1.0f);
        p.rect(x, y, 300, 90, theme::page.withAlpha(a), 5);
      }
    }
  }
  // Panels.
  drawPanel(app, b, 0);
  drawPanel(app, b, 1);
  // Target arrow.
  if (b.board.targetSide >= 0) {
    bool dark = b.doomLimit >= 0 && b.doomCount >= b.doomLimit && b.fogState != "on";
    std::string svg = b.board.targetSide == 0 ? theme::rotateSvg(icons::TARGET_ARROW, 180) : std::string(icons::TARGET_ARROW);
    Texture at = app.images.svg(svg, 120, 120);
    p.icon(at, HALF - 30, BY + 0, 60, 60, dark ? theme::ink : theme::hotPink);
  }
  // Banners.
  if (b.board.banner == "opening") {
    float x = 20, y = BY + 110, w = 2 * HALF - 40;
    auto drawNativeOpening = [&]() {
      p.rect(x, y, w, 200, theme::brand, 25);
      std::string text = replaceAll(app.data.game("opening"), "<br>", "\n");
      p.text(text, x, y + 30, 48, true, theme::mint, 75, Align::Center, w, false, true);
    };
    bool wrapped = false;
    if (app.modRuntime && app.modRuntime->hasWrap("OpeningBanner")) {
      ModVNode node = app.modRuntime->renderWrap("OpeningBanner", "{}");
      if (!node.type.empty()) {
        auto prevDrawer = app.nativeViewDrawer;
        app.nativeViewDrawer = [&drawNativeOpening](float, float, float) {
          drawNativeOpening();
          return 200.0f;
        };
        drawModVNode(app, node, x, y, w, 24);
        app.nativeViewDrawer = prevDrawer;
        wrapped = true;
      }
    }
    if (!wrapped) drawNativeOpening();
  } else if (b.board.banner == "apocalypse") {
    float x = 20, y = BY + 135, w = 2 * HALF - 40;
    p.rect(x, y, w, 150, theme::ink, 25);
    p.text(app.data.game("tiebreak"), x + 10, y + 15, 48, true, theme::orangeDark, 60, Align::Center, w - 20, true);
    p.text(app.data.game("tiebreakBody"), x + 10, y + 75, 48, true, theme::pinkLight, 60, Align::Center, w - 20, true);
  }
  // Ending.
  if (b.board.ending) {
    bool draw = b.board.winners.empty();
    float x = 20, y = BY + (draw ? 150 : 60), w = 2 * HALF - 40;
    Color bg = draw ? theme::purpleBright : theme::hotPink;
    p.rect(x, y, w, 100, bg, 25);
    p.text(app.data.game(draw ? "endingDraw" : "endingWin"), x + 10, y, 60, true, theme::roseWhisper, 100, Align::Center, w - 20, true);
    float wy = y + 100 + 25;
    for (int id : b.board.winners) {
      if (FighterState* f = b.fighter(id)) {
        drawNameBadge(app, *f, x + 180, wy, 280, 30);
        wy += 35;
      }
    }
  }
}

static void drawCurseCard(App& app, const std::string& curse, float x, float y) {
  auto& p = app.p;
  Color bg = theme::curseTextColor(app.data, curse);
  p.rect(x, y, 280, 150, bg, 25);
  Texture img = app.images.asset("/images/curses/medium/" + curse + ".webp");
  p.image(img, x + 110, y + 20, 60, 32);
  p.text(app.data.text("curseNames", curse), x + 10, y + 60, 60, true, theme::text, 80, Align::Center, 260, true, false, theme::neutral);
}

static void drawEffectsNative(App& app, Battle& b) {
  auto& p = app.p;
  const double t = (double)app.frameNow;
  for (EffectState& e : b.effects) {
    float k = clamp01((float)((t - e.start) / std::max(1.0, e.duration)));
    const std::string& kind = e.kind;
    if (kind == "outcome") {
      float x = 30 + HALF, y = BY + 55;
      float startOffset = e.word == "hit" ? -50.0f : e.word == "miss" ? 50.0f : 0.0f;
      float dur = 250.0f;
      float kk = easeOut(clamp01((float)(elapsedMs(app, e) / dur)));
      float off = startOffset * (1 - kk);
      p.pushClip(x, y, 280, 100);
      Color bg = e.word == "darkcloud" ? Color::hex(0xaa55cc) : e.word == "miss" ? theme::yellowWhisper : Color::hex(0xffcccc);
      Color fg = e.word == "darkcloud" ? Color::hex(0xffeeff) : e.word == "miss" ? theme::text : theme::redDark;
      p.rect(x, y + off, 280, 100, bg, 25);
      if (e.word != "darkcloud") p.rect(x, y + off, 280, 100, Color(0, 0, 0, 0), 25, 2, fg);
      p.text(app.data.text("effects", e.word), x + 10, y + off, 70, true, fg, 100, Align::Center, 260, true);
      p.popClip();
    } else if (kind == "word") {
      int side = e.side;
      bool poor = e.word == "poor";
      float x = 30 + side * HALF, y = BY + (poor ? 200 : 130);
      float start = poor ? 150.0f : 180.0f;
      float kk = easeOut(clamp01((float)(elapsedMs(app, e) / 250.0)));
      float off = start * (1 - kk);
      Color bg = theme::mint, fg = theme::green;
      float border = 0; Color borderCol = fg;
      if (e.word == "pray") { bg = Color::hex(0x008888); fg = Color::hex(0xddeeee); }
      else if (e.word == "safe") { bg = theme::mint; fg = theme::green; border = 5; }
      else if (poor) { bg = theme::cream; fg = theme::rose; border = 5; }
      else if (e.word == "bounce" || e.word == "reflect" || e.word == "block") {
        bg = theme::responseTextColor(e.word);
        fg = theme::responseBackgroundColor(e.word);
      }
      p.rect(x, y + off, 280, 150, bg, 25, border, borderCol);
      p.text(app.data.text("effects", e.word), x + 10, y + off, 80, true, fg, 150, Align::Center, 260, true);
    } else if (kind == "modevent") {
      // A streamed mod event: its executed picture vnode when a client
      // handler produced one, else the generic payload text.
      float x = 20, y = BY + 130, w = 2 * HALF - 40;
      if (e.modNode) {
        p.rect(x, y, w, 210, theme::brand, 25);
        drawModVNode(app, *e.modNode, x + 20, y + 24, w - 40, 34);
      } else {
        p.rect(x, y, w, 130, theme::brand, 25);
        p.text(e.word, x + 16, y + 12, 44, true, theme::mint, 60, Align::Center, w - 32, true, true);
      }
    } else if (kind == "damage") {
      int side = e.side;
      float x = 30 + side * HALF, y = BY + 130;
      float fall = e.dark ? 500.0f : 150.0f;
      float kk = easeOut(clamp01((float)(elapsedMs(app, e) / fall)));
      float off = -150.0f * (1 - kk);
      Color bg = e.dark ? theme::elementColor(app.data, "darkness") : theme::text;
      Color dmgOutline = theme::neutral;
      if (theme::darkMode) {
        // The mod keeps the damage panel on the night background with a
        // night-colored outline instead of the flipped light text color.
        bg = Color::hex(0x0c0f14);
        dmgOutline = Color::hex(0x0c0f14);
      }
      p.pushClip(x, y, 280, 150);
      p.rect(x, y + off, 280, 150, bg, 25);
      p.text(std::to_string(e.amount), x + 5, y + off + 2, 100, true, theme::redDark, 120, Align::Center, 270, true, false, dmgOutline);
      p.text(app.data.text("effects", "damage"), x + 20, y + off + 100, 32, true, theme::redDark, 50, Align::Right, 240, true, false, dmgOutline);
      p.popClip();
    } else if (kind == "stat") {
      int side = e.side;
      float x = 30 + side * HALF, y = BY + 80;
      if (e.stat == "cp") {
        float kk = easeOut(clamp01((float)(elapsedMs(app, e) / 1000.0)));
        float off = 130.0f * (1 - kk);
        p.rect(x + 60, y + off, 160, 160, theme::yellowPale, 80, 4, theme::khaki);
        std::string text = app.fmt(app.data.text("effects", "cp"), "cp", std::to_string(e.amount));
        p.text(text, x + 65, y + off, 70, true, theme::text, 160, Align::Center, 150, true);
      } else {
        float kk = easeOut(clamp01((float)(elapsedMs(app, e) / 1000.0)));
        float off = 130.0f * (1 - kk);
        Color bg = e.stat == "hp" ? theme::greenBright : theme::periwinkle;
        Color fg = e.stat == "hp" ? theme::mint : theme::lavender;
        p.rect(x, y + off, 280, 150, bg, 25);
        std::string text = app.fmt(app.data.text("effects", e.stat), e.stat, std::to_string(e.amount));
        p.text(text, x + 10, y + off, 80, true, fg, 150, Align::Center, 260, true);
      }
    } else if (kind == "coins") {
      float amountK = easeOut(clamp01((float)(elapsedMs(app, e) / 750.0)));
      bool same = e.from == e.to;
      float startX = 90 + e.from * HALF, endX = 90 + e.to * HALF;
      float endTop = e.hasItem ? (same ? 100.0f : 225.0f) : 125.0f;
      float startTop = e.hasItem ? 225.0f : 125.0f;
      float x = startX + (endX - startX) * amountK;
      float y = BY + startTop + (endTop - startTop) * amountK;
      p.rect(x, y, 160, 160, theme::yellowPale, 80, 4, theme::khaki);
      std::string text = app.fmt(app.data.text("effects", "cp"), "cp", std::to_string(e.amount));
      p.text(text, x + 5, y, 70, true, theme::text, 160, Align::Center, 150, true);
    } else if (kind == "item") {
      const ItemDef& item = app.data.card(e.modelId);
      float amountK = easeOut(clamp01((float)(elapsedMs(app, e) / 750.0)));
      bool same = e.from == e.to;
      float startX = 20 + e.from * HALF, endX = 20 + e.to * HALF;
      float startTop = e.isAlone ? 260.0f : 160.0f;
      float endTop = e.isAlone ? (same ? 160.0f : 260.0f) : (same ? 260.0f : 160.0f);
      float x = startX + (endX - startX) * amountK;
      float y = BY + startTop + (endTop - startTop) * amountK;
      BubbleOpts o;
      drawItemBubble(app, item, x, y, &o);
    } else if (kind == "removal") {
      float x = 20 + e.side * HALF, y = BY + 60;
      p.pushClip(x, y, 300, 290);
      int n = (int)e.models.size();
      for (int i = 0; i < n; i++) {
        int mid = e.models[i];
        if (mid <= 0) continue;
        float wy = cardOffset(n, i);
        float kk = (float)elapsedMs(app, e) / 500.0f;
        float off = (e.isOffering ? -90.0f : 90.0f) * clamp01(kk);
        p.pushClip(x, y + wy, 300, 90);
        BubbleOpts o;
        drawItemBubble(app, app.data.card(mid), x, y + wy + off, &o);
        p.popClip();
      }
      p.popClip();
    } else if (kind == "curse" || kind == "disease") {
      float x = 30 + e.side * HALF;
      if (kind == "curse") {
        float y = BY + 80;
        float top;
        float el = (float)elapsedMs(app, e);
        float dur = 750.0f;
        if (el < dur * 0.667f) {
          float kk = easeOut(el / (dur * 0.667f));
          top = -150.0f + 200.0f * kk;
        } else {
          float kk = easeIn(clamp01((el - dur * 0.667f) / (dur * 0.333f)));
          top = 50.0f - 50.0f * kk;
        }
        p.pushClip(x, y, 280, 200);
        drawCurseCard(app, e.curse, x, y + top);
        p.popClip();
      } else {
        float kk = easeIn(clamp01((float)(elapsedMs(app, e) / 750.0)));
        float top = 80.0f + 50.0f * kk;
        drawCurseCard(app, e.curse, x, BY + top);
      }
    } else if (kind == "disease-worse" || kind == "heaven") {
      float x = 30 + e.side * HALF, y = BY + 130;
      p.pushClip(x, y, 280, 150);
      float el = (float)elapsedMs(app, e);
      float kk = easeOut(clamp01(el / 750.0f));
      if (kind == "heaven" && el > 300.0f) drawCurseCard(app, e.curse, x, y - 150 * (1 - kk));
      if (!e.curse2.empty()) drawCurseCard(app, e.curse2, x, y + 150 * kk);
      drawCurseCard(app, e.curse, x, y + (e.curse2.empty() ? 0 : 150 * (1 - kk)));
      p.popClip();
    } else if (kind == "curses-removed") {
      float x = 30 + e.side * HALF, y = BY + 55;
      p.pushClip(x, y, 280, 280);
      float kk = easeIn(clamp01((float)(elapsedMs(app, e) / 1500.0)));
      float top = 130.0f - 280.0f * kk;
      drawCurseCard(app, e.curse.empty() ? "cold" : e.curse, x, y + top);
      p.popClip();
    } else if (kind == "guardian") {
      float x = 20 + e.side * HALF, y = BY + 55;
      p.pushClip(x, y, 300, 300);
      Texture gt = app.images.asset("/images/guardians/large/" + e.curse + ".webp");
      float el = (float)elapsedMs(app, e);
      float ox = 0, oy = 0;
      if (e.word == "arrives") { float kk = easeOut(clamp01(el / 2000.0f)); oy = 300 * (1 - kk); }
      else if (e.word == "attacks") { float kk = easeOut(clamp01(el / 500.0f)); ox = -300 * (1 - kk); }
      else if (e.word == "leaves") { float kk = easeIn(clamp01(el / 1000.0f)); oy = 300 * kk; }
      p.image(gt, x + ox, y + oy, 300, 300);
      p.popClip();
    } else if (kind == "confusion") {
      float x = 30;
      float el = (float)elapsedMs(app, e);
      float phase = el / 1000.0f;
      float top = 130.0f;
      if (phase < 0.25f) top = 130 + (60 - 130) * easeIn(phase / 0.25f);
      else if (phase < 0.5f) top = 60 + (130 - 60) * easeOut((phase - 0.25f) / 0.25f);
      else if (phase < 0.75f) top = 130 + (200 - 130) * easeIn((phase - 0.5f) / 0.25f);
      else top = 200 + (130 - 200) * easeOut((phase - 0.75f) / 0.25f);
      p.rect(x, BY + top, 280, 150, theme::orange, 25);
      p.rect(x + 10, BY + top + 10, 260, 130, Color(0, 0, 0, 0), 15, 10, theme::peach);
      p.rect(x + 30, BY + top + 30, 220, 90, Color(0, 0, 0, 0), 10, 10, theme::peach);
      p.rect(x + 50, BY + top + 50, 180, 50, Color(0, 0, 0, 0), 5, 10, theme::peach);
      p.text(app.data.text("effects", "confusion"), x + 10, BY + top + 25, 80, true, theme::text, 150, Align::Center, 260, true, false, theme::peach);
    } else if (kind == "redraw") {
      float x = 30 + e.side * HALF, y = BY + 105;
      float kk = easeIn(clamp01((float)(elapsedMs(app, e) / 1000.0)));
      float h = 200 * kk;
      p.rect(x, y + (200 - h) / 2, 280, h, theme::peach, 25, 10, theme::orange);
      if (kk > 0.5f) p.text(app.data.text("effects", "redraw"), x + 10, y, 60, true, theme::cream, 200, Align::Center, 260, true, false, theme::orange);
    } else if (kind == "death") {
      float x = 20 + e.side * HALF, y = BY + 55;
      p.pushClip(x, y, 300, 300);
      float kk = easeIn(clamp01((float)(elapsedMs(app, e) / 3000.0)));
      float top = 100 - 300 * kk;
      p.rect(x, y + top, 300, 200, theme::redBright, 25);
      p.text(app.data.text("effects", "die"), x + 10, y + top, 100, true, theme::roseWhisper, 200, Align::Center, 280, true, false, theme::text);
      p.popClip();
    } else if (kind == "purchase") {
      float x = 20 + e.side * HALF, y = BY + 60 + (e.isBought ? 0 : 200);
      p.rect(x, y, 300, 90, theme::rose, 20, 2, theme::cream);
      p.text(app.data.game(e.isBought ? "doBuy" : "doNotBuy"), x + 15, y, 50, true, theme::cream, 90, Align::Center, 270, true);
    } else if (kind == "exchange") {
      float x = HALF - 140, y = BY + 180;
      drawStatBar(app, 0, e.beforeHp, e.beforeMp, e.beforeCp, x, y, 440, 50);
      if (k > 0.2f) {
        Texture sw = app.images.svg(icons::SWAP_ARROW_ICON, 280, 140);
        p.icon(sw, x + 150, y + 50, 140, 70, theme::oliveBright);
      }
      if (k > 0.45f) drawStatBar(app, 0, e.afterHp, e.afterMp, e.afterCp, x, y + 120, 440, 50);
    }
  }
}

static void drawEffects(App& app, Battle& b) {
  if (app.modRuntime && app.modRuntime->hasWrap("EffectsView")) {
    ojson props = ojson::object();
    props["battle"] = app.liteBattleJson();
    ModVNode node = app.modRuntime->renderWrap("EffectsView", props.dump());
    if (!node.type.empty()) {
      auto prevDrawer = app.nativeViewDrawer;
      app.nativeViewDrawer = [&app, &b](float, float, float) {
        drawEffectsNative(app, b);
        return 300.0f;
      };
      drawModVNode(app, node, 20, BY + 55, 2 * HALF - 40, 24);
      app.nativeViewDrawer = prevDrawer;
      return;
    }
  }
  drawEffectsNative(app, b);
}

// ---------------------------------------------------------------- hand

struct CardLabel {
  bool valid = false;
  std::string text;
  Color color = theme::text;
  Color background = theme::mintPale;
  bool hasBorder = false;
  Color border = theme::khaki;
  bool hasBackground = true;
};

static std::string responseTo(Battle& b, const ItemDef& item) {
  int attackSide = b.board.attackSide;
  std::vector<const ItemDef*> attackItems = b.boardModels(attackSide);
  if (attackItems.size() >= 2 && attackItems[0]->ability == "callPhenomenon") attackItems.erase(attackItems.begin());
  if (attackItems.empty()) return "";
  const ItemDef& first = *attackItems[0];
  int category = first.ability == "categoryWeapons" ? 1 : b.app.data.categoryIndex(first.category);
  bool filtered = !b.board.panels[attackSide].isFiltered ? false : true;
  // The incoming panel's filtered flag is false at the start of defense.
  std::string element = getAttackElement(attackItems);
  (void)filtered;
  return weaponResponseAction(item, category, element);
}

static CardLabel labelOf(App& app, Battle& b, const HandCardState& card, const ItemDef& item) {
  auto& d = app.data;
  CardLabel out;
  bool choosing = b.phase == BattlePhase::Attack || b.phase == BattlePhase::Defense;
  bool defending = b.phase == BattlePhase::Defense;
  auto withValue = [&](const std::string& key, const std::string& name, int value) {
    return fillText(d.game(key), name, value);
  };
  bool isPlain = item.isWeapon() || item.isMiracle();
  auto selected = b.chosenModels();
  bool isSelling = choosing && !selected.empty() && selected[0]->ability == "sell";
  if (isSelling) {
    if (item.price <= 0) return out;
    out.valid = true; out.text = withValue("priceCP", "price", item.price); out.color = theme::text;
    out.background = theme::yellowPale; out.border = theme::khaki; out.hasBorder = true;
    return out;
  }
  bool canCutCost = choosing && selected.size() > 0 && !isRemovalAction(selected[0]->ability);
  if (canCutCost) {
    bool anyMiracle = false; for (auto* m : selected) if (m->isMiracle()) anyMiracle = true;
    if (!anyMiracle) canCutCost = false;
  }
  if (canCutCost && item.ability == "cutCost" && (b.chosenKeys.empty() || !selected.empty())) {
    // Shown on cards that can be played without their cost next to a miracle.
    if (b.chosenKeys.size() > 0) {
      const HandCardState* firstCard = b.findCardByKey(b.chosenKeys[0]);
      if (!firstCard || firstCard->key != card.key) {
        out.valid = true; out.text = d.game("cutCost"); out.color = theme::lavender; out.background = theme::periwinkle;
        return out;
      }
    }
  }
  if (b.canChoose(card)) {
    if (defending) {
      std::string response = responseTo(b, item);
      if (!response.empty()) {
        out.valid = true; out.text = d.game(response);
        out.color = theme::responseBackgroundColor(response);
        out.background = theme::responseTextColor(response);
        return out;
      }
      if (isPlain && item.def > 0) {
        out.valid = true; out.text = withValue("def", "def", item.def); out.color = theme::itemColor(d, item);
        return out;
      }
    } else if ((item.isArmor() || item.isSundry()) && item.atk > 0 && hasAttackValue(b.defenseItems(), b.attackOverride)) {
      out.valid = true; out.text = d.attackSummary(item.atk, 0, item.isPlusAtk); out.color = theme::itemColor(d, item);
      return out;
    }
  }
  if (isPlain) {
    if (item.atk > 0) {
      out.valid = true; out.text = d.attackSummary(item.atk, item.hitRate, item.isPlusAtk); out.color = theme::itemColor(d, item);
    }
    return out;
  }
  if (item.isArmor() && item.def > 0) {
    out.valid = true; out.text = withValue("def", "def", item.def); out.color = theme::itemColor(d, item);
  }
  return out;
}

static void drawHandCard(App& app, Battle& b, HandCardState& card, float x, float y, bool isTrade, PreviewState* preview = nullptr) {
  auto& p = app.p;
  const double t = (double)app.frameNow;
  Rect face{x, y, 80, 80};
  if (card.modelId <= 0) {
    // Empty place: two flaps.
    float openness = 0;
    if (card.opening) openness = clamp01((float)((t - card.coverSince) / 250.0));
    float topOff = -40.0f * openness;
    float botOff = 40.0f * openness;
    p.pushClip(x, y, 80, 80);
    p.rect(x, y + topOff, 80, 40, theme::page);
    p.rect(x + 2, y + topOff + 2, 76, 36, Color(0, 0, 0, 0), 0, 1, theme::mintPale);
    p.rect(x, y + 40 + botOff, 80, 40, theme::page);
    p.rect(x + 2, y + 42 + botOff, 76, 36, Color(0, 0, 0, 0), 0, 1, theme::mintPale);
    p.popClip();
    return;
  }
  const ItemDef* real = app.data.cardOrNull(card.modelId);
  if (!real) return;
  bool canChoose = b.canChoose(card);
  float scale = isTrade ? 80.0f / 80.0f : 1.0f;
  (void)scale;
  // Face image.
  p.pushClip(x, y, 80, 80);
  Texture img = app.images.asset(app.data.itemImagePath(*real));
  p.image(img, x, y, 80, 80);
  if (card.fakeModelId) {
    const ItemDef* fake = app.data.cardOrNull(card.fakeModelId);
    if (fake) {
      float alpha = card.waking ? clamp01(1.0f - (float)((t - card.wakeSince) / 500.0)) : 1.0f;
      p.image(app.images.asset(app.data.itemImagePath(*fake)), x, y, 80, 80, Color(1, 1, 1, alpha));
      p.image(app.images.asset("/images/items/fake.webp"), x, y, 80, 80, Color(1, 1, 1, 0.5f * alpha));
    }
  }
  p.popClip();
  bool choosingNow = b.phase == BattlePhase::Attack || b.phase == BattlePhase::Defense;
  if (preview && preview->modelId < 0 && !card.cover && app.hover(face) && (!choosingNow || canChoose)) {
    const ItemDef* shown = card.fakeModelId ? app.data.cardOrNull(card.fakeModelId) : real;
    if (shown) preview->modelId = shown->id;
  }
  if (card.used) {
    Rect ur{x + 80 - 22, y + 2, 20, 20};
    p.rect(ur.x, ur.y, ur.w, ur.h, theme::page, 5);
    Texture sel = app.images.svg(icons::SELECTION_ICON, 80, 80);
    p.icon(sel, ur.x, ur.y, 20, 20, theme::mintPale);
  }
  bool chosen = card.chosen;
  if (chosen) p.rect(x, y, 80, 80, Color(0, 0, 0, 0), 0, 5, theme::mintPale);
  bool choosing = b.phase == BattlePhase::Attack || b.phase == BattlePhase::Defense;
  if (choosing && !canChoose) p.rect(x, y, 80, 80, Color(0, 0, 0, 0.5f));
  if (!isTrade && canChoose) drawPressOverlay(app, face, 0);
  if (!isTrade && !b.isPlaying() && choosing && app.clicked(face)) {
    b.toggleCard(card.key);
  }
  if (isTrade && choosing && b.phase == BattlePhase::Attack && b.canChoose(card) && app.clicked(face)) {
    b.toggleCard(card.key);
  }
  // Gift flaps over a filled card while it is opening.
  if (card.cover) {
    float openness = card.opening ? clamp01((float)((t - card.coverSince) / 250.0)) : 0.0f;
    float topOff = -40.0f * openness, botOff = 40.0f * openness;
    p.pushClip(x, y, 80, 80);
    p.rect(x, y + topOff, 80, 40, theme::page);
    p.rect(x + 2, y + topOff + 2, 76, 36, Color(0, 0, 0, 0), 0, 1, theme::mintPale);
    p.rect(x, y + 40 + botOff, 80, 40, theme::page);
    p.rect(x + 2, y + 42 + botOff, 76, 36, Color(0, 0, 0, 0), 0, 1, theme::mintPale);
    p.popClip();
  } else if (!isTrade) {
    const ItemDef* shown = card.fakeModelId ? app.data.cardOrNull(card.fakeModelId) : real;
    if (shown) {
      CardLabel label = labelOf(app, b, card, *shown);
      if (label.valid) {
        Color bg = label.hasBackground ? label.background : theme::mintPale;
        p.rect(x, y + 78, 80, 22, bg, 6, label.hasBorder ? 1 : 0, label.border);
        p.text(label.text, x + 1, y + 78, 18, true, label.color, 21, Align::Center, 78, true);
      }
    }
  }
}

static void drawHandNative(App& app, Battle& b, PreviewState& preview) {
  auto& p = app.p;
  const double t = (double)app.frameNow;
  int count = (int)b.hand.size();
  int rows = 2, cols = 9;
  if (count > 18) {
    for (; rows < 12; rows++) {
      cols = (9 * rows) / 2;
      if (cols * rows >= count) break;
    }
  }
  float handX = 10, handY = BY + 367;
  float width = (cols - 1) * 82.0f + 80, height = 292.0f + (rows - 2) * 102.0f;
  p.pushClip(handX, handY, width, height);
  int n = (int)b.hand.size();
  for (int i = 0; i < n; i++) {
    HandCardState& card = b.hand[i];
    int cell;
    if (card.used) cell = rows * cols - (n - i);
    else cell = card.place;
    cell = std::clamp(cell, 0, rows * cols - 1);
    int col = cell % cols, row = cell / cols;
    float x = handX + col * 82.0f;
    float y = handY + 88.0f + row * 102.0f;
    if (card.animFromCell >= 0) {
      float k = clamp01((float)((t - card.animStart) / 500.0));
      if (k >= 1.0f) {
        card.animFromCell = -1;
      } else {
        float e = easeOut(k);
        int oc = card.animFromCell % cols, orow = card.animFromCell / cols;
        float ox = handX + oc * 82.0f, oy = handY + 88.0f + orow * 102.0f;
        x = ox + (x - ox) * e;
        y = oy + (y - oy) * e;
      }
    }
    drawHandCard(app, b, card, x, y, false, &preview);
  }
  p.popClip();
  if (b.hasTrade) {
    HandCardState& trade = b.tradeCard;
    drawHandCard(app, b, trade, 2 * HALF - 14, BY + 367, true, &preview);
    // Streamed mods' additions after the trade card (flash-look's pray card).
    if (app.modRuntime) {
      ojson props = ojson::object();
      props["battle"] = app.liteBattleJson();
      ModVNode added = app.modRuntime->renderAdded("TradeCard", props.dump(), "after");
      if (!added.type.empty()) drawModVNode(app, added, 2 * HALF - 14, BY + 367, 80, 24);
    }
  }
}

static void drawHand(App& app, Battle& b, PreviewState& preview) {
  if (app.modRuntime && app.modRuntime->hasWrap("HandView")) {
    ojson props = ojson::object();
    props["battle"] = app.liteBattleJson();
    ModVNode node = app.modRuntime->renderWrap("HandView", props.dump());
    if (!node.type.empty()) {
      auto prevDrawer = app.nativeViewDrawer;
      app.nativeViewDrawer = [&app, &b, &preview](float, float, float) {
        drawHandNative(app, b, preview);
        return 400.0f;
      };
      drawModVNode(app, node, 10, BY + 367, 2 * HALF - 20, 24);
      app.nativeViewDrawer = prevDrawer;
      return;
    }
  }
  drawHandNative(app, b, preview);
}

// ---------------------------------------------------------------- roster

static int cursePlaceOf(const FighterState& f, const std::string& curse, const Rules& rules) {
  std::string disease = f.disease(rules);
  if (curse == disease) return 0;
  static const char* places[] = {"fog", "flash", "dream", "darkcloud"};
  for (int i = 0; i < 4; i++) if (curse == places[i]) return i + 1;
  return -1;
}

// Returns true when a replay roster click rebuilt the battle (hand switch);
// the caller must stop drawing the old battle from that point.
static bool drawRoster(App& app, Battle& b) {
  auto& p = app.p;
  const Rules& rules = app.data.rules();
  int count = (int)b.fighters.size();
  if (count <= 0) return false;
  float unit = std::min(1.0f, 360.0f / (40.0f * count));
  float gap = std::max(0.0f, std::trunc((360.0f - 40.0f * unit * count) / (count + 1)));
  float rosterX = BOARD_W, rosterY = BY;
  bool miraclesTable = b.rosterTable == 1;

  float rowH = 40 * unit;
  for (int i = 0; i < count; i++) {
    FighterState& f = b.fighters[i];
    float rx = rosterX, ry = rosterY + gap + i * (rowH + gap);
    Color ground = theme::teamGround(f.team), line = theme::teamLine(f.team);
    auto drawNativeRow = [&]() {
    if (!miraclesTable) {
      bool hidden = f.fog == "closed";
      if (!hidden) {
        // Name plate (wide: 340u) and stats.
        float nameW = 340 * unit;
        p.rect(rx, ry, nameW, rowH, ground, 20 * unit, 1, line);
        theme::drawTeamIcon(p, app.images, f.team, rx + 7 * unit, ry + 10 * unit, 20 * unit);
        Color nc = nameColor(app.data, f);
        if (f.dead) nc.a = 0.4f;
        p.text(f.shownName(), rx + 30 * unit, ry, 25 * unit, true, nc, rowH, Align::Center, 135 * unit, true);
        auto digits = [](int v) { return std::min(1.0f, 2.3f / std::max(1.0f, (float)std::to_string(v).size())); };
        auto stat = [&](const char* label, int value, float lx, float bx) {
          // Line height spans the full pill height so the text sits centered
          // in it (the name above already uses rowH the same way).
          p.text(label, rx + lx * unit, ry, 14 * unit, false, theme::slate, rowH, Align::Right, 30 * unit);
          Color vc = theme::text; if (f.dead) vc.a = 0.4f;
          p.text(std::to_string(value), rx + bx * unit, ry, 20 * unit * digits(value), true, vc, rowH, Align::Right, 30 * unit);
        };
        stat(app.data.game("hp").c_str(), f.hp, 160, 190);
        stat(app.data.game("mp").c_str(), f.mp, 220, 250);
        stat(app.data.game("cp").c_str(), f.cp, 275, 305);
        // Curses.
        for (auto& c : f.curses) {
          int place = cursePlaceOf(f, c, rules);
          float cx = rx + (194 + 29 * place) * unit;
          Texture ct = app.images.asset("/images/curses/small/" + c + ".webp");
          p.image(ct, cx, ry + 24 * unit, 30 * unit, 16 * unit);
        }
        // Guardian.
        if (f.hasGuardian && !f.guardian.empty()) {
          Texture gt = app.images.asset("/images/guardians/small/" + f.guardian + ".webp");
          p.image(gt, rx + 340 * unit, ry, 50 * unit, 40 * unit);
        }
        if (f.confusion > 0) p.rect(rx, ry, 340 * unit, rowH, Color(0, 0, 0, 0), 20 * unit, 3, theme::orange);
      }
      if (f.fog != "clear") {
        p.rect(rx, ry, 340 * unit, rowH, theme::violet.withAlpha(0.65f), 20 * unit);
      }
      // Aim target overlay in attack phase (live games; in a replay the
      // roster click switches whose hand is shown instead, handled below).
      if (!app.replayActive && b.phase == BattlePhase::Attack && !f.dead && !b.isPlaying()) {
        Rect aim{rx, ry, 340 * unit, rowH};
        drawPressOverlay(app, aim, 20 * unit);
        if (app.clicked(aim)) b.aimAt(f.id);
      }
    } else {
      // Performed miracles table.
      float nameW = 170 * unit;
      p.rect(rx, ry, nameW, rowH, ground, 20 * unit, 1, line);
      theme::drawTeamIcon(p, app.images, f.team, rx + 7 * unit, ry + 10 * unit, 20 * unit);
      Color nc = nameColor(app.data, f);
      p.text(f.shownName(), rx + 30 * unit, ry, 25 * unit, true, nc, rowH, Align::Center, 135 * unit, true);
      // Collect used miracles from the last snapshot (self has real cards; others visible used slots).
      std::vector<int> miracles;
      for (auto& pl : b.lastReceived.players) {
        if (pl.id != f.id) continue;
        for (auto& slot : pl.items) if (slot.used && slot.modelId > 0) miracles.push_back(slot.modelId);
      }
      int m = (int)miracles.size();
      for (int j = 0; j < m; j++) {
        const ItemDef& it = app.data.card(miracles[j]);
        float share = m > 1 ? (float)j / (m - 1) : 0.0f;
        float lx = std::min(j * 40 * unit, std::round((220 * unit - 40 * unit) * share));
        p.image(app.images.asset(app.data.itemImagePath(it)), rx + nameW + lx, ry, 40 * unit, 40 * unit);
      }
    }
    };
    // StatRow wraps/additions (flash-look's row frame, flash-2013's status
    // markers) compose around the native row.
    auto drawStatRow = [&]() {
      ojson props = ojson::object();
      props["battle"] = app.liteBattleJson();
      props["fighter"] = app.liteFighterJson(f);
      if (app.modRuntime && app.modRuntime->hasWrap("StatRow")) {
        ModVNode wrapped = app.modRuntime->renderWrap("StatRow", props.dump());
        if (!wrapped.type.empty()) {
          auto prevDrawer = app.nativeViewDrawer;
          app.nativeViewDrawer = [&drawNativeRow, rowH](float, float, float) {
            drawNativeRow();
            return rowH;
          };
          drawModVNode(app, wrapped, rx, ry, 340 * unit, 25 * unit);
          app.nativeViewDrawer = prevDrawer;
          ModVNode added = app.modRuntime->renderAdded("StatRow", props.dump(), "after");
          if (!added.type.empty()) drawModVNode(app, added, rx, ry + rowH + 2, 340 * unit, 20 * unit);
          return;
        }
      }
      drawNativeRow();
      if (app.modRuntime) {
        ModVNode added = app.modRuntime->renderAdded("StatRow", props.dump(), "after");
        if (!added.type.empty()) drawModVNode(app, added, rx, ry + rowH + 2, 340 * unit, 20 * unit);
      }
    };
    bool drawn = false;
    if (!miraclesTable && app.modRuntime && app.modRuntime->hasWrap("FighterRow")) {
      ojson props = ojson::object();
      props["battle"] = app.liteBattleJson();
      props["fighter"] = app.liteFighterJson(f);
      ModVNode wrapped = app.modRuntime->renderWrap("FighterRow", props.dump());
      if (!wrapped.type.empty()) {
        auto prevDrawer = app.nativeViewDrawer;
        app.nativeViewDrawer = [&drawStatRow, rowH](float, float, float) {
          drawStatRow();
          return rowH;
        };
        drawModVNode(app, wrapped, rx, ry, 340 * unit, 25 * unit);
        app.nativeViewDrawer = prevDrawer;
        drawn = true;
      }
    }
    if (!drawn) drawStatRow();
    // Replay player only: pressing a player on the right switches whose
    // hand is shown (the roster-row equivalent of the hand dropdown).
    if (app.replayActive) {
      Rect rowRect{rx, ry, 340 * unit, rowH};
      drawPressOverlay(app, rowRect, 20 * unit);
      if (app.clicked(rowRect)) {
        app.play("click");
        app.replayViewerId = f.id;
        int pos = app.replayFeedPos - (b.isPlaying() ? 1 : 0);
        app.seekReplay(pos);
        return true; // battle rebuilt; caller stops drawing the old one
      }
    }
  }
  // Miracles button.
  float bx = rosterX + 90, by = rosterY + 360;
  p.rect(bx, by, 250, 40, theme::neutral, 10, 2, theme::slate);
  Texture mi = app.images.svg(icons::MIRACLES_ICON, 120, 120);
  p.icon(mi, bx + 10, by + 5, 30, 30, theme::slate);
  p.text(app.data.game("usedMiracles"), bx + 50, by, 30, false, theme::slate, 40, Align::Left, 190, true);
  drawPressOverlay(app, Rect{bx, by, 250, 40}, 10);
  if (app.clicked(Rect{bx, by, 250, 40})) {
    app.play("click");
    b.rosterTable = b.rosterTable == 1 ? 0 : 1;
  }
  return false;
}

// ---------------------------------------------------------------- overlay commands

static void drawCommandUi(App& app, Battle& b) {
  auto& p = app.p;
  const double t = (double)app.frameNow;
  bool choosing = b.phase == BattlePhase::Attack || b.phase == BattlePhase::Defense;
  int attackSide = b.board.attackSide, other = 1 - attackSide;

  // The big invisible command button over the half of the board where the player's cards are.
  int commandSide = b.phase == BattlePhase::Defense ? other : attackSide;
  if (choosing && b.phase != BattlePhase::Purchase) {
    Rect cmdRect{15.0f + commandSide * HALF, BY + 55, 310, 300};
    // Hover shows the light pressable tint only on touch in the original; on desktop the button has no ::before style
    // because .command-button is not .pressable (it is a Button, which adds .pressable!). So hover gives a faint tint.
    if (!b.isPlaying()) {
      drawPressOverlay(app, cmdRect, 10);
      if (app.clicked(cmdRect)) b.submit();
    }
  }
  if (b.hasExchange) {
    float x = HALF - 140, y = BY;
    // Streamed mods' additions before the exchange controls (flash-look's
    // exchange stat bar).
    if (app.modRuntime) {
      ojson props = ojson::object();
      props["battle"] = app.liteBattleJson();
      ModVNode added = app.modRuntime->renderAdded("ExchangeControls", props.dump(), "before");
      if (!added.type.empty()) drawModVNode(app, added, x, y, 440, 24);
    }
    drawStatBar(app, b.self() ? b.self()->team : 0, b.exchangeHp, b.exchangeMp, b.exchangeCp, x, y + 180, 440, 50);
    const Rules& r = app.data.rules();
    struct Step { int amount; float top; };
    const Step steps[] = {{10, 60}, {1, 120}, {-1, 240}, {-10, 300}};
    auto stepButton = [&](const char* statName, int maxTarget, int target, float bx, float top, int amount) {
      Rect br{bx, y + top, 120, 50};
      bool enabled = isStatTransferEnabled(b.exchangeHp, target, amount, r.maxHp, maxTarget);
      p.rect(br.x, br.y, br.w, br.h, theme::oliveBright, 10, 2, theme::amberPale);
      std::string txt = amount > 0 ? "+" + std::to_string(amount) : std::to_string(amount);
      p.text(txt, br.x, br.y, 35, true, theme::amberPale, 50, Align::Center, 120, true);
      if (!enabled) {
        p.rect(br.x, br.y, br.w, br.h, Color(0, 0, 0, 0.5f), 10);
      } else {
        drawPressOverlay(app, br, 10);
        if (app.clicked(br)) b.changeExchange(statName, amount);
      }
    };
    for (auto& st : steps) {
      stepButton("mp", r.maxMp, b.exchangeMp, x + 180, st.top, st.amount);
      stepButton("cp", r.maxCp, b.exchangeCp, x + 320, st.top, st.amount);
    }
  }
  if (b.phase == BattlePhase::Purchase) {
    float x = 20 + attackSide * HALF, y = BY + 60;
    Rect buy{x, y + 0, 300, 90}, nope{x, y + 200, 300, 90};
    p.rect(buy.x, buy.y, buy.w, buy.h, theme::rose, 20, 2, theme::cream);
    p.text(app.data.game("doBuy"), buy.x + 15, buy.y, 50, true, theme::cream, 90, Align::Center, 270, true);
    p.rect(nope.x, nope.y, nope.w, nope.h, theme::rose, 20, 2, theme::cream);
    p.text(app.data.game("doNotBuy"), nope.x + 15, nope.y, 50, true, theme::cream, 90, Align::Center, 270, true);
    drawPressOverlay(app, buy, 20);
    drawPressOverlay(app, nope, 20);
    if (app.clicked(buy) && !b.isPlaying()) b.answerOffer(true);
    else if (app.clicked(nope) && !b.isPlaying()) b.answerOffer(false);
  }
  // Alert.
  if (!b.currentAttackAlert().empty() && app.nowMs < b.alertUntil()) {
    float x = 15, y = BY + 180, w = 2 * HALF - 30;
    bool dark = b.doomLimit >= 0 && b.doomCount >= b.doomLimit && b.fogState != "on";
    p.rect(x, y, w, 50, dark ? theme::ink : theme::red, 10);
    p.text(b.currentAttackAlert(), x + 10, y, 30, true, dark ? theme::neutral : theme::roseWhisper, 50, Align::Center, w - 20, true);
  }
  // Result action.
  if (b.isOver) {
    auto drawNativeResult = [&]() {
      if (b.modeIndex == 2) return;
      Rect rr{HALF - 240, BY + 340, 480, 90};
      // main-action style
      p.rect(rr.x, rr.y, rr.w, rr.h, theme::creamYellow, 20, 4, theme::tan);
      p.text(app.data.game("resetGame"), rr.x + 6, rr.y, 60, true, theme::text, 90, Align::Center, rr.w - 12, true);
      drawPressOverlay(app, rr, 20);
      if (app.clicked(rr)) app.resetGame();
    };
    bool handled = false;
    if (app.modRuntime) {
      // Streamed mods wrap/extend the result actions (tournament's
      // ready/rematch buttons, replays' save actions); the native
      // Finish Battle button draws as Original inside the placeholder.
      // Wrap and after additions compose, like the web registry: the
      // wrapped component first, then the additions below it.
      ojson props = ojson::object();
      props["battle"] = app.liteBattleJson();
      props["room"] = app.liteRoomJson();
      ModVNode node;
      if (app.modRuntime->hasWrap("ResultAction")) node = app.modRuntime->renderWrap("ResultAction", props.dump());
      ModVNode added = app.modRuntime->renderAdded("ResultAction", props.dump());
      float resultY = BY + 340;
      if (!node.type.empty()) {
        auto prevDrawer = app.nativeViewDrawer;
        app.nativeViewDrawer = [&drawNativeResult](float, float, float) {
          drawNativeResult();
          return 90.0f;
        };
        float h = drawModVNode(app, node, HALF - 240, resultY, 480, 24);
        app.nativeViewDrawer = prevDrawer;
        if (!added.type.empty()) drawModVNode(app, added, HALF - 240, resultY + h + 8, 480, 24);
        handled = true;
      } else if (!added.type.empty()) {
        drawNativeResult();
        drawModVNode(app, added, HALF - 240, resultY + 98, 480, 24);
        handled = true;
      }
    }
    if (!handled) {
      drawNativeResult();
      // Replay/Export pair spanning the big button's width directly below it.
      // When a mod handled the result actions above, its own Replay/Export
      // buttons already own this area, so the native pair stays out of the way.
      if (!app.replayActive && app.replaySnaps.size() > 1) {
        float pairY = BY + 438, pairH = 54, gap = 8;
        float pairW = (480.0f - gap) * 0.5f;
        Rect watch{static_cast<float>(HALF) - 240, pairY, pairW, pairH};
        Rect exp{watch.x + pairW + gap, pairY, pairW, pairH};
        p.rect(watch.x, watch.y, watch.w, watch.h, theme::brandBlue, 12);
        p.text(app.data.nativeText("replays.watchAgain"), watch.x, watch.y, 26, true, theme::mint, watch.h, Align::Center, watch.w, true);
        drawPressOverlay(app, watch, 12);
        if (app.clicked(watch)) {
          app.play("click");
          app.playSavedReplay();
        }
        p.rect(exp.x, exp.y, exp.w, exp.h, theme::leaf, 12);
        p.text(app.data.nativeText("replays.export"), exp.x, exp.y, 26, true, theme::mint, exp.h, Align::Center, exp.w, true);
        drawPressOverlay(app, exp, 12);
        if (app.clicked(exp)) {
          app.play("click");
          app.exportReplayToFile();
        }
      }
    }
  }
  // Streamed mods' view additions after the command view (e.g. storm's
  // Call button, which checks the mode and attack phase itself).
  if (app.modRuntime) {
    ojson battle = ojson::object();
    ojson command = ojson::object();
    ojson phase = ojson::object();
    phase["value"] = b.phase == BattlePhase::Attack    ? "attack"
                     : b.phase == BattlePhase::Defense ? "defense"
                     : b.phase == BattlePhase::Purchase
                         ? "purchase"
                         : "";
    command["phase"] = phase;
    battle["command"] = command;
    ojson props = ojson::object();
    props["battle"] = battle;
    ModVNode added = app.modRuntime->renderAdded("CommandView", props.dump());
    if (!added.type.empty()) drawModVNode(app, added, HALF - 110, BY + 408, 220, 24);
  }
  (void)t;
}

// ---------------------------------------------------------------- main draw

static void drawBattleScreenNative(App& app) {
  auto& p = app.p;
  if (!app.battle) {
    drawBackdropImage(app, "/images/screens/room.webp");
    return;
  }
  Battle& b = *app.battle;
  drawBackdropImage(app, "/images/screens/room.webp");
  if (b.darknessOn) {
    Texture t = app.images.asset("/images/screens/tiebreak.webp");
    // cover-fit
    float w = (float)app.vk.textureWidth(t), h = (float)app.vk.textureHeight(t);
    if (w > 0 && h > 0) {
      float s = std::max(1080.0f / w, 660.0f / h);
      if (b.fogState == "on") {
        // still draw darkness below fog
      }
      p.image(t, (1080 - w * s) * 0.5f, BY + (660 - h * s) * 0.5f, w * s, h * s);
    }
  }
  if (b.fogOn) {
    Texture t = app.images.asset("/images/screens/fog.webp");
    float w = (float)app.vk.textureWidth(t), h = (float)app.vk.textureHeight(t);
    if (w > 0 && h > 0) {
      float s = std::max(1080.0f / w, 660.0f / h);
      p.image(t, (1080 - w * s) * 0.5f, BY + (660 - h * s) * 0.5f, w * s, h * s);
    }
  }
  // Clip battle content to the stage body.
  PreviewState preview;
  {
    // BoardView before/wrap/after additions (flash-look's thinking and
    // game-over overlays, dungeon's defeat board).
    ojson boardProps = ojson::object();
    boardProps["battle"] = app.liteBattleJson();
    bool boardHandled = false;
    if (app.modRuntime) {
      ModVNode before = app.modRuntime->renderAdded("BoardView", boardProps.dump(), "before");
      if (!before.type.empty()) drawModVNode(app, before, 20, BY + 50, 2 * HALF - 40, 24);
      if (app.modRuntime->hasWrap("BoardView")) {
        ModVNode node = app.modRuntime->renderWrap("BoardView", boardProps.dump());
        if (!node.type.empty()) {
          auto prevDrawer = app.nativeViewDrawer;
          app.nativeViewDrawer = [&app, &b, &preview](float, float, float) {
            drawBoard(app, b, preview);
            return 430.0f;
          };
          drawModVNode(app, node, 20, BY + 55, 2 * HALF - 40, 24);
          app.nativeViewDrawer = prevDrawer;
          boardHandled = true;
        }
      }
      ModVNode after = app.modRuntime->renderAdded("BoardView", boardProps.dump(), "after");
      if (!after.type.empty()) drawModVNode(app, after, 20, BY + 55, 2 * HALF - 40, 24);
      if (boardHandled) {
        // Board already drawn as Original (or replaced by the wrap).
      } else {
        drawBoard(app, b, preview);
        boardHandled = true;
      }
    }
    if (!boardHandled) drawBoard(app, b, preview);
  }
  drawEffects(app, b);
  // The hand leaves with the battle: result actions (Finish Battle,
  // replay save/watch buttons) own the bottom area once it is over.
  if (b.hasStarted && !b.isOver) drawHand(app, b, preview);
  if (drawRoster(app, b)) return; // replay hand switch rebuilt the battle
  if (b.hasStarted) drawCommandUi(app, b);
  if (preview.modelId > 0) {
    drawItemBubble(app, app.data.card(preview.modelId), 770, BY + 420, &preview.opts);
  }
  // The Replay/Export pair below the big result button lives in
  // drawCommandUi, next to the result actions it follows.
}

void drawBattleScreen(App& app) {
  // Streamed mods may wrap the battle page (tournament registers a
  // back-button handler there); the native page draws as Original.
  if (app.battle && app.modRuntime && app.modRuntime->hasWrap("BattlePage")) {
    ojson props = ojson::object();
    props["battle"] = app.liteBattleJson();
    ModVNode node = app.modRuntime->renderWrap("BattlePage", props.dump());
    if (!node.type.empty()) {
      auto prev = app.nativeViewDrawer;
      app.nativeViewDrawer = [&app](float, float, float) {
        drawBattleScreenNative(app);
        return 660.0f;
      };
      drawModVNode(app, node, 0, 30, 1080, 24);
      app.nativeViewDrawer = prev;
      return;
    }
  }
  drawBattleScreenNative(app);
}

} // namespace gf
