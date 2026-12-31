#include "app/battle.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <numeric>

#include "app/app.h"
#include "game/engine.h"
#include "ui/theme.h"

namespace gf {

Task Task::promise_type::get_return_object() {
  return Task{std::coroutine_handle<promise_type>::from_promise(*this)};
}
void Task::promise_type::unhandled_exception() { std::terminate(); }

bool WaitAwaiter::await_ready() const { return ms <= 0 || battle->closed_ || battle->paced(ms) <= 0; }
void WaitAwaiter::await_suspend(std::coroutine_handle<> h) {
  battle->scheduleWait(battle->paced(ms), h);
}

// ---------------------------------------------------------------- FighterState

bool FighterState::hasCurse(const std::string& c) const {
  for (auto& x : curses) if (x == c) return true;
  return false;
}

std::string FighterState::disease(const Rules& rules) const {
  for (auto& c : curses) {
    for (auto& d : rules.diseases) if (d.id == c) return c;
  }
  return "";
}

void FighterState::addCurse(const std::string& c, const Rules& rules) {
  bool isDisease = false;
  for (auto& d : rules.diseases) if (d.id == c) { isDisease = true; break; }
  if (isDisease) {
    std::string old = disease(rules);
    if (!old.empty()) curses.erase(std::remove(curses.begin(), curses.end(), old), curses.end());
  }
  if (!hasCurse(c)) curses.push_back(c);
}

void FighterState::removeCurse(const std::string& c) {
  curses.erase(std::remove(curses.begin(), curses.end(), c), curses.end());
}

// ---------------------------------------------------------------- small helpers

double Battle::now() const { return (double)app.frameNow; }

int Battle::paced(int ms) const {
  const Rules& r = app.data.rules();
  // animationPercent comes from server rules; multiply in double and clamp
  // so a huge value cannot overflow int or stall playback unboundedly.
  double v = (double)ms * (double)r.animationPercent / 100.0 / app.replaySpeedFactor();
  if (!std::isfinite(v) || v < 0) return 0;
  return (int)std::min(60000.0, (double)std::lround(v));
}

void Battle::playSfx(const std::string& name) { app.playModSound(name); }

const ItemDef& Battle::model(int id) const { return app.data.card(id); }

const ItemDef& Battle::slotModel(const ItemSlot& slot) const {
  return model(slot.fakeModelId ? slot.fakeModelId : slot.modelId);
}

FighterState* Battle::fighter(int id) {
  for (auto& f : fighters) if (f.id == id) return &f;
  return nullptr;
}
const FighterState* Battle::fighterById(int id) const {
  for (auto& f : fighters) if (f.id == id) return &f;
  return nullptr;
}
FighterState* Battle::self() {
  for (auto& f : fighters) if (f.isSelf) return &f;
  return nullptr;
}
const FighterState* Battle::self() const {
  for (auto& f : fighters) if (f.isSelf) return &f;
  return nullptr;
}
FighterState* Battle::fighterForEvent(const BattleEvent& ev) {
  if (ev.playerId != 0) {
    if (auto* f = fighter(ev.playerId)) return f;
  }
  return affectedFighter();
}

FighterState* Battle::affectedFighter() {
  int side = board.affectedSide();
  int id = board.badgeFighter[side];
  if (id < 0) {
    // Fall back to the attacking prophet when no badge is on the board.
    id = board.badgeFighter[board.attackSide];
  }
  return id >= 0 ? fighter(id) : nullptr;
}

FighterState* Battle::attackerFighter() {
  int id = board.badgeFighter[board.attackSide];
  return id >= 0 ? fighter(id) : nullptr;
}

int Battle::sideOf(const FighterState* f) const {
  if (!f) return -1;
  for (int s = 0; s < 2; s++) if (board.badgeFighter[s] == f->id) return s;
  return -1;
}

std::vector<FighterState*> Battle::alive() {
  std::vector<FighterState*> out;
  for (auto& f : fighters) if (!f.dead) out.push_back(&f);
  return out;
}

std::vector<FighterState*> Battle::enemiesOf(FighterState& f) {
  std::vector<FighterState*> out;
  for (auto& o : fighters) if (!o.dead && o.isEnemyOf(f)) out.push_back(&o);
  return out;
}

std::vector<FighterState*> Battle::winners() {
  auto a = alive();
  if (a.empty()) return {};
  FighterState* s = a[0];
  if (s->team == 0) return {s};
  std::vector<FighterState*> out;
  for (auto& f : fighters) if (f.team == s->team) out.push_back(&f);
  return out;
}

bool Battle::canAbandon() const {
  const FighterState* sf = self();
  return sf && !isOver && !sf->dead;
}

HandCardState* Battle::findCardByKey(int key) {
  if (hasTrade && tradeCard.key == key) return &tradeCard;
  for (auto& c : hand) if (c.key == key) return &c;
  return nullptr;
}
const HandCardState* Battle::findCardByKey(int key) const {
  if (hasTrade && tradeCard.key == key) return &tradeCard;
  for (auto& c : hand) if (c.key == key) return &c;
  return nullptr;
}
const ItemDef* Battle::shownModel(const HandCardState& card) const {
  if (!card.modelId) return nullptr;
  if (card.fakeModelId) return app.data.cardOrNull(card.fakeModelId);
  return app.data.cardOrNull(card.modelId);
}

// ---------------------------------------------------------------- board helpers

void Battle::setBadge(int side, int fighterId, bool covered) {
  board.badgeFighter[side] = fighterId;
  board.badgeCover[side] = covered ? 1 : 0;
  board.badgeCoverSince[side] = now();
}

void Battle::addBoardCard(int side, const BoardCardState& cardIn) {
  BoardCardState c = cardIn;
  c.key = ++cardKeySeq;
  c.addedAt = now();
  board.cards[side].push_back(c);
}

void Battle::clearSide(int side) {
  board.cards[side].clear();
  board.panels[side].visible = false;
}

void Battle::clearBoard() {
  board.banner.clear();
  board.targetSide = -1;
  board.hasGuardian = false;
  board.guardian.clear();
  board.flashSide = -1;
  board.badgeFighter[0] = board.badgeFighter[1] = -1;
  board.badgeCover[0] = board.badgeCover[1] = 0;
  board.cards[0].clear();
  board.cards[1].clear();
  board.panels[0] = PanelState{};
  board.panels[1] = PanelState{};
  board.reversed = false;
  board.attackSide = 0;
  board.pendingTarget = -1;
}

BoardCardState Battle::makeFace(const ItemSlot& slot, const std::string& kind) {
  BoardCardState c;
  const ItemDef& shown = slotModel(slot);
  c.modelId = shown.id;
  c.hasFace = true;
  c.disguised = slotIsDream(slot);
  return c;
}

BoardCardState Battle::makeModelFace(int modelId, const std::string& kind) {
  BoardCardState c;
  c.modelId = modelId;
  c.hasFace = true;
  return c;
}

EffectState* Battle::effectByKey(int key) {
  for (auto& e : effects) if (e.key == key) return &e;
  return nullptr;
}
std::vector<EffectState>::iterator Battle::findEffect(int key) {
  return std::find_if(effects.begin(), effects.end(), [key](const EffectState& e) { return e.key == key; });
}
void Battle::removeEffect(int key) {
  auto it = findEffect(key);
  if (it != effects.end()) effects.erase(it);
}
void Battle::addEffect(EffectState e, int duration) {
  e.key = effectKeySeq++;
  e.start = now();
  e.duration = std::max(1.0, (double)paced(duration));
  e.updatedAt = e.start;
  effects.push_back(std::move(e));
}

// ---------------------------------------------------------------- hand helpers

void Battle::addHandEmpty() {
  HandCardState c;
  c.key = ++cardKeySeq;
  c.modelId = 0;
  c.id = 0;
  c.cover = true;
  c.coverSince = now();
  c.place = (int)hand.size();
  c.enteredAt = now();
  hand.push_back(c);
}

void Battle::pushHandCard(const ItemSlot& slot) {
  HandCardState c;
  c.key = ++cardKeySeq;
  c.id = slot.id;
  c.modelId = slot.modelId > 0 ? slot.modelId : 0;
  c.fakeModelId = slot.fakeModelId;
  c.used = slot.used;
  c.place = (int)hand.size();
  c.enteredAt = now();
  hand.push_back(c);
}

void Battle::arrangeHand(bool keepOrder, bool animate) {
  int n = (int)hand.size();
  std::vector<int> order(n);
  std::iota(order.begin(), order.end(), 0);
  auto rank = [&](int i) -> long long {
    const HandCardState& c = hand[i];
    if (!c.modelId) return 100000 + i;
    int shownId = c.fakeModelId ? c.fakeModelId : c.modelId;
    return (c.used ? 200000 : 0) + (keepOrder ? 0 : 100LL * shownId) + i;
  };
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rank(a) < rank(b); });
  // Remember where each card was so it can slide to its new cell.
  std::vector<int> oldCell(n);
  for (int i = 0; i < n; i++) oldCell[i] = hand[i].used ? std::max(0, 18 - (n - i)) : hand[i].place;
  std::vector<HandCardState> sorted;
  sorted.reserve(n);
  for (int i : order) sorted.push_back(hand[i]);
  hand = std::move(sorted);
  double t = now();
  for (int i = 0; i < n; i++) {
    hand[i].place = i;
    if (!animate) {
      hand[i].animFromCell = -1;
      continue;
    }
    int newCell = hand[i].used ? std::max(0, 18 - (n - i)) : i;
    int from = oldCell[order[i]];
    if (from != newCell) {
      hand[i].animFromCell = from;
      hand[i].animStart = t;
    }
  }
}

void Battle::settleChosen(int commandCardId) {
  // Port of dogfield hand.settle(): chosen cards leave the hand unless they
  // are miracles of a non-removal command (those stay, marked used, at the
  // end). Removed cards leave an empty place behind, except discarded cards
  // and sold non-first cards. commandCardId 0 means "no command card".
  std::string ability;
  if (commandCardId != 0) {
    for (auto& c : hand) {
      if (c.id == commandCardId) {
        if (const ItemDef* m = shownModel(c)) ability = m->ability;
        break;
      }
    }
  }
  bool keepsMiracles = !(ability == "discard" || ability == "sacrifice" || ability == "sell");
  const Rules& r = app.data.rules();
  std::vector<HandCardState> cards = hand;
  std::vector<int> order;
  for (auto& c : hand) order.push_back(c.key);
  for (size_t i = 0; i < order.size(); i++) {
    auto it = std::find_if(cards.begin(), cards.end(), [&](const HandCardState& c) { return c.key == order[i]; });
    if (it == cards.end() || !it->chosen) continue;
    HandCardState card = *it;
    const ItemDef* shown = shownModel(card);
    if (shown && shown->isMiracle() && keepsMiracles) {
      if (!card.used) {
        card.used = true;
        card.chosen = false;
        cards.erase(it);
        cards.push_back(card);
      } else {
        it->chosen = false;
      }
      if ((int)cards.size() >= r.maxItems) continue;
    } else {
      cards.erase(it);
      if (ability == "discard" || (ability == "sell" && card.id != commandCardId)) continue;
    }
    HandCardState empty;
    empty.key = ++cardKeySeq;
    empty.place = (int)i;
    empty.enteredAt = now();
    size_t pos = std::min(i, cards.size());
    cards.insert(cards.begin() + (long)pos, empty);
  }
  hand = std::move(cards);
  for (auto& c : hand) c.chosen = false;
  if (hasTrade) tradeCard.chosen = false;
  chosenKeys.clear();
}

void Battle::settleOwnCard(int slotId, int commandCardId) {
  bool own = false;
  for (auto& c : hand) {
    if (c.id == slotId && c.id != 0) { c.chosen = true; own = true; }
  }
  if (!own) return;
  settleChosen(commandCardId);
  arrangeHand();
}

void Battle::takeInHand(FighterState& f, const ItemSlot& slot) {
  if (&f != self()) return;
  // Find an empty place, otherwise append.
  int idx = -1;
  for (size_t i = 0; i < hand.size(); i++) if (!hand[i].modelId) { idx = (int)i; break; }
  if (idx < 0) { addHandEmpty(); idx = (int)hand.size() - 1; }
  HandCardState& c = hand[idx];
  c.id = slot.id;
  c.modelId = slot.modelId > 0 ? slot.modelId : 0;
  c.fakeModelId = slot.fakeModelId;
  c.used = slot.used;
  c.cover = false;
  c.opening = true;
  c.coverSince = now();
  playSfx("gift");
}

void Battle::showLoss(int side, const std::vector<ItemSlot>& slots, bool leavesPlace) {
  bool isOwn = board.badgeFighter[side] >= 0 && fighter(board.badgeFighter[side]) == self();
  for (auto& slot : slots) {
    playSfx("show-removed-item");
    addBoardCard(side, makeFace(slot));
    if (isOwn) {
      for (size_t i = 0; i < hand.size(); i++) {
        if (hand[i].id == slot.id && hand[i].id != 0) { hand.erase(hand.begin() + i); break; }
      }
    }
  }
  if (isOwn) {
    if (leavesPlace) addHandEmpty();
    arrangeHand(true);
  }
}

void Battle::loseOverflow(int side, const std::optional<ItemSlot>& slot, bool leavesPlace) {
  if (!slot) return;
  addBoardCard(side, BoardCardState{});
  showLoss(side, {*slot}, leavesPlace);
  board.cards[side].clear();
  EffectState e;
  e.kind = "removal";
  e.side = side;
  e.models = {0, slot->modelId};
  addEffect(e, 1000);
  playSfx("remove-items");
}

void Battle::removeRest(int side, bool offering) {
  auto cards = board.cards[side];
  std::vector<int> models;
  for (size_t i = 1; i < cards.size(); i++) models.push_back(cards[i].modelId);
  if (!cards.empty()) board.cards[side].resize(1);
  EffectState e;
  e.kind = "removal";
  e.side = side;
  e.isOffering = offering;
  e.models = models;
  addEffect(e, 1000);
  playSfx(offering ? "sacrifice" : "remove-items");
}

void Battle::wakeCard(int side, const ItemSlot& slot) {
  (void)slot;
  if (board.cards[side].empty()) return;
  BoardCardState& c = board.cards[side].back();
  c.fading = true;
  c.fadingStart = now();
  c.fadingModelId = c.modelId;
  c.modelId = slot.modelId;
  c.disguised = false;
  c.hasFace = true;
}

void Battle::turnAroundBoard() {
  int oldSide = board.attackSide;
  int other = 1 - oldSide;
  // Keep filter cards of the defense with the attack; everything else is dropped.
  std::vector<BoardCardState> attack = board.cards[oldSide];
  std::vector<BoardCardState> defense = board.cards[other];
  std::vector<BoardCardState> keptDefense;
  for (auto it = defense.rbegin(); it != defense.rend(); ++it) {
    if (it->hasFace && it->modelId > 0 && model(it->modelId).ability == "filterAtkElement") keptDefense.insert(keptDefense.begin(), *it);
    else break;
  }
  board.cards[oldSide].clear();
  board.badgeFighter[oldSide] = -1;
  board.panels[oldSide].visible = false;
  board.hasGuardian = false;
  board.guardian.clear();
  board.flashSide = -1;
  board.cards[other] = attack;
  board.cards[other].insert(board.cards[other].end(), keptDefense.begin(), keptDefense.end());
  board.reversed = !board.reversed;
  board.attackSide = board.reversed ? 1 : 0;
  board.targetSide = -1;
}

void Battle::setFogNow(bool on) {
  fogOn = on;
  fogState = on ? "on" : "off";
  fogSince = now();
  FighterState* sf = self();
  if (!sf) return;
  if (on) sf->fog = "closed";
  else sf->fog = "clear";
  for (auto& f : fighters) {
    if (f.isEnemyOf(*sf)) f.fog = on ? "closed" : "clear";
  }
}

// ---------------------------------------------------------------- panels

void Battle::updatePanels() {
  auto modelsOn = [&](int side) {
    std::vector<const ItemDef*> out;
    for (auto& c : board.cards[side]) if (c.hasFace && c.modelId > 0) out.push_back(&model(c.modelId));
    return out;
  };
  int attackSide = board.attackSide;
  int other = 1 - attackSide;
  if (phase == BattlePhase::Defense) {
    auto attackers = modelsOn(attackSide);
    auto selected = chosenModels();
    bool filtered = !selected.empty() && selected[0]->ability == "filterAtkElement";
    PanelState& ap = board.panels[attackSide];
    ap.visible = true;
    ap.isAttack = true;
    ap.isFiltered = filtered;
    ap.attackOverride = incomingAttackValue;
    ap.hasHitRateOverride = true;
    ap.hitRateOverride = incomingHitRate;
    PanelState& dp = board.panels[other];
    dp.visible = true;
    dp.isAttack = false;
    dp.isFiltered = false;
    dp.attackOverride = 0;
    dp.hasHitRateOverride = false;
  } else if (phase == BattlePhase::Attack) {
    auto selected = chosenModels();
    int override = 0;
    if (!selected.empty() && selected[0]->ability == "atkBy2xMP") {
      FighterState* sf = self();
      if (sf) override = std::max(0, app.data.rules().mpAttackMultiplier * (sf->mp - calculateMpCost(selected)));
    }
    PanelState& ap = board.panels[attackSide];
    ap.visible = true;
    ap.isAttack = true;
    ap.isFiltered = false;
    ap.attackOverride = override;
    ap.hasHitRateOverride = false;
    board.panels[other].visible = false;
  }
}

std::vector<const ItemDef*> Battle::chosenModels() const {
  std::vector<const ItemDef*> out;
  for (int key : chosenKeys) {
    const HandCardState* c = findCardByKey(key);
    if (!c) continue;
    if (const ItemDef* m = shownModel(*c)) out.push_back(m);
  }
  return out;
}

std::vector<const ItemDef*> Battle::boardModels(int side) const {
  std::vector<const ItemDef*> out;
  for (auto& c : board.cards[side]) if (c.hasFace && c.modelId > 0) out.push_back(&model(c.modelId));
  return out;
}

std::vector<const ItemDef*> Battle::defenseItems() const {
  auto out = boardModels(board.attackSide);
  if (out.size() >= 2 && out[0]->ability == "callPhenomenon") out.erase(out.begin());
  return out;
}


// ---------------------------------------------------------------- lifecycle & snapshots

Battle::Battle(App& a, const GameState& game, const std::string& uid, const std::string& mk, int viewerId)
    : app(a), selfUserId(uid), viewerFighterId(viewerId), modeKey(mk) {
  if (auto* mi = app.data.mode(mk)) modeIndex = mi->index;
  doomLimit = game.tiebreakGF ? *game.tiebreakGF : -1;
  doomCount = 0;
  const Rules& r = app.data.rules();
  for (auto& p : game.players) {
    FighterState f;
    f.id = p.id;
    if (p.userId) { f.hasUserId = true; f.userId = *p.userId; }
    f.name = p.name;
    if (p.alias) { f.hasAlias = true; f.alias = *p.alias; }
    f.team = p.team;
    f.isBot = p.isBot;
    f.isSelf = viewerFighterId >= 0 ? f.id == viewerFighterId : (f.hasUserId && f.userId == selfUserId);
    f.hp = r.startingHp; f.mp = r.startingMp; f.cp = r.startingCp;
    fighters.push_back(f);
  }
  lastReceived = game;
  if (game.updateCount <= 0) {
    // Pre-start room snapshot: fighters only, no turn is started until the
    // first real snapshot arrives (mirrors the web client's constructor).
    lastUpdateCount = 0;
    return;
  }
  bool freshStart = game.updateCount <= 1 && !game.events.empty() && !game.isOver;
  if (freshStart) {
    lastUpdateCount = game.updateCount;
    queue_.push_back(game);
    startPlayback();
  } else {
    lastUpdateCount = game.updateCount;
    reconcileFromGame(game);
    if (game.isOver) {
      phase = BattlePhase::None;
      hasTrade = false;
    } else {
      startTurn();
    }
  }
}

Battle::~Battle() { close(); }

void Battle::close() {
  if (closed_) return;
  closed_ = true;
  generation_++;
  timers_.clear();
  queue_.clear();
  effects.clear();
  isPlaying_ = false;
  chosenKeys.clear();
  if (playbackTask_) { playbackTask_.reset(); }
}

void Battle::emitEffect(const EffectState& e) {
  addEffect(e, 1000);
}


void Battle::scheduleWait(int ms, std::coroutine_handle<> h) {
  TimerEntry t;
  t.due = app.frameNow + (uint64_t)std::max(0, ms);
  t.handle = h;
  t.generation = generation_;
  timers_.push_back(t);
}

void Battle::tick(uint64_t nowMs) {
  if (closed_) return;
  double t = (double)nowMs;
  effects.erase(std::remove_if(effects.begin(), effects.end(), [t](const EffectState& e) { return t - e.start >= e.duration; }), effects.end());
  std::vector<TimerEntry> due;
  for (auto it = timers_.begin(); it != timers_.end();) {
    if (it->due <= nowMs) {
      due.push_back(*it);
      it = timers_.erase(it);
    } else ++it;
  }
  for (auto& tm : due) {
      if (tm.generation == generation_ && !closed_ && !tm.handle.done()) tm.handle.resume();
  }
}

void Battle::startPlayback() {
  if (closed_ || isPlaying_) return;
  isPlaying_ = true;
  withdrawCommand(); // a new snapshot's events start from a clean command state
  playbackTask_.reset();
  playbackTask_ = std::make_unique<Task>(playLoop());
  playbackTask_->h.resume();
}

void Battle::finishPlayback() {
  isPlaying_ = false;
  if (!closed_) {
    if (isOver) { phase = BattlePhase::None; hasTrade = false; }
    else startTurn();
  }
}

Task Battle::playLoop() {
  while (!queue_.empty()) {
    GameState snap = queue_.front();
    queue_.pop_front();
    uint64_t gen = generation_;
    for (auto& ev : snap.events) {
      if (closed_ || gen != generation_) co_return;
      co_await playEvent(ev);
    }
    if (closed_ || gen != generation_) co_return;
    reconcileFromGame(snap);
  }
  finishPlayback();
  co_return;
}

void Battle::receive(const GameState& game) {
  if (closed_) return;
  // Mirrors the web client's receive(): stale snapshots are ignored entirely,
  // bot flags sync from every snapshot, and an equal snapshot is a no-op.
  if (game.updateCount < lastUpdateCount) return;
  for (auto& p : game.players) {
    if (FighterState* f = fighter(p.id)) f->isBot = p.isBot;
  }
  if (game.updateCount == lastUpdateCount) return;
  lastReceived = game;
  if (game.updateCount == lastUpdateCount + 1 && !game.events.empty()) {
    lastUpdateCount = game.updateCount;
    queue_.push_back(game);
    if (!isPlaying_) startPlayback();
    return;
  }
  // Gap or snapshot without events: cancel the animation and show what the server says.
  generation_++;
  timers_.clear();
  queue_.clear();
  effects.clear();
  playbackTask_.reset();
  isPlaying_ = false;
  phase = BattlePhase::None;
  hasTrade = false;
  chosenKeys.clear();
  hasExchange = false;
  aimFighter = -1;
  lastUpdateCount = game.updateCount;
  reconcileFromGame(game);
  if (game.isOver) { phase = BattlePhase::None; hasTrade = false; }
  else startTurn();
}

void Battle::buildInitialState(const GameState& game) {
  (void)game;
}

void Battle::loadBoardFromGame(const GameState& game) {
  clearBoard();
  board.ending = false;
  board.winners.clear();
  if (game.attack) {
    const AttackCommand& a = *game.attack;
    board.reversed = a.reversed;
    board.attackSide = board.reversed ? 1 : 0;
    int side = board.attackSide, other = 1 - side;
    if (fighter(a.playerId)) setBadge(side, a.playerId);
    if (a.guardian) {
      board.hasGuardian = true;
      board.guardian = *a.guardian;
      addBoardCard(side, BoardCardState{});
      if (a.itemModelIds.size() == 1) addBoardCard(side, BoardCardState{});
    }
    for (int id : a.itemModelIds) {
      BoardCardState c = makeModelFace(id);
      if (id > 0) {
        const ItemDef& m = model(id);
        if (m.ability == "atkBy2xMP") { c.showDamage = a.atk; c.showAttackDamage = true; }
        else if (m.ability == "attackDyingly") { c.showDamage = a.atk; c.hitRateOverride = a.hitRate; }
        else if (m.ability == "counterAtk" || m.ability == "counter2xAtk") c.showDamage = a.atk;
        else if (m.ability == "counterBoost2xMP") c.mpBoost = a.mp;
        else if (m.ability == "counterTakeCP") c.cpTaken = a.cp;
        else if (m.ability == "counterCurse") c.counterCurse = m.curse;
      }
      addBoardCard(side, c);
    }
    PanelState& ap = board.panels[side];
    ap.visible = true; ap.isAttack = true; ap.isFiltered = false;
    ap.attackOverride = a.atk; ap.hasHitRateOverride = true; ap.hitRateOverride = a.hitRate;
    if (a.targetPlayerId > 0) {
      if (FighterState* t = fighter(a.targetPlayerId)) {
        if (t->id == a.playerId) {
          board.targetSide = side;
        } else {
          setBadge(other, t->id, t->isHidden());
          board.targetSide = other;
        }
        if (a.buyingItemModelId > 0) {
          addBoardCard(other, BoardCardState{});
          addBoardCard(other, makeModelFace(a.buyingItemModelId));
          board.panels[other].visible = false;
        }
      }
    }
  } else {
    int id = game.attackTurnPlayerId;
    if (id <= 0 && !game.players.empty()) id = game.players[0].id;
    if (fighter(id)) setBadge(0, id);
  }
}

void Battle::applyTruth(const GameState& game) { reconcileFromGame(game); }

void Battle::reconcileFromGame(const GameState& game) {
  for (auto& p : game.players) {
    FighterState* f = fighter(p.id);
    if (!f) {
      FighterState nf;
      nf.id = p.id;
      if (p.userId) { nf.hasUserId = true; nf.userId = *p.userId; }
      nf.name = p.name;
      if (p.alias) { nf.hasAlias = true; nf.alias = *p.alias; }
      nf.team = p.team;
      nf.isSelf = viewerFighterId >= 0 ? nf.id == viewerFighterId : (nf.hasUserId && nf.userId == selfUserId);
      fighters.push_back(nf);
      f = &fighters.back();
    }
    f = fighter(p.id);
    if (p.userId) { f->hasUserId = true; f->userId = *p.userId; } else { f->hasUserId = false; f->userId.clear(); }
    f->name = p.name;
    if (p.alias) { f->hasAlias = true; f->alias = *p.alias; } else f->hasAlias = false;
    f->team = p.team;
    f->isBot = p.isBot;
    f->isSelf = viewerFighterId >= 0 ? f->id == viewerFighterId : (f->hasUserId && f->userId == selfUserId);
    f->hp = p.hp; f->mp = p.mp; f->cp = p.cp;
    f->curses = p.curses;
    f->guardian = p.guardian ? *p.guardian : "";
    f->hasGuardian = p.guardian.has_value();
    f->confusion = std::max(0, p.confusionCount);
    f->dead = p.dead;
    std::vector<int> miracles;
    for (auto& slot : p.items) if (slot.used && slot.modelId > 0) miracles.push_back(slot.modelId);
    std::sort(miracles.begin(), miracles.end());
    if (f->isSelf) {
      // Sync the hand with the snapshot in place, reusing existing card
      // objects matched by slot id. Rebuilding every card from scratch (new
      // keys, fresh entry state) made the whole hand reshuffle and slide at
      // the end of every snapshot, right before the next turn starts.
      std::vector<HandCardState> synced;
      synced.reserve(p.items.size());
      std::vector<char> taken(hand.size(), 0);
      bool differs = hand.size() != p.items.size();
      for (auto& slot : p.items) {
        HandCardState* old = nullptr;
        for (size_t i = 0; i < hand.size(); i++) {
          if (!taken[i] && slot.id != 0 && hand[i].id == slot.id) { old = &hand[i]; taken[i] = 1; break; }
        }
        if (!old && slot.id == 0) {
          for (size_t i = 0; i < hand.size(); i++) {
            if (!taken[i] && hand[i].id == 0) { old = &hand[i]; taken[i] = 1; break; }
          }
        }
        HandCardState c = old ? *old : HandCardState{};
        if (!old) {
          differs = true;
          c.key = ++cardKeySeq;
          c.enteredAt = now();
          c.place = (int)synced.size();
        }
        if (!old || c.id != slot.id || c.modelId != (slot.modelId > 0 ? slot.modelId : 0) ||
            c.fakeModelId != slot.fakeModelId || c.used != slot.used)
          differs = true;
        c.id = slot.id;
        c.modelId = slot.modelId > 0 ? slot.modelId : 0;
        c.fakeModelId = slot.fakeModelId;
        c.used = slot.used;
        synced.push_back(c);
      }
      for (char t : taken) if (!t) differs = true;
      if (differs) {
        for (auto& c : synced) c.chosen = false;
        hand = std::move(synced);
        arrangeHand(true, false);
        chosenKeys.clear();
      }
    }
    if (p.dead) f->confusion = 0;
  }
  serverAttack = game.attack;
  attackTurnPlayerId = game.attackTurnPlayerId;
  doomCount = game.gf;
  doomLimit = game.tiebreakGF ? *game.tiebreakGF : -1;
  isOver = game.isOver;
  hasStarted = true;
  if (isOver) {
    phase = BattlePhase::None;
    hasTrade = false;
    chosenKeys.clear();
    hasExchange = false;
    aimFighter = -1;
    loadBoardFromGame(game);
    board.ending = true;
    board.winners.clear();
    for (auto* w : winners()) board.winners.push_back(w->id);
    return;
  }
  loadBoardFromGame(game);
  darknessOn = doomLimit >= 0 && doomCount >= doomLimit;
  if (FighterState* sf = self()) {
    bool fog = !sf->dead && sf->hasCurse("fog");
    setFogNow(fog);
    if (fog) { sf->fog = "closed"; for (auto& f : fighters) if (f.isEnemyOf(*sf)) f.fog = "closed"; }
    else for (auto& f : fighters) f.fog = "clear";
  }
}

void Battle::loadGame(const GameState& game, bool initial) {
  reconcileFromGame(game);
  if (!initial) {
    phase = BattlePhase::None;
    hasTrade = false;
    chosenKeys.clear();
  }
}

void Battle::startTurn() {
  if (isOver) { phase = BattlePhase::None; hasTrade = false; chosenKeys.clear(); hasExchange = false; aimFighter = -1; return; }
  FighterState* sf = self();
  if (!sf) { phase = BattlePhase::None; return; }
  if (isPlaying_) return;
  int attackSide = board.attackSide, other = 1 - attackSide;
  FighterState* attacker = board.badgeFighter[attackSide] >= 0 ? fighter(board.badgeFighter[attackSide]) : nullptr;
  if (!attacker) attacker = fighter(serverAttack ? serverAttack->playerId : attackTurnPlayerId);
  FighterState* target = board.badgeFighter[other] >= 0 ? fighter(board.badgeFighter[other]) : nullptr;
  bool isOffer = !board.cards[other].empty();
  bool isDefense = target != nullptr && !isOffer;
  bool purchase = target != nullptr && isOffer;
  FighterState* expected = isDefense ? target : attacker;
  if (!expected) expected = fighter(attackTurnPlayerId);
  if (!expected || expected != sf) {
    for (auto& c : hand) c.chosen = false;
    tradeCard.chosen = false;
    chosenKeys.clear();
    hasTrade = false;
    hasExchange = false;
    aimFighter = -1;
    phase = BattlePhase::None;
    return;
  }
  for (auto& c : hand) c.chosen = false;
  chosenKeys.clear();
  aimFighter = -1;
  hasExchange = false;
  if (purchase) {
    board.hasGuardian = false;
    board.guardian.clear();
    board.cards[attackSide].clear();
    hasTrade = false;
    phase = BattlePhase::Purchase;
    playSfx("start-turn");
    return;
  }
  if (isDefense) {
    hasTrade = false;
    phase = BattlePhase::Defense;
    incomingItems = defenseItems();
    incomingAttackValue = serverAttack ? serverAttack->atk : 0;
    incomingHitRate = serverAttack ? serverAttack->hitRate : 0;
    incomingHasAttack = hasAttackValue(incomingItems, incomingAttackValue);
    updatePanels();
    playSfx("start-turn");
    return;
  }
  phase = BattlePhase::Attack;
  hasTrade = true;
  tradeCard = HandCardState{};
  tradeCard.key = ++cardKeySeq;
  tradeCard.id = 0;
  tradeCard.modelId = (doomLimit >= 0 && doomCount >= doomLimit) ? 2 : 1;
  tradeCard.place = 0;
  incomingItems.clear();
  incomingAttackValue = 0;
  incomingHitRate = 0;
  incomingHasAttack = false;
  updatePanels();
  playSfx("start-turn");
}

void Battle::withdrawCommand() {
  if (phase != BattlePhase::Attack && phase != BattlePhase::Defense) { phase = BattlePhase::None; return; }
  keepOnly({});
  if (phase == BattlePhase::Attack) {
    int other = 1 - board.attackSide;
    board.badgeFighter[other] = -1;
    board.targetSide = -1;
  }
  updatePanels();
  for (auto& c : hand) c.chosen = false;
  tradeCard.chosen = false;
  chosenKeys.clear();
  hasTrade = false;
  hasExchange = false;
  aimFighter = -1;
  phase = BattlePhase::None;
}

// ---------------------------------------------------------------- command selection

void Battle::keepOnly(const std::vector<int>& kept) {
  for (auto& c : hand) c.chosen = false;
  if (hasTrade) tradeCard.chosen = false;
  for (int key : kept) {
    if (HandCardState* c = findCardByKey(key)) c->chosen = true;
  }
  chosenKeys = kept;
  if (phase == BattlePhase::Attack) {
    int side = board.attackSide;
    board.cards[side].clear();
    for (int key : kept) {
      const HandCardState* c = findCardByKey(key);
      if (!c) continue;
      const ItemDef* m = shownModel(*c);
      if (!m) continue;
      BoardCardState bc;
      bc.modelId = m->id;
      bc.hasFace = true;
      bc.disguised = c->fakeModelId != 0;
      addBoardCard(side, bc);
    }
  } else if (phase == BattlePhase::Defense) {
    int side = 1 - board.attackSide;
    board.cards[side].clear();
    for (int key : kept) {
      const HandCardState* c = findCardByKey(key);
      if (!c) continue;
      const ItemDef* m = shownModel(*c);
      if (!m) continue;
      BoardCardState bc;
      bc.modelId = m->id;
      bc.hasFace = true;
      bc.disguised = c->fakeModelId != 0;
      addBoardCard(side, bc);
    }
  }
}

bool Battle::fits(const std::vector<int>& kept, const HandCardState& card) {
  const ItemDef* cand = shownModel(card);
  if (!cand) return false;
  std::vector<const ItemDef*> selected;
  for (int key : kept) {
    const HandCardState* c = findCardByKey(key);
    if (!c) continue;
    if (const ItemDef* m = shownModel(*c)) selected.push_back(m);
  }
  CommandContext ctx;
  if (phase == BattlePhase::Defense) {
    ctx.defense = true;
    ctx.hasFlashCurse = self() && self()->hasCurse("flash");
    ctx.incomingItems = defenseItems();
    ctx.incomingHasAttackValue = hasAttackValue(ctx.incomingItems, incomingAttackValue);
    std::string atkElement = getAttackElement(ctx.incomingItems);
    ctx.attackElementDef = atkElement.empty() ? nullptr : app.data.element(atkElement);
    ctx.candidateElementDef = cand->element.empty() ? nullptr : app.data.element(cand->element);
  } else {
    ctx.defense = false;
    ctx.candidateHasSelectionOverlay = card.used;
  }
  return canApplyCommand(selected, *cand, ctx);
}

bool Battle::canChoose(const HandCardState& card) const {
  if (isPlaying_ || (phase != BattlePhase::Attack && phase != BattlePhase::Defense)) return false;
  if (!card.modelId) return false;
  if (card.chosen) return true;
  const ItemDef* cand = shownModel(card);
  if (!cand) return false;
  std::vector<const ItemDef*> selected;
  for (int key : chosenKeys) {
    const HandCardState* c = findCardByKey(key);
    if (!c) continue;
    if (const ItemDef* m = shownModel(*c)) selected.push_back(m);
  }
  CommandContext ctx;
  if (phase == BattlePhase::Defense) {
    ctx.defense = true;
    ctx.hasFlashCurse = self() && self()->hasCurse("flash");
    ctx.incomingItems = defenseItems();
    ctx.incomingHasAttackValue = hasAttackValue(ctx.incomingItems, incomingAttackValue);
    std::string atkElement = getAttackElement(ctx.incomingItems);
    ctx.attackElementDef = atkElement.empty() ? nullptr : app.data.element(atkElement);
    ctx.candidateElementDef = cand->element.empty() ? nullptr : app.data.element(cand->element);
  } else {
    ctx.defense = false;
    ctx.candidateHasSelectionOverlay = card.used;
  }
  return isDiscardOrSaleCommand(selected, *cand, ctx);
}

void Battle::toggleCard(int key) {
  HandCardState* card = findCardByKey(key);
  if (!card || app.replayActive || isPlaying_ || (phase != BattlePhase::Attack && phase != BattlePhase::Defense)) return;
  bool chosen = std::find(chosenKeys.begin(), chosenKeys.end(), key) != chosenKeys.end();
  if (!chosen && !canChoose(*card)) return;
  playSfx(chosen ? "cancel-item" : "select-item");
  if (chosen) {
    int idx = 0;
    for (size_t i = 0; i < chosenKeys.size(); i++) if (chosenKeys[i] == key) { idx = (int)i; break; }
    if (idx == 0 && phase != BattlePhase::Defense) {
      keepOnly({});
    } else {
      std::vector<int> kept;
      for (size_t i = 0; i < chosenKeys.size(); i++) {
        int k = chosenKeys[i];
        if (k == key) continue;
        const HandCardState* other = findCardByKey(k);
        if (other && fits(kept, *other)) kept.push_back(k);
      }
      std::vector<int> result;
      for (size_t i = 0; i < chosenKeys.size(); i++) {
        int k = chosenKeys[i];
        if ((int)i < idx) result.push_back(k);
        else if (std::find(kept.begin(), kept.end(), k) != kept.end()) result.push_back(k);
      }
      keepOnly(result);
    }
    updatePanels();
    if (chosenKeys.empty()) hasExchange = false;
    return;
  }
  std::vector<int> kept = chosenKeys;
  while (!fits(kept, *card)) {
    if (kept.empty()) return;
    kept.pop_back();
  }
  keepOnly(kept);
  kept.push_back(key);
  keepOnly(kept);
  updatePanels();
  if (phase == BattlePhase::Defense || chosenKeys.size() != 1) return;
  FighterState* sf = self();
  const ItemDef* cand = shownModel(*card);
  if (!sf || !cand) return;
  if (cand->ability == "exchange") {
    hasExchange = true;
    exchangeHp = sf->hp; exchangeMp = sf->mp; exchangeCp = sf->cp;
  } else {
    hasExchange = false;
  }
  bool aimedAtEnemy = aimFighter >= 0 && fighter(aimFighter) && fighter(aimFighter)->isEnemyOf(*sf);
  if (isDirectTargetCommand(*cand)) {
    if (!aimedAtEnemy) {
      auto en = enemiesOf(*sf);
      if (!en.empty()) aimAt(en[(size_t)std::rand() % en.size()]->id);
    }
  } else if (aimedAtEnemy) {
    aimAt(-1);
  }
}

void Battle::aimAt(int fighterId) {
  if (isPlaying_ || phase != BattlePhase::Attack || aimFighter == fighterId) return;
  FighterState* sf = self();
  if (!sf) return;
  FighterState* target = fighterId >= 0 ? fighter(fighterId) : nullptr;
  bool unsure = sf->hasCurse("fog") && target && target->isEnemyOf(*sf) && enemiesOf(*sf).size() >= 2;
  playSfx(unsure ? "fog" : "target-player");
  aimFighter = target ? target->id : -1;
  int attackSide = board.attackSide, other = 1 - attackSide;
  if (!target) {
    board.badgeFighter[other] = -1;
    board.badgeCover[other] = 0;
    board.targetSide = -1;
  } else if (target == sf) {
    board.badgeFighter[other] = -1;
    board.badgeCover[other] = 0;
    board.targetSide = attackSide;
  } else {
    setBadge(other, target->id, target->isHidden());
    board.targetSide = other;
  }
}

void Battle::changeExchange(const std::string& stat, int amount) {
  if (app.replayActive || !hasExchange) return;
  playSfx("increase");
  const Rules& r = app.data.rules();
  int maxTarget = stat == "mp" ? r.maxMp : r.maxCp;
  int target = stat == "mp" ? exchangeMp : exchangeCp;
  auto res = transferStat(exchangeHp, target, amount, r.maxHp, maxTarget);
  exchangeHp = res.first;
  if (stat == "mp") exchangeMp = res.second;
  else exchangeCp = res.second;
}

void Battle::submit() {
  if (app.replayActive || isPlaying_ || (phase != BattlePhase::Attack && phase != BattlePhase::Defense)) return;
  FighterState* sf = self();
  if (!sf) return;
  bool defending = phase == BattlePhase::Defense;
  auto selected = chosenModels();
  bool hasWeapon = false;
  for (auto& c : hand) {
    if (c.used) continue;
    const ItemDef* m = shownModel(c);
    if (m && m->isWeapon()) { hasWeapon = true; break; }
  }
  std::string alert = validateItemAction(selected, sf->mp, defending, !defending && selected.empty() && hasWeapon);
  if (!alert.empty()) {
    playSfx("alert");
    alert_ = app.data.text("alerts", alert);
    if (alert_.empty()) alert_ = alert;
    alertUntil_ = now() + 1500.0;
    return;
  }
  playSfx("command");
  ojson command = ojson::object();
  std::vector<int> itemIds;
  for (int key : chosenKeys) {
    const HandCardState* c = findCardByKey(key);
    if (!c) continue;
    itemIds.push_back(c->id); // trade card id is 0
  }
  if (!itemIds.empty()) command["itemIds"] = itemIds;
  if (defending) {
    // No exchange in defense.
  } else if (hasExchange) {
    command["mp"] = exchangeMp;
    command["cp"] = exchangeCp;
  }
  if (!defending && aimFighter >= 0) command["targetPlayerId"] = aimFighter;
  // Settle the played cards out of the hand locally (miracles stay used);
  // the snapshot events then show the outcome on top of the settled hand.
  settleChosen(itemIds.empty() ? 0 : itemIds[0]);
  if (!itemIds.empty()) arrangeHand(false, false); // settle instantly at turn end; no reshuffle slide
  if (defending) {
    clearSide(1 - board.attackSide);
  } else {
    clearSide(board.attackSide);
    int other = 1 - board.attackSide;
    board.badgeFighter[other] = -1;
    board.badgeCover[other] = 0;
    board.targetSide = -1;
  }
  hasTrade = false;
  hasExchange = false;
  aimFighter = -1;
  phase = BattlePhase::None;
  ojson payload = ojson::object();
  payload["command"] = command;
  app.sendRoomAction("submit-command", payload, true);
}

void Battle::answerOffer(bool bought) {
  if (app.replayActive || isPlaying_ || phase != BattlePhase::Purchase) return;
  playSfx("command");
  phase = BattlePhase::None;
  ojson payload = ojson::object();
  ojson cmd = ojson::object();
  cmd["bought"] = bought;
  payload["command"] = cmd;
  app.sendRoomAction("submit-command", payload, true);
}



// ---------------------------------------------------------------- director

Task Battle::waitForDefense(FighterState* f) {
  if (!f) co_return;
  if (!f->dead && !f->isBot) co_return;
  if (f->hasCurse("flash") && !f->isHidden()) board.flashSide = board.affectedSide();
  co_await wait(500);
  co_return;
}

Task Battle::playEvent(const BattleEvent& ev) {
  // Mods can name the prophet an event is about via shownPlayerId: badge that
  // fighter on the target side for the duration of the handler (the web
  // client's showing()), then restore the previous badge.
  int shownId = 0;
  if (ev.data.is_object() && ev.data.contains("shownPlayerId")) {
    const ojson& v = ev.data["shownPlayerId"];
    if (v.is_number_integer()) shownId = (int)v.get<long long>();
    else if (v.is_number_unsigned()) shownId = (int)v.get<unsigned long long>();
    else if (v.is_number_float()) {
      double d = v.get<double>();
      if (std::isfinite(d) && std::floor(d) == d && d >= INT_MIN && d <= INT_MAX) shownId = (int)d;
    }
  }
  FighterState* shown = shownId != 0 ? fighter(shownId) : nullptr;
  if (!shown) {
    co_await dispatchPlayEvent(ev);
    co_return;
  }
  int side = 1 - board.attackSide;
  FighterState* atk = attackerFighter();
  bool shownIsAttacker = atk && shown->id == atk->id;
  int wantBadge = shownIsAttacker ? -1 : shown->id;
  if (board.badgeFighter[side] == wantBadge) {
    co_await dispatchPlayEvent(ev);
    co_return;
  }
  int savedBadge = board.badgeFighter[side];
  int savedCover = board.badgeCover[side];
  double savedSince = board.badgeCoverSince[side];
  setBadge(side, wantBadge, wantBadge >= 0 && shown->isHidden());
  co_await dispatchPlayEvent(ev);
  board.badgeFighter[side] = savedBadge;
  board.badgeCover[side] = savedCover;
  board.badgeCoverSince[side] = savedSince;
  co_return;
}

Task Battle::dispatchPlayEvent(const BattleEvent& ev) {
  const std::string& a = ev.action;
  if (app.modRuntime && app.modRuntime->hasEvent(a)) {
    // Streamed mod handlers wrap the original event (web registry
    // semantics): show their picture first, and only continue to the
    // original playback below when the handler called next().
    auto res = app.modRuntime->callEvent(a, ev.data.dump(), board.affectedSide());
    if (res) {
      if (res->hasPicture) {
        EffectState e;
        e.kind = "modevent";
        e.modNode = std::make_shared<ModVNode>(res->picture);
        int dur = std::clamp(res->durationMs, 250, 4000);
        addEffect(e, dur);
        co_await wait(dur);
      }
      if (!res->nextCalled) co_return;
    }
  }
  if (a == "startGame") co_await evStartGame(ev);
  else if (a == "gift") co_await evGift(ev);
  else if (a == "advanceGF") co_await evNextTurn(ev);
  else if (a == "useAttackItems") co_await evAttack(ev);
  else if (a == "useDefenseItems") co_await evDefend(ev);
  else if (a == "attackByGuardian") co_await evAttackByGuardian(ev);
  else if (a == "attackDyingly") co_await evAttackDyingly(ev);
  else if (a == "nextAttack") co_await evNextAttack(ev);
  else if (a == "setTargetPlayer") co_await evTarget(ev);
  else if (a == "hit") co_await evHit(ev);
  else if (a == "miss") co_await evMiss(ev);
  else if (a == "bounce") co_await evBounce(ev);
  else if (a == "reflect") co_await evReflect();
  else if (a == "pray") co_await evPray(ev);
  else if (a == "discard") co_await evDiscard(ev, false);
  else if (a == "sacrifice") co_await evDiscard(ev, true);
  else if (a == "phenomenon") co_await evPhenomenon(ev);
  else if (a == "useDevilItem") co_await evUseDevil(ev);
  else if (a == "exchange") co_await evExchange(ev);
  else if (a == "sell") co_await evSell(ev);
  else if (a == "buy") co_await evBuy(ev);
  else if (a == "canNotBuy") co_await evCanNotBuy(ev);
  else if (a == "setBought") co_await evAnswerOffer(ev);
  else if (a == "addItem") co_await evAddItem(ev);
  else if (a == "dealDamage") co_await evDamage(ev, false);
  else if (a == "dealDarkDamage") co_await evDamage(ev, true);
  else if (a == "boostHP") co_await evBoost(ev, "hp");
  else if (a == "boostMP") co_await evBoost(ev, "mp");
  else if (a == "boostCP") co_await evBoostCp(ev);
  else if (a == "boostCPOfEverybody") co_await evBoostEverybodyCp(ev);
  else if (a == "collectCPOfEverybody") co_await evCollectCp(ev);
  else if (a == "takeCP") co_await evTakeCp(ev);
  else if (a == "addCurse") co_await evAddCurse(ev);
  else if (a == "setCurseOfEverybody") co_await evCurseEverybody(ev);
  else if (a == "disease") co_await evDisease(ev);
  else if (a == "upgradeDisease") co_await evWorsenDisease(ev);
  else if (a == "upgradeHeaven") co_await evHeaven(ev);
  else if (a == "removeCurses") co_await evRemoveCurses(ev);
  else if (a == "confuseEverybody") co_await evConfuseEverybody();
  else if (a == "setGuardian") co_await evSetGuardian(ev);
  else if (a == "setGuardianOfEverybody") co_await evSetGuardianEverybody(ev);
  else if (a == "removeGuardian") co_await evRemoveGuardian(ev);
  else if (a == "removeItems") co_await evRemoveItems(ev, false);
  else if (a == "removeUsedMiracles") co_await evRemoveItems(ev, true);
  else if (a == "removeSomething") co_await evRemoveSomething(ev);
  else if (a == "redraw") co_await evRedraw();
  else if (a == "replaceItems") co_await evReplaceItems(ev);
  else if (a == "selfCurse") co_await evSelfCurse(ev);
  else if (a == "counterAttack") co_await evCounterAttack(ev);
  else if (a == "revive") co_await evRevive(ev);
  else if (a == "die") co_await evDie(ev);
  else if (a == "endGame") co_await evEndGame(ev);
  else if (a == "attractDanger") co_await evAttractDanger(ev);
  else if (a == "syncPlayer") co_await evSync(ev);
  else if (a == "join") co_await evJoin(ev);
  else if (a == "setHPOfEverybody") co_await evSetHpEverybody(ev);
  else if (a == "leave") {
    if (FighterState* f = fighter(ev.playerId)) {
      fighters.erase(std::remove_if(fighters.begin(), fighters.end(), [&](const FighterState& x) { return x.id == f->id; }), fighters.end());
    }
    co_await wait(250);
  } else if (a == "block") {
    int side = board.affectedSide();
    EffectState e; e.kind = "word"; e.word = "block"; e.side = side; addEffect(e, 1000); playSfx("block");
    co_await wait(1000);
  } else if (a == "safe") {
    if (!attackerFighter() || !attackerFighter()->isHidden()) {
      int side = board.affectedSide();
      EffectState e; e.kind = "word"; e.word = "safe"; e.side = side; addEffect(e, 1000); playSfx("safe");
      co_await wait(1000);
    }
  } else if (a.find(':') != std::string::npos) {
    // A mod event ("<mod>:<name>") with no native handler (the web client's
    // client.tsx would show it). Show its payload generically: a text field
    // if the server sent one, else the card it carries, else its name.
    std::string text;
    if (ev.data.is_object()) {
      for (const char* field : {"text", "message", "label", "title"}) {
        if (ev.data.contains(field) && ev.data[field].is_string() && !ev.data[field].get<std::string>().empty()) {
          text = ev.data[field].get<std::string>();
          break;
        }
      }
      if (ev.data.contains("sound") && ev.data["sound"].is_string()) playSfx(ev.data["sound"].get<std::string>());
    }
    if (text.empty() && ev.itemModelId > 0) text = app.data.card(ev.itemModelId).name;
    if (text.empty() && ev.item && ev.item->modelId > 0) text = slotModel(*ev.item).name;
    if (text.empty()) text = a.substr(a.find(':') + 1);
    for (size_t pos = text.find("<br>"); pos != std::string::npos; pos = text.find("<br>", pos + 1)) text.replace(pos, 4, "\n");
    EffectState e;
    e.kind = "modevent";
    e.word = text;
    addEffect(e, 1500);
    co_await wait(1500);
  } else {
    co_await wait(250);
  }
  co_return;
}

Task Battle::evStartGame(const BattleEvent& ev) {
  co_await wait(500);
  playSfx("start-game");
  doomCount = 0;
  board.banner = "opening";
  board.bannerSince = now();
  // startGame may carry the whole starting players (when a mod changes the start).
  if (ev.data.is_object() && ev.data.contains("players") && ev.data["players"].is_array()) {
    for (auto& pj : ev.data["players"]) {
      PlayerStatus p = decodePlayerStatus(pj);
      if (FighterState* f = fighter(p.id)) {
        f->hp = p.hp; f->mp = p.mp; f->cp = p.cp; f->curses = p.curses; f->dead = p.dead;
        f->guardian = p.guardian ? *p.guardian : ""; f->hasGuardian = p.guardian.has_value();
      }
    }
  }
  if (self()) {
    hand.clear();
    const Rules& r = app.data.rules();
    int itemCount = r.initialItems;
    if (ev.data.is_object() && ev.data.contains("itemCount")) {
      const ojson& v = ev.data["itemCount"];
      long long x = -1;
      if (v.is_number_integer()) x = v.get<long long>();
      else if (v.is_number_unsigned()) x = (long long)std::min<unsigned long long>(v.get<unsigned long long>(), (unsigned long long)INT_MAX);
      else if (v.is_number_float()) { double d = v.get<double>(); if (std::isfinite(d) && std::floor(d) == d) x = (long long)d; }
      if (x >= 0 && x <= INT_MAX) itemCount = (int)x;
    }
    itemCount = std::clamp(itemCount, 0, std::max(0, r.maxItems));
    for (int i = 0; i < itemCount; i++) addHandEmpty();
  }
  hasStarted = true;
  co_await wait(1500);
  co_return;
}

Task Battle::evGift(const BattleEvent& ev) {
  if (!ev.item) co_return;
  FighterState* f = fighterForEvent(ev);
  if (!f || f != self()) co_return;
  playSfx("gift");
  // Fill the first empty place, or add one if the hand is full.
  int idx = -1;
  for (size_t i = 0; i < hand.size(); i++) if (!hand[i].modelId) { idx = (int)i; break; }
  if (idx < 0) { addHandEmpty(); idx = (int)hand.size() - 1; }
  HandCardState& c = hand[idx];
  c.id = ev.item->id;
  c.modelId = ev.item->modelId > 0 ? ev.item->modelId : 0;
  c.fakeModelId = ev.item->fakeModelId;
  c.used = ev.item->used;
  c.cover = true;
  c.opening = true;
  c.coverSince = now();
  c.chosen = false;
  co_await wait(250);
  c.cover = false;
  c.opening = false;
  bool hasEmpty = false;
  for (auto& h : hand) if (!h.modelId) hasEmpty = true;
  if (!hasEmpty && c.modelId > 0 && !model(c.modelId).isDevil()) arrangeHand();
  co_return;
}

Task Battle::evNextTurn(const BattleEvent& ev) {
  clearBoard();
  if ((doomLimit == 1 && doomCount == 0) || (doomLimit >= 0 && doomCount + 1 >= doomLimit)) {
    // darkness appears when the last judgment starts
  }
  co_await wait(500);
  if (doomLimit == 1 && doomCount == 0) darknessOn = true;
  doomCount++;
  if (doomCount == doomLimit && doomLimit != 1) {
    playSfx("tiebreak");
    board.banner = "apocalypse";
    board.bannerSince = now();
    darknessOn = true;
    co_await wait(2000);
    clearBoard();
    co_await wait(500);
  }
  FighterState* f = fighter(ev.playerId);
  if (!f) co_return;
  setBadge(board.attackSide, f->id);
  if (f->confusion > 0) {
    EffectState e; e.kind = "confusion"; addEffect(e, 1000); playSfx("confusion");
    co_await wait(1000);
    co_return;
  }
  if (f != self()) playSfx("turn-player");
  if (f->isBot) co_await wait(500);
  co_return;
}

Task Battle::evAttack(const BattleEvent& ev) {
  int side = board.attackSide;
  FighterState* f = attackerFighter();
  if (!f) f = fighter(ev.playerId);
  bool confusedSelf = f && f == self() && f->confusion > 0;
  if (ev.items.empty()) {
    playSfx("use-no-items");
    board.panels[side].visible = true; board.panels[side].isAttack = true; board.panels[side].attackOverride = 0;
    co_await wait(500);
    if (confusedSelf) addHandEmpty();
    if (f && f->confusion > 0) f->confusion--;
    co_return;
  }
  std::vector<const ItemDef*> models;
  for (auto& slot : ev.items) {
    const ItemDef* shown = &slotModel(slot);
    playSfx("select-item");
    models.push_back(shown);
    addBoardCard(side, makeFace(slot));
    if (confusedSelf) {
      for (auto& c : hand) if (c.id == slot.id && c.id != 0) c.chosen = true;
    }
    PanelState& ap = board.panels[side];
    ap.visible = true; ap.isAttack = true; ap.isFiltered = false; ap.attackOverride = 0; ap.hasHitRateOverride = false;
    if (slotIsDream(slot)) {
      co_await wait(500);
      playSfx("dream");
      co_await wait(500);
      wakeCard(side, slot);
      models.back() = &model(slot.modelId);
      co_await wait(750);
    } else {
      co_await wait(500);
    }
  }
  if (f) {
    const Rules& r = app.data.rules();
    changeMp(f->hp, f->mp, -calculateMpCost(models), r);
    if (!models.empty() && models[0]->ability == "atkBy2xMP") {
      co_await wait(500);
      playSfx("atk-by-2x-mp");
      int value = r.mpAttackMultiplier * f->mp;
      auto cards = board.cards[side];
      for (auto& c : cards) if (c.hasFace && c.modelId > 0) { c.showDamage = value; c.showAttackDamage = true; break; }
      board.cards[side] = cards;
      board.panels[side].attackOverride = value;
      co_await wait(500);
      co_await wait(500);
      f->mp = 0;
    }
  }
  if (confusedSelf) {
    tradeCard.chosen = false;
    settleChosen(ev.items[0].id);
    arrangeHand();
  }
  if (f && f->confusion > 0) f->confusion--;
  co_return;
}

Task Battle::evDefend(const BattleEvent& ev) {
  int attackSide = board.attackSide, side = 1 - attackSide;
  if (ev.items.empty()) {
    playSfx("use-no-items");
    PanelState& dp = board.panels[side];
    dp.visible = true; dp.isAttack = false; dp.isFiltered = false; dp.attackOverride = 0; dp.hasHitRateOverride = false;
    co_await wait(500);
    co_return;
  }
  std::vector<const ItemDef*> models;
  bool filteredSoFar = false;
  for (auto& slot : ev.items) {
    playSfx("select-item");
    const ItemDef* shown = &slotModel(slot);
    addBoardCard(side, makeFace(slot));
    PanelState& ap = board.panels[attackSide];
    ap.visible = true; ap.isAttack = true; ap.attackOverride = incomingAttackValue; ap.hasHitRateOverride = true; ap.hitRateOverride = incomingHitRate;
    PanelState& dp = board.panels[side];
    dp.visible = true; dp.isAttack = false; dp.isFiltered = false; dp.attackOverride = 0; dp.hasHitRateOverride = false;
    if (shown->ability == "filterAtkElement") {
      filteredSoFar = true;
      ap.isFiltered = true;
      if (slotIsDream(slot)) {
        co_await wait(500);
        playSfx("dream");
        co_await wait(500);
        wakeCard(side, slot);
        co_await wait(750);
      } else {
        co_await wait(500);
      }
    } else {
      models.push_back(shown);
      ap.isFiltered = filteredSoFar;
      co_await wait(500);
      if (slotIsDream(slot)) {
        co_await wait(500);
        playSfx("dream");
        co_await wait(500);
        wakeCard(side, slot);
        models.back() = &model(slot.modelId);
        co_await wait(750);
      }
    }
  }
  if (FighterState* f = fighterForEvent(ev)) {
    const Rules& r = app.data.rules();
    changeMp(f->hp, f->mp, -calculateMpCost(models), r);
  }
  co_return;
}

Task Battle::evAttackByGuardian(const BattleEvent& ev) {
  if (!ev.attack) co_return;
  const AttackCommand& a = *ev.attack;
  clearBoard();
  co_await wait(500);
  int side = board.attackSide;
  FighterState* f = fighter(a.playerId);
  if (f) setBadge(side, f->id);
  std::string guardian = a.guardian ? *a.guardian : (f && f->hasGuardian ? f->guardian : "");
  {
    EffectState e; e.kind = "guardian"; e.word = "attacks"; e.curse = guardian; e.side = side; addEffect(e, 500); playSfx("attack-by-guardian");
  }
  co_await wait(500);
  if (!guardian.empty()) { board.hasGuardian = true; board.guardian = guardian; }
  if (a.guardian) {
    addBoardCard(side, BoardCardState{});
    if (a.itemModelIds.size() == 1) addBoardCard(side, BoardCardState{});
  }
  std::vector<const ItemDef*> models;
  for (int id : a.itemModelIds) {
    playSfx("select-item");
    models.push_back(&model(id));
    addBoardCard(side, makeModelFace(id));
    PanelState& ap = board.panels[side];
    ap.visible = true; ap.isAttack = true; ap.attackOverride = a.atk; ap.hasHitRateOverride = true; ap.hitRateOverride = a.hitRate;
    co_await wait(500);
  }
  if (!models.empty() && models[0]->ability == "atkBy2xMP" && f) {
    co_await wait(500); co_await wait(500); f->mp = 0;
  }
  co_return;
}

Task Battle::evAttackDyingly(const BattleEvent& ev) {
  if (!ev.attack || !ev.item) co_return;
  const AttackCommand& a = *ev.attack;
  clearBoard();
  co_await wait(500);
  playSfx("attack-dyingly");
  int side = board.attackSide;
  FighterState* f = fighter(a.playerId);
  if (f) setBadge(side, f->id);
  BoardCardState face = makeFace(*ev.item);
  if (slotIsDream(*ev.item) && ev.item->modelId != ev.item->fakeModelId) { face.showDamage = 0; face.hitRateOverride = 0; }
  else { face.showDamage = a.atk; face.hitRateOverride = a.hitRate; }
  addBoardCard(side, face);
  PanelState& ap = board.panels[side];
  ap.visible = true; ap.isAttack = true; ap.attackOverride = a.atk; ap.hasHitRateOverride = true; ap.hitRateOverride = a.hitRate;
  co_await wait(500);
  co_await wait(1500);
  if (slotIsDream(*ev.item)) {
    co_await wait(500); playSfx("dream"); co_await wait(500); wakeCard(side, *ev.item);
    board.panels[side].attackOverride = a.atk; board.panels[side].hitRateOverride = a.hitRate;
    co_await wait(750);
  }
  co_await wait(500);
  co_return;
}

Task Battle::evNextAttack(const BattleEvent& ev) {
  if (ev.attack) {
    clearBoard();
    board.reversed = ev.attack->reversed;
    board.attackSide = board.reversed ? 1 : 0;
    int side = board.attackSide;
    if (FighterState* f = fighter(ev.attack->playerId)) setBadge(side, f->id);
    if (ev.attack->guardian) {
      board.hasGuardian = true; board.guardian = *ev.attack->guardian;
      addBoardCard(side, BoardCardState{});
      if (ev.attack->itemModelIds.size() == 1) addBoardCard(side, BoardCardState{});
    }
    for (int id : ev.attack->itemModelIds) addBoardCard(side, makeModelFace(id));
    PanelState& ap = board.panels[side];
    ap.visible = true; ap.isAttack = true; ap.isFiltered = false; ap.attackOverride = ev.attack->atk;
    ap.hasHitRateOverride = true; ap.hitRateOverride = ev.attack->hitRate;
    if (ev.attack->targetPlayerId > 0) {
      if (FighterState* t = fighter(ev.attack->targetPlayerId)) {
        if (t->id == ev.attack->playerId) board.targetSide = side;
        else { setBadge(1 - side, t->id, t->isHidden()); board.targetSide = 1 - side; }
        if (ev.attack->buyingItemModelId > 0) {
          addBoardCard(1 - side, BoardCardState{});
          addBoardCard(1 - side, makeModelFace(ev.attack->buyingItemModelId));
        }
      }
    }
  }
  co_await wait(500);
  co_return;
}

Task Battle::evTarget(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev);
  if (!f) co_return;
  int attackSide = board.attackSide, other = 1 - attackSide;
  if (f->id == board.badgeFighter[attackSide]) {
    board.targetSide = attackSide;
  } else {
    setBadge(other, f->id, f->isHidden());
    board.targetSide = other;
  }
  // Uncover the attack cards if they were hidden by fog.
  if (!(board.badgeFighter[attackSide] >= 0 && board.badgeFighter[other] >= 0)) {
    for (auto& c : board.cards[attackSide]) if (c.cover) c.cover = false;
  }
  if (f->dead || f != self()) playSfx("target-player");
  co_await waitForDefense(f);
  if (f->id == board.badgeFighter[attackSide]) {
    // alone or aimed at self: give a moment to see it
    if (!(board.badgeFighter[other] >= 0)) co_await wait(500);
  }
  co_return;
}

Task Battle::evHit(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev);
  if (!f) co_return;
  int attackSide = board.attackSide, other = 1 - attackSide;
  if (f->id == board.badgeFighter[attackSide]) board.targetSide = attackSide;
  else { setBadge(other, f->id, f->isHidden()); board.targetSide = other; }
  FighterState* sf = self();
  bool isBlind = sf && !sf->dead && sf->hasCurse("fog") && f->isEnemyOf(*sf);
  std::string outcome = (f->hasCurse("darkcloud") && !isBlind) ? "darkcloud" : "hit";
  EffectState e; e.kind = "outcome"; e.word = outcome; addEffect(e, 750); playSfx(outcome);
  co_await wait(750);
  co_await waitForDefense(f);
  co_return;
}

Task Battle::evMiss(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev);
  if (f) {
    int attackSide = board.attackSide, other = 1 - attackSide;
    if (f->id == board.badgeFighter[attackSide]) board.targetSide = attackSide;
    else { setBadge(other, f->id, f->isHidden()); board.targetSide = other; }
  }
  EffectState e; e.kind = "outcome"; e.word = "miss"; addEffect(e, 750); playSfx("miss");
  co_await wait(750);
  co_return;
}

Task Battle::evBounce(const BattleEvent& ev) {
  int side = board.affectedSide();
  EffectState e; e.kind = "word"; e.word = "bounce"; e.side = side; addEffect(e, 1000); playSfx("bounce");
  co_await wait(1000);
  turnAroundBoard();
  co_await wait(750);
  if (FighterState* f = fighter(ev.playerId)) {
    int attackSide = board.attackSide, other = 1 - attackSide;
    if (f->id == board.badgeFighter[attackSide]) board.targetSide = attackSide;
    else { setBadge(other, f->id, f->isHidden()); board.targetSide = other; }
    if (f != self()) playSfx("target-player");
    co_await waitForDefense(f);
  }
  co_return;
}

Task Battle::evReflect() {
  int side = board.affectedSide();
  FighterState* captured = attackerFighter(); // captured before the turnaround
  int attackerId = captured ? captured->id : -1;
  EffectState e; e.kind = "word"; e.word = "reflect"; e.side = side; addEffect(e, 1000); playSfx("reflect");
  co_await wait(1000);
  turnAroundBoard();
  co_await wait(750);
  if (FighterState* attacker = attackerId >= 0 ? fighter(attackerId) : nullptr) {
    int attackSide = board.attackSide, other = 1 - attackSide;
    if (attacker->id == board.badgeFighter[attackSide]) board.targetSide = attackSide;
    else { setBadge(other, attacker->id, attacker->isHidden()); board.targetSide = other; }
    if (attacker->dead || attacker != self()) playSfx("target-player");
    co_await waitForDefense(attacker);
  }
  co_return;
}

Task Battle::evPray(const BattleEvent& ev) {
  {
    EffectState e; e.kind = "word"; e.word = "pray"; e.side = 0; addEffect(e, 1000);
  }
  playSfx("pray");
  co_await wait(1000);
  if (ev.overflowItem) loseOverflow(0, ev.overflowItem, true);
  co_return;
}

Task Battle::evDiscard(const BattleEvent& ev, bool offering) {
  (void)ev;
  co_await wait(500);
  removeRest(board.attackSide, offering);
  co_await wait(1000);
  co_return;
}

Task Battle::evPhenomenon(const BattleEvent& ev) {
  co_await wait(2000);
  playSfx("phenomenon");
  int side = board.attackSide;
  if (board.hasGuardian) {
    auto cards = board.cards[side];
    if (!cards.empty()) cards.erase(cards.begin());
    board.cards[side] = cards;
  }
  addBoardCard(side, makeModelFace(ev.itemModelId));
  board.panels[side].visible = true; board.panels[side].isAttack = true; board.panels[side].attackOverride = 0; board.panels[side].hasHitRateOverride = false;
  co_await wait(2000);
  co_return;
}

Task Battle::evUseDevil(const BattleEvent& ev) {
  if (!ev.item) co_return;
  FighterState* f = fighterForEvent(ev);
  const ItemDef& m = slotModel(*ev.item);
  clearBoard();
  co_await wait(500);
  std::string sound;
  int duration = 0;
  if (m.ability == "dealDamage") {
    if (m.abilityValue == 10) { sound = "devil-to-deal-damage-1"; duration = 750; }
    else if (m.abilityValue == 20) { sound = "devil-to-deal-damage-2"; duration = 1000; }
    else { sound = "devil-to-deal-damage-3"; duration = 1250; }
  } else if (m.ability == "removeSomething") { sound = "devil-to-remove-something"; duration = 1500; }
  else if (m.ability == "boostSomething") { sound = "devil-to-boost-something"; duration = 1500; }
  if (!sound.empty()) playSfx(sound);
  setBadge(1, f ? f->id : -1);
  addBoardCard(1, makeModelFace(m.id));
  if (f && f == self()) {
    for (auto& c : hand) if (c.id == ev.item->id) c.chosen = true;
  }
  co_await wait(duration);
  if (f && f == self()) settleOwnCard(ev.item->id, ev.item->id);
  co_return;
}

Task Battle::evExchange(const BattleEvent& ev) {
  FighterState* f = attackerFighter();
  if (f) {
    EffectState e;
    e.kind = "exchange";
    e.beforeHp = f->hp; e.beforeMp = f->mp; e.beforeCp = f->cp;
    e.afterHp = ev.hp; e.afterMp = ev.mp; e.afterCp = ev.cp;
    addEffect(e, 2500);
    playSfx("exchange");
    co_await wait(500);
    playSfx("exchange");
    co_await wait(500);
    playSfx("exchange");
    co_await wait(1500);
    f->hp = ev.hp; f->mp = ev.mp; f->cp = ev.cp;
  }
  co_return;
}

Task Battle::evSell(const BattleEvent& ev) {
  if (!ev.item) co_return;
  const ItemSlot& slot = *ev.item;
  const ItemDef& m = slotModel(slot);
  int attackSide = board.attackSide, other = 1 - attackSide;
  auto cards = board.cards[attackSide];
  if (!cards.empty()) cards.pop_back();
  board.cards[attackSide] = cards;
  FighterState* affected = affectedFighter();
  FighterState* attacker = attackerFighter();
  bool alone = !(board.badgeFighter[other] >= 0 && board.badgeFighter[other] != board.badgeFighter[attackSide]);
  {
    EffectState e; e.kind = "item"; e.modelId = m.id; e.side = attackSide; e.from = attackSide; e.to = alone ? attackSide : other; e.isAlone = board.hasGuardian;
    addEffect(e, 750 + 1000);
  }
  if (m.price > 0) {
    EffectState e; e.kind = "coins"; e.amount = m.price; e.from = alone ? attackSide : other; e.to = attackSide; e.hasItem = true;
    addEffect(e, 750 + 1000);
  }
  co_await wait(750);
  playSfx("move-cp");
  co_await wait(1000);
  if (affected) changeCp(affected->hp, affected->mp, affected->cp, -m.price, app.data.rules());
  if (attacker) changeCp(attacker->hp, attacker->mp, attacker->cp, m.price, app.data.rules());
  if (ev.overflowItem) loseOverflow(board.affectedSide(), ev.overflowItem);
  if (affected) takeInHand(*affected, slot);
  co_return;
}

Task Battle::evBuy(const BattleEvent& ev) {
  if (!ev.item) co_return;
  int side = board.affectedSide();
  bool alone = !(board.badgeFighter[1 - board.attackSide] >= 0 && board.badgeFighter[1 - board.attackSide] != board.badgeFighter[board.attackSide]);
  if (!alone) {
    board.flashSide = -1;
    clearSide(side);
    addBoardCard(side, BoardCardState{});
  }
  showLoss(side, {*ev.item}, false);
  co_await wait(500);
  co_return;
}

Task Battle::evCanNotBuy(const BattleEvent& ev) {
  if (!ev.item) co_return;
  bool alone = !(board.badgeFighter[1 - board.attackSide] >= 0);
  if (alone) {
    co_await wait(500);
    EffectState e; e.kind = "word"; e.word = "safe"; e.side = board.affectedSide(); addEffect(e, 1000); playSfx("safe");
    co_await wait(1000);
  } else {
    EffectState e; e.kind = "word"; e.word = "poor"; e.side = board.attackSide; addEffect(e, 1000); playSfx("poor");
    co_await wait(1000);
  }
  if (FighterState* f = affectedFighter()) takeInHand(*f, *ev.item);
  co_return;
}

Task Battle::evAnswerOffer(const BattleEvent& ev) {
  if (!ev.item) co_return;
  const ItemSlot& slot = *ev.item;
  int attackSide = board.attackSide, other = 1 - attackSide;
  FighterState* buyer = attackerFighter();
  FighterState* seller = affectedFighter();
  board.hasGuardian = false; board.guardian.clear();
  board.cards[attackSide].clear();
  co_await wait(500);
  {
    EffectState e; e.kind = "purchase"; e.isBought = ev.bought; e.side = attackSide; addEffect(e, ev.bought ? 500 : 1500);
    playSfx("buy");
  }
  co_await wait(ev.bought ? 500 : 1500);
  if (ev.bought) {
    const ItemDef& m = slotModel(slot);
    board.cards[other].clear();
    {
      EffectState e; e.kind = "item"; e.modelId = m.id; e.from = other; e.to = attackSide; e.side = other; addEffect(e, 1750);
      EffectState c; c.kind = "coins"; c.amount = m.price; c.from = attackSide; c.to = other; c.hasItem = true; addEffect(c, 1750);
    }
    co_await wait(750); playSfx("move-cp"); co_await wait(1000);
    if (buyer) changeCp(buyer->hp, buyer->mp, buyer->cp, -m.price, app.data.rules());
    if (seller) changeCp(seller->hp, seller->mp, seller->cp, m.price, app.data.rules());
    if (ev.overflowItem) loseOverflow(attackSide, ev.overflowItem);
  }
  FighterState* taker = ev.bought ? buyer : seller;
  if (taker) takeInHand(*taker, slot);
  co_return;
}

Task Battle::evAddItem(const BattleEvent& ev) {
  if (!ev.item) co_return;
  int attackSide = board.attackSide;
  co_await wait(500);
  board.hasGuardian = false; board.guardian.clear();
  board.cards[attackSide].clear();
  playSfx("add-item");
  {
    EffectState e; e.kind = "item"; e.modelId = slotModel(*ev.item).id; e.side = attackSide; e.from = 0; e.to = 0; e.isAlone = true;
    addEffect(e, 750 + 1000);
  }
  co_await wait(1750);
  if (ev.overflowItem) loseOverflow(attackSide, ev.overflowItem);
  if (FighterState* f = attackerFighter()) takeInHand(*f, *ev.item);
  co_return;
}

Task Battle::evDamage(const BattleEvent& ev, bool dark) {
  FighterState* f = fighterForEvent(ev);
  int side = f ? sideOf(f) : board.affectedSide();
  if (side < 0) side = board.affectedSide();
  if (dark) {
    int amount = f ? f->hp : ev.damage;
    EffectState e; e.kind = "damage"; e.amount = amount; e.dark = true; e.side = side; addEffect(e, 1750); playSfx("deal-dark-damage");
    co_await wait(1750);
    if (f) f->hp = 0;
  } else {
    EffectState e; e.kind = "damage"; e.amount = ev.damage; e.dark = false; e.side = side; addEffect(e, 1000); playSfx("deal-damage");
    co_await wait(1000);
    if (f) changeHp(f->hp, -ev.damage, app.data.rules());
  }
  co_return;
}

Task Battle::evBoost(const BattleEvent& ev, const std::string& stat) {
  FighterState* f = fighterForEvent(ev);
  if (!f) co_return;
  int amount = stat == "hp" ? ev.hp : ev.mp;
  int side = sideOf(f); if (side < 0) side = board.affectedSide();
  EffectState e; e.kind = "stat"; e.stat = stat; e.amount = amount; e.side = side; addEffect(e, 1000);
  playSfx(stat == "hp" ? "boost-hp" : "boost-mp");
  co_await wait(1000);
  if (stat == "hp") changeHp(f->hp, amount, app.data.rules());
  else changeMp(f->hp, f->mp, amount, app.data.rules());
  co_return;
}

Task Battle::evBoostCp(const BattleEvent& ev) {
  FighterState* f = affectedFighter(); if (!f) co_return;
  int side = sideOf(f); if (side < 0) side = board.affectedSide();
  EffectState e; e.kind = "stat"; e.stat = "cp"; e.amount = ev.cp; e.side = side; addEffect(e, 1000);
  playSfx("boost-cp");
  co_await wait(1000);
  changeCp(f->hp, f->mp, f->cp, ev.cp, app.data.rules());
  co_return;
}

Task Battle::evBoostEverybodyCp(const BattleEvent& ev) {
  playSfx("boost-cp");
  co_await wait(1000);
  for (auto* f : alive()) changeCp(f->hp, f->mp, f->cp, ev.cp, app.data.rules());
  co_return;
}

Task Battle::evCollectCp(const BattleEvent& ev) {
  int sum = 0;
  for (auto* f : alive()) { sum += f->cp; f->cp = 0; }
  if (FighterState* f = fighter(ev.playerId)) changeCp(f->hp, f->mp, f->cp, sum, app.data.rules());
  co_return;
}

Task Battle::evTakeCp(const BattleEvent& ev) {
  int attackSide = board.attackSide, other = 1 - attackSide;
  {
    EffectState e; e.kind = "coins"; e.amount = ev.cp; e.from = other; e.to = attackSide; e.hasItem = false;
    addEffect(e, 750 + 1000);
  }
  co_await wait(750);
  playSfx("move-cp");
  co_await wait(1000);
  if (FighterState* affected = affectedFighter()) changeCp(affected->hp, affected->mp, affected->cp, -ev.cp, app.data.rules());
  if (FighterState* attacker = attackerFighter()) changeCp(attacker->hp, attacker->mp, attacker->cp, ev.cp, app.data.rules());
  co_return;
}

Task Battle::evAddCurse(const BattleEvent& ev) {
  if (!ev.curse) co_return;
  FighterState* f = affectedFighter(); if (!f) co_return;
  int side = sideOf(f); if (side < 0) side = board.affectedSide();
  EffectState e; e.kind = "curse"; e.curse = *ev.curse; e.side = side; addEffect(e, 1750);
  playSfx("add-curse");
  co_await wait(1750);
  f->addCurse(*ev.curse, app.data.rules());
  if (*ev.curse == "fog" && f == self() && !f->dead) setFogNow(true);
  co_return;
}

Task Battle::evCurseEverybody(const BattleEvent& ev) {
  if (!ev.curse) co_return;
  for (auto* f : alive()) f->addCurse(*ev.curse, app.data.rules());
  if (*ev.curse == "fog" && self() && !self()->dead) setFogNow(true);
  co_return;
}

Task Battle::evDisease(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev); if (!f) co_return;
  int side = sideOf(f);
  if (side < 0) {
    clearBoard();
    co_await wait(500);
    side = 0;
    setBadge(side, f->id);
  } else {
    if (side == board.affectedSide()) board.flashSide = -1;
    clearSide(side);
  }
  EffectState e; e.kind = "disease"; e.curse = ev.curse ? *ev.curse : f->disease(app.data.rules()); e.side = side; addEffect(e, 750);
  playSfx("disease");
  co_await wait(750);
  co_return;
}

Task Battle::evWorsenDisease(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev); if (!f) co_return;
  int side = sideOf(f); if (side < 0) side = board.affectedSide();
  std::string before = f->disease(app.data.rules());
  std::string after = ev.curse ? *ev.curse : "";
  EffectState e; e.kind = "disease-worse"; e.curse = after; e.curse2 = before; e.side = side; addEffect(e, 750 + 500 + 750);
  if (!ev.natural) co_await wait(500);
  playSfx("upgrade-disease");
  co_await wait(750 + 500 + 750);
  if (!after.empty()) f->addCurse(after, app.data.rules());
  co_return;
}

Task Battle::evHeaven(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev); if (!f) co_return;
  int side = sideOf(f); if (side < 0) side = board.affectedSide();
  EffectState e; e.kind = "heaven"; e.curse = ev.curse ? *ev.curse : "heaven"; e.side = side; addEffect(e, 1500);
  if (!ev.natural) co_await wait(500);
  playSfx("upgrade-heaven");
  co_await wait(1500);
  // The heaven curse itself is changed by the server's lethal damage event;
  // this effect only plays the animation (director.ts upgradeHeaven).
  co_return;
}

Task Battle::evRemoveCurses(const BattleEvent& ev) {
  FighterState* f = affectedFighter(); if (!f) co_return;
  int side = sideOf(f); if (side < 0) side = board.affectedSide();
  if (!ev.curses.empty()) {
    EffectState e; e.kind = "curses-removed"; e.side = side;
    for (int i = 0; i < (int)ev.curses.size(); i++) e.models.push_back(i);
    addEffect(e, 500 + 500 + 750);
    playSfx("remove-curses");
    co_await wait(500 * (int)ev.curses.size() + 750);
  }
  bool hadDream = f->hasCurse("dream");
  bool hadFog = f->hasCurse("fog");
  for (auto& c : ev.curses) f->removeCurse(c);
  if (f == self()) {
    if (hadFog) setFogNow(false);
    if (hadDream) {
      for (auto& c : hand) if (c.fakeModelId) { c.waking = true; c.wakeSince = now(); c.fakeModelId = 0; }
    }
  }
  co_return;
}

Task Battle::evConfuseEverybody() {
  for (auto* f : alive()) f->confusion += app.data.rules().confusionTurns;
  co_return;
}

Task Battle::evSetGuardian(const BattleEvent& ev) {
  if (!ev.guardian) co_return;
  FighterState* f = affectedFighter();
  int side = f ? sideOf(f) : -1; if (side < 0) side = board.affectedSide();
  EffectState e; e.kind = "guardian"; e.word = "arrives"; e.curse = *ev.guardian; e.side = side; addEffect(e, 2500);
  playSfx("set-guardian");
  co_await wait(2500);
  if (f) { f->guardian = *ev.guardian; f->hasGuardian = true; }
  co_return;
}

Task Battle::evSetGuardianEverybody(const BattleEvent& ev) {
  auto a = alive();
  for (size_t i = 0; i < a.size() && i < ev.guardians.size(); i++) { a[i]->guardian = ev.guardians[i]; a[i]->hasGuardian = true; }
  co_await wait(500);
  co_return;
}

Task Battle::evRemoveGuardian(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev); if (!f) co_return;
  int side = sideOf(f); if (side < 0) side = board.affectedSide();
  if (!f->isHidden() && !f->guardian.empty()) {
    EffectState e; e.kind = "guardian"; e.word = "leaves"; e.curse = f->guardian; e.side = side; addEffect(e, 1250);
    playSfx("remove-guardian");
    co_await wait(1250);
  }
  f->guardian.clear(); f->hasGuardian = false;
  co_return;
}

Task Battle::evRemoveItems(const BattleEvent& ev, bool used) {
  int side = affectedFighter() ? sideOf(affectedFighter()) : board.affectedSide();
  if (side < 0) side = board.affectedSide();
  board.flashSide = -1;
  clearSide(side);
  if (used) addBoardCard(side, BoardCardState{});
  co_await wait(500);
  if (used) {
    for (auto& slot : ev.items) {
      playSfx("show-removed-item");
      addBoardCard(side, makeFace(slot));
      co_await wait(500);
    }
  } else {
    std::vector<ItemSlot> slots;
    for (auto& slot : ev.items) slots.push_back(slot);
    showLoss(side, slots, false);
    co_await wait(500);
  }
  co_await wait(500);
  EffectState e; e.kind = "removal"; e.side = side;
  if (used) e.models.push_back(0);
  for (auto& c : board.cards[side]) e.models.push_back(c.modelId);
  addEffect(e, 1000);
  playSfx("remove-items");
  board.cards[side].clear();
  co_await wait(1000);
  co_return;
}

Task Battle::evRemoveSomething(const BattleEvent& ev) {
  int side = 1 - board.attackSide;
  showLoss(side, ev.items, false);
  co_await wait(500);
  removeRest(side, false);
  co_await wait(1000);
  co_return;
}

Task Battle::evRedraw() {
  int side = board.affectedSide();
  EffectState e; e.kind = "redraw"; e.side = side; addEffect(e, 1500); playSfx("redraw");
  co_await wait(1500);
  co_return;
}

Task Battle::evReplaceItems(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev);
  if (!f) co_return;
  if (f == self()) {
    // Every occupied place (used ones too) is replaced in order; occupied
    // places beyond the new slots become empty (hand.replace).
    int idx = 0;
    for (auto& c : hand) {
      if (!c.modelId) continue;
      if (idx < (int)ev.items.size()) {
        const ItemSlot& s = ev.items[idx++];
        c.id = s.id; c.modelId = s.modelId > 0 ? s.modelId : 0; c.fakeModelId = s.fakeModelId; c.used = s.used;
        c.cover = false;
      } else {
        c.id = 0; c.modelId = 0; c.fakeModelId = 0; c.used = false; c.cover = false; c.chosen = false;
      }
    }
    arrangeHand();
  }
  co_await wait(500);
  co_return;
}

Task Battle::evSelfCurse(const BattleEvent& ev) {
  playSfx("self-curse");
  int side = board.affectedSide();
  if (ev.index >= 0 && ev.index < (int)board.cards[side].size()) {
    board.cards[side][ev.index].glowStart = now(); board.cards[side][ev.index].glowType = 2;
  }
  co_await wait(1000);
  co_return;
}

Task Battle::evCounterAttack(const BattleEvent& ev) {
  playSfx("counter-attack");
  int side = board.affectedSide();
  if (ev.index >= 0 && ev.index < (int)board.cards[side].size()) {
    board.cards[side][ev.index].glowStart = now(); board.cards[side][ev.index].glowType = 2;
  }
  co_await wait(1000);
  co_return;
}

Task Battle::evRevive(const BattleEvent& ev) {
  if (!ev.item) co_return;
  FighterState* f = fighterForEvent(ev); if (!f) co_return;
  int side = sideOf(f); if (side < 0) side = board.attackSide;
  if (side == board.attackSide) { board.hasGuardian = false; board.guardian.clear(); }
  else board.flashSide = -1;
  clearSide(side);
  co_await wait(500);
  playSfx("revive");
  addBoardCard(side, makeFace(*ev.item));
  co_await wait(500);
  if (slotIsDream(*ev.item)) { playSfx("dream"); wakeCard(side, *ev.item); co_await wait(750); }
  co_await wait(500);
  if (f == self()) settleOwnCard(ev.item->id, 0);
  co_return;
}

Task Battle::evDie(const BattleEvent& ev) {
  FighterState* f = fighterForEvent(ev); if (!f) co_return;
  int side = sideOf(f);
  if (f->isHidden()) {
    f->fog = "clear";
    if (side >= 0) for (auto& c : board.cards[side]) c.cover = false;
  }
  if (side < 0) side = board.affectedSide();
  EffectState e; e.kind = "death"; e.side = side; addEffect(e, 3000); playSfx("die");
  co_await wait(3000);
  f->die();
  if (f == self()) {
    arrangeHand();
    if (fogOn) setFogNow(false);
  }
  co_return;
}

Task Battle::evEndGame(const BattleEvent& ev) {
  (void)ev;
  clearBoard();
  for (auto* f : alive()) f->confusion = 0;
  if (fogOn) { setFogNow(false); co_await wait(500); }
  else co_await wait(500);
  auto w = winners();
  playSfx(alive().empty() ? "draw-game" : "win-game");
  isOver = true;
  board.ending = true;
  board.winners.clear();
  for (auto* f : w) board.winners.push_back(f->id);
  phase = BattlePhase::None;
  hasTrade = false;
  co_return;
}

Task Battle::evAttractDanger(const BattleEvent& ev) {
  if (!ev.item) co_return;
  FighterState* f = fighterForEvent(ev); if (!f) co_return;
  playSfx("attract-danger");
  int attackSide = board.attackSide, other = 1 - attackSide;
  if (f->id == board.badgeFighter[attackSide]) board.targetSide = attackSide;
  else { setBadge(other, f->id, f->isHidden()); board.targetSide = other; }
  int side = board.affectedSide();
  if (board.hasGuardian) {
    auto cards = board.cards[side];
    if (!cards.empty()) cards.erase(cards.begin());
    board.cards[side] = cards;
  }
  addBoardCard(side, makeFace(*ev.item));
  co_await wait(500);
  co_await wait(500);
  if (f == self()) settleOwnCard(ev.item->id, 0);
  co_return;
}

Task Battle::evSync(const BattleEvent& ev) {
  if (ev.data.is_object() && ev.data.contains("player") && ev.data["player"].is_object()) {
    PlayerStatus p = decodePlayerStatus(ev.data["player"]);
    if (FighterState* f = fighter(p.id)) {
      f->hp = p.hp; f->mp = p.mp; f->cp = p.cp; f->curses = p.curses; f->dead = p.dead;
      f->guardian = p.guardian ? *p.guardian : ""; f->hasGuardian = p.guardian.has_value();
    }
  }
  co_await wait(250);
  co_return;
}

Task Battle::evJoin(const BattleEvent& ev) {
  if (ev.data.is_object() && ev.data.contains("player") && ev.data["player"].is_object()) {
    PlayerStatus p = decodePlayerStatus(ev.data["player"]);
    if (!fighter(p.id)) {
      FighterState nf;
      nf.id = p.id;
      if (p.userId) { nf.hasUserId = true; nf.userId = *p.userId; }
      nf.name = p.name; if (p.alias) { nf.hasAlias = true; nf.alias = *p.alias; }
      nf.team = p.team; nf.isBot = p.isBot; nf.isSelf = viewerFighterId >= 0 ? nf.id == viewerFighterId : (nf.hasUserId && nf.userId == selfUserId);
      nf.hp = p.hp; nf.mp = p.mp; nf.cp = p.cp; nf.curses = p.curses; nf.dead = p.dead;
      nf.guardian = p.guardian ? *p.guardian : ""; nf.hasGuardian = p.guardian.has_value();
      nf.joining = true;
      fighters.push_back(nf);
    }
  }
  playSfx("make-entry");
  co_await wait(500);
  for (auto& f : fighters) f.joining = false;
  co_return;
}

Task Battle::evSetHpEverybody(const BattleEvent& ev) {
  for (auto* f : alive()) f->hp = ev.hp;
  co_await wait(250);
  co_return;
}


} // namespace gf
