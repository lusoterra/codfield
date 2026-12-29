#pragma once
#include <string>
#include <utility>
#include <vector>

#include "game/model.h"

namespace gf {

int clampStat(int value, int maximum);
void changeHp(int& hp, int amount, const Rules& rules);
void changeMp(int& hp, int& mp, int amount, const Rules& rules);
void changeCp(int& hp, int& mp, int& cp, int amount, const Rules& rules);
std::pair<int, int> transferStat(int hp, int target, int amount, int maxHp, int maxTarget);
bool isStatTransferEnabled(int hp, int target, int amount, int maxHp, int maxTarget);

std::string combineElements(const std::string& left, const std::string& right);
std::string getSharedElement(const std::vector<const ItemDef*>& items);
std::string getAttackElement(const std::vector<const ItemDef*>& items);
int calculateMpCost(const std::vector<const ItemDef*>& items);
int calculateAttackDamage(const std::vector<const ItemDef*>& items, int overrideAttack);
bool hasAttackValue(const std::vector<const ItemDef*>& items, int attackOverride = 0);

bool isItemTargetingCommand(const ItemDef& item);
bool isDirectTargetCommand(const ItemDef& item, bool guardian = false);
std::string weaponResponseAction(const ItemDef& item, int attackCategoryIndex, const std::string& element);
bool matchesCommandElement(const ItemDef& item, const std::string& attackElement);
bool matchesCommandElement(const ItemDef& item, const std::string& attackElement,
                           const ElementDef* candidateElement, const ElementDef* attackElementDef);
bool listsCard(const std::vector<std::string>& patterns, const ItemDef& card);
bool matchesCard(const std::string& pattern, const ItemDef& card);
bool isRemovalAction(const std::string& ability);

struct CommandContext {
  bool defense = false;
  bool hasFlashCurse = false;
  std::vector<const ItemDef*> incomingItems;
  bool incomingHasAttackValue = false;
  bool candidateHasSelectionOverlay = false;
  // Element definitions (from mod content) for element-defense checks.
  const ElementDef* attackElementDef = nullptr;
  const ElementDef* candidateElementDef = nullptr;
};

bool canApplyCommand(const std::vector<const ItemDef*>& selected, const ItemDef& candidate, const CommandContext& ctx);
bool isDiscardOrSaleCommand(const std::vector<const ItemDef*>& selected, const ItemDef& candidate, const CommandContext& ctx);
bool getCommandDiscardMode(bool hasActionControl, const std::vector<const ItemDef*>& selected);
std::string validateItemAction(const std::vector<const ItemDef*>& models, int availableMp, bool defense, bool hasSpecialItemCommand);

} // namespace gf
