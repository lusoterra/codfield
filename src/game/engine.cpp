#include "game/engine.h"

#include <algorithm>

namespace gf {

int clampStat(int value, int maximum) {
  if (value < 0) return 0;
  if (value > maximum) return maximum;
  return value;
}

void changeHp(int& hp, int amount, const Rules& rules) { hp = clampStat(hp + amount, rules.maxHp); }

void changeMp(int& hp, int& mp, int amount, const Rules& rules) {
  int next = mp + amount;
  if (next < 0) {
    hp = clampStat(hp + next, rules.maxHp);
    mp = 0;
  } else {
    mp = clampStat(next, rules.maxMp);
  }
}

void changeCp(int& hp, int& mp, int& cp, int amount, const Rules& rules) {
  int next = cp + amount;
  if (next < 0) {
    changeMp(hp, mp, next, rules);
    cp = 0;
  } else {
    cp = clampStat(next, rules.maxCp);
  }
}

std::pair<int, int> transferStat(int hp, int target, int amount, int maxHp, int maxTarget) {
  int moved;
  if (amount > 0) moved = std::max(0, std::min({amount, hp, maxTarget - target}));
  else moved = -std::max(0, std::min({-amount, target, maxHp - hp}));
  return {hp - moved, target + moved};
}

bool isStatTransferEnabled(int hp, int target, int amount, int maxHp, int maxTarget) {
  return !((amount > 0 && (hp <= 0 || target >= maxTarget)) || (amount < 0 && (target <= 0 || hp >= maxHp)));
}

std::string combineElements(const std::string& left, const std::string& right) {
  if (left == right) return left;
  if (left.empty() || right.empty() || left == "darkness" || right == "darkness") return "";
  if (left == "light") return right;
  if (right == "light") return left;
  return "";
}

std::string getSharedElement(const std::vector<const ItemDef*>& items) {
  if (items.empty()) return "";
  std::string element = items[0]->element;
  for (size_t i = 1; i < items.size(); i++) element = combineElements(element, items[i]->element);
  return element;
}

std::string getAttackElement(const std::vector<const ItemDef*>& items) {
  if (items.empty()) return "";
  std::string element = items[0]->element;
  for (size_t i = 1; i < items.size(); i++) {
    const ItemDef& item = *items[i];
    if (item.ability == "filterAtkElement") element.clear();
    else if (item.ability == "setElement") element = item.element;
    else if (item.ability == "cutCost") {}
    else element = combineElements(element, item.element);
  }
  return element;
}

int calculateMpCost(const std::vector<const ItemDef*>& items) {
  if (items.empty()) return 0;
  const std::string& first = items[0]->ability;
  if (first == "discard" || first == "sacrifice" || first == "sell" || first == "addItem") return 0;
  int cost = 0;
  for (size_t i = 0; i < items.size(); i++) {
    const ItemDef& item = *items[i];
    bool nextIsCut = i + 1 < items.size() && items[i + 1]->ability == "cutCost";
    if (item.isMiracle() && !nextIsCut) cost += item.cost;
  }
  return cost;
}

int calculateAttackDamage(const std::vector<const ItemDef*>& items, int overrideAttack) {
  if (items.empty()) return overrideAttack > 0 ? overrideAttack : 0;
  int attack = overrideAttack > 0 ? overrideAttack : items[0]->atk;
  for (size_t i = 1; i < items.size(); i++) {
    const ItemDef& item = *items[i];
    if (item.ability == "doubleAtk") attack *= 2;
    else if (item.ability != "cutCost") attack += item.atk;
  }
  return attack;
}

bool hasAttackValue(const std::vector<const ItemDef*>& items, int attackOverride) {
  if (items.empty()) return false;
  const ItemDef& first = *items[0];
  return attackOverride > 0 || first.atk > 0 || first.isWeapon();
}

static bool isAttackCard(const ItemDef& c) { return c.atk > 0 || c.isWeapon(); }

bool isItemTargetingCommand(const ItemDef& item) {
  if (item.isTrade() || item.isWeapon()) return true;
  if (item.isSundry()) {
    if (item.isPlusAtk) return false;
    static const char* nonTargeting[] = {"cutCost", "revive", "attractDanger"};
    for (auto* a : nonTargeting) if (item.ability == a) return false;
    return !item.passive;
  }
  if (item.isMiracle()) {
    if (item.isPlusAtk && item.atk == 0) return false;
    static const char* responses[] = {"bounceWeapon", "reflectWeapon", "blockWeapon", "reflectAnything", "bounceMiracle", "reflectMiracle", "blockMiracle"};
    for (auto* a : responses) if (item.ability == a) return false;
    return !item.passive;
  }
  return false;
}

bool isDirectTargetCommand(const ItemDef& item, bool guardian) {
  if (item.hitRate > 0) return false;
  if (item.atk > 0 || (!guardian && item.isWeapon())) return true;
  if (item.targeted) return true;
  static const char* direct[] = {"sell", "buy", "boostCPToEnemy", "takeCP", "addCurse", "removeItems", "removeUsedMiracles"};
  for (auto* a : direct) if (item.ability == a) return true;
  return false;
}

static int categoryIndexOf(const std::string& key) {
  if (key == "trade") return 0;
  if (key == "weapons") return 1;
  if (key == "armor") return 2;
  if (key == "sundries") return 3;
  if (key == "miracles") return 4;
  if (key == "devils") return 5;
  if (key == "guardians") return 6;
  if (key == "phenomena") return 7;
  return 0;
}

std::string weaponResponseAction(const ItemDef& item, int attackCategoryIndex, const std::string& element) {
  if (item.ability == "reflectAnything") return "reflect";
  if (attackCategoryIndex == 1 && element.empty()) {
    if (item.ability == "bounceWeapon") return "bounce";
    if (item.ability == "reflectWeapon") return "reflect";
    if (item.ability == "blockWeapon") return "block";
    return "";
  }
  if (attackCategoryIndex == 4) {
    if (item.ability == "bounceMiracle") return "bounce";
    if (item.ability == "reflectMiracle") return "reflect";
    if (item.ability == "blockMiracle") return "block";
  }
  return "";
}

bool matchesCommandElement(const ItemDef& item, const std::string& attackElement) {
  return matchesCommandElement(item, attackElement, nullptr, nullptr);
}

bool matchesCommandElement(const ItemDef& item, const std::string& attackElement,
                           const ElementDef* candidateElement, const ElementDef* attackElementDef) {
  const std::string& commandElement = item.element;
  // Mod element relations take precedence over the base element wheel, exactly
  // as in dogfield models.ts matchesCommandElement.
  if (!attackElement.empty() && candidateElement) {
    for (auto& d : candidateElement->defends) if (d == attackElement) return true;
  }
  if (attackElementDef && attackElementDef->hasDefendedBy) {
    if (commandElement.empty()) return false;
    for (auto& d : attackElementDef->defendedBy) if (d == commandElement) return true;
    return false;
  }
  if (attackElement.empty()) return true;
  if (attackElement == "light") return false;
  if (attackElement == "fire") return commandElement == "water" || commandElement == "light";
  if (attackElement == "water") return commandElement == "fire" || commandElement == "light";
  if (attackElement == "wood") return commandElement == "stone" || commandElement == "light";
  if (attackElement == "stone") return commandElement == "wood" || commandElement == "light";
  return true;
}

bool matchesCard(const std::string& pattern, const ItemDef& card) {
  if (pattern == "*") return true;
  if (pattern == card.key) return true;
  if (pattern == card.category + "/*") return true;
  if (pattern == card.shownCategory() + "/*") return true;
  size_t slash = card.key.find('/');
  if (slash != std::string::npos && pattern == card.key.substr(0, slash) + "/*") return true;
  return false;
}

// Reference semantics (dogfield listsCard): no matching pattern -> nullopt;
// any matching negated pattern -> false; otherwise true. A negated match
// always wins over a positive one.
static std::optional<bool> listsCardOpt(const std::vector<std::string>& patterns, const ItemDef& card) {
  bool any = false;
  bool negated = false;
  for (auto& raw : patterns) {
    std::string p = raw;
    bool neg = !p.empty() && p[0] == '!';
    if (neg) p.erase(p.begin());
    if (!matchesCard(p, card)) continue;
    any = true;
    if (neg) negated = true;
  }
  if (!any) return std::nullopt;
  return !negated;
}

bool listsCard(const std::vector<std::string>& patterns, const ItemDef& card) {
  auto r = listsCardOpt(patterns, card);
  return r.has_value() && *r;
}

bool isRemovalAction(const std::string& ability) {
  return ability == "discard" || ability == "sacrifice" || ability == "sell";
}

static bool goesAlong(const ItemDef& first, const ItemDef& added) {
  auto isAlone = [](const ItemDef& c) { return c.isTrade() || c.ability == "callPhenomenon" || c.ability == "addItem"; };
  if (isAlone(first) || isAlone(added)) return false;
  if (isAttackCard(first)) return isAttackCard(added) || added.isPlusAtk;
  auto aimOf = [](const ItemDef& c) {
    if (c.hitRate > 0) return 0; // enemies
    if (isDirectTargetCommand(c)) return 1; // target
    return 2; // self
  };
  return !isAttackCard(added) && isItemTargetingCommand(added) && aimOf(first) == aimOf(added);
}

bool canApplyCommand(const std::vector<const ItemDef*>& selected, const ItemDef& candidate, const CommandContext& ctx) {
  if (ctx.defense) {
    if (ctx.hasFlashCurse && !selected.empty()) return false;
    if (!selected.empty() && selected.back()->isMiracle() && candidate.ability == "cutCost") return true;
    if (ctx.incomingItems.empty()) {
      // No attack: only defensive cards are meaningless.
      return false;
    }
    const ItemDef& firstAttack = *ctx.incomingItems[0];
    if (!candidate.defendsAgainst.empty() && !listsCard(candidate.defendsAgainst, firstAttack)) return false;
    int category = firstAttack.ability == "categoryWeapons" ? 1 : categoryIndexOf(firstAttack.category);
    std::string element;
    bool filtered = !selected.empty() && selected[0]->ability == "filterAtkElement";
    if (!filtered) element = getAttackElement(ctx.incomingItems);
    std::string candidateResponse = weaponResponseAction(candidate, category, element);
    if (!candidateResponse.empty()) {
      return selected.empty() || selected.back()->ability == "filterAtkElement";
    }
    for (auto* item : selected) {
      if (!weaponResponseAction(*item, category, element).empty()) return false;
    }
    if (!candidate.defendsAgainst.empty()) return true;
    if (!ctx.incomingHasAttackValue || !(candidate.def > 0 || candidate.isArmor())) return false;
    if (candidate.ability == "filterAtkElement") {
      return selected.empty() || selected.back()->ability == "filterAtkElement";
    }
    return matchesCommandElement(candidate, element, ctx.candidateElementDef, ctx.attackElementDef);
  }

  if (selected.empty()) return isItemTargetingCommand(candidate);
  const ItemDef& initial = *selected[0];
  auto nonTarget = [](const std::string& ability) { return ability == "revive" || ability == "attractDanger"; };
  if (initial.ability == "discard" || initial.ability == "sacrifice") {
    // "*" patterns are about cards played together.
    std::vector<std::string> filtered;
    for (auto& p : candidate.combinesWith) if (p != "*" && p != "!*") filtered.push_back(p);
    auto listed = listsCardOpt(filtered, initial);
    if (listed.has_value()) return *listed;
    return !candidate.isWeapon() && !nonTarget(candidate.ability);
  }
  if (initial.ability == "sell") {
    return selected.size() == 1 && !ctx.candidateHasSelectionOverlay && candidate.ability != "discard" && candidate.ability != "sacrifice";
  }
  // Partners: if the candidate says it combines with a selected card, follow
  // that. A negated listing for any selected card vetoes the combination.
  bool partnerPositive = false;
  for (auto* card : selected) {
    auto listed = listsCardOpt(candidate.combinesWith, *card);
    if (listed.has_value() && !*listed) return false;
    if (listed.has_value() && *listed) partnerPositive = true;
  }
  if (partnerPositive && goesAlong(initial, candidate)) return true;
  if (selected.back()->isMiracle() && candidate.ability == "cutCost") return true;
  return candidate.isPlusAtk && initial.isWeapon() && initial.hitRate == 0;
}

bool isDiscardOrSaleCommand(const std::vector<const ItemDef*>& selected, const ItemDef& candidate, const CommandContext& ctx) {
  std::vector<const ItemDef*> trial = selected;
  while (!canApplyCommand(trial, candidate, ctx)) {
    if (trial.empty()) return false;
    if (trial.size() == 1 && isRemovalAction(trial[0]->ability)) return false;
    trial.pop_back();
  }
  return true;
}

bool getCommandDiscardMode(bool hasActionControl, const std::vector<const ItemDef*>& selected) {
  if (!hasActionControl || selected.empty()) return false;
  if (isRemovalAction(selected[0]->ability)) return false;
  for (auto* item : selected) if (item->isMiracle()) return true;
  return false;
}

std::string validateItemAction(const std::vector<const ItemDef*>& models, int availableMp, bool defense, bool hasSpecialItemCommand) {
  if (availableMp < calculateMpCost(models)) return "miracles";
  if (!defense) {
    if (models.empty()) {
      if (hasSpecialItemCommand) return "pray";
    } else {
      const std::string& action = models[0]->ability;
      if ((action == "discard" || action == "sacrifice") && models.size() < 2) return action;
      if (action == "sell" && models.size() != 2) return "sell";
    }
  }
  return "";
}

} // namespace gf
