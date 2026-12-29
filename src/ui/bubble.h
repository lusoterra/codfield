#pragma once
#include <string>

#include "game/catalog.h"
#include "gfx/painter.h"

namespace gf {

class App;

struct BubbleOpts {
  bool disguised = false;
  int showDamage = -1;
  bool showAttackDamage = false;
  int hitRateOverride = -1;
  int mpBoost = 0;
  int cpTaken = 0;
  std::string counterCurse;
};

// Draws a 300x90 item card bubble (art, name, ability summary, price/cost badge).
void drawItemBubble(App& app, const ItemDef& item, float bx, float by, const BubbleOpts* o = nullptr, float alpha = 1.0f);

} // namespace gf
