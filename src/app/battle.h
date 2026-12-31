#pragma once
#include <coroutine>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "game/catalog.h"
#include "game/model.h"
#include "game/modruntime.h"
#include "util.h"

namespace gf {

class App;

// A tiny coroutine used by the battle director (ported from the browser client).
struct Task {
  struct promise_type {
    std::coroutine_handle<> continuation;
    Task get_return_object();
    std::suspend_always initial_suspend() { return {}; }
    struct FinalAwaiter {
      bool await_ready() noexcept { return false; }
      std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) noexcept {
        auto cont = h.promise().continuation;
        return cont ? cont : std::noop_coroutine();
      }
      void await_resume() noexcept {}
    };
    FinalAwaiter final_suspend() noexcept { return {}; }
    void return_void() {}
    void unhandled_exception();
  };
  std::coroutine_handle<promise_type> h{};
  Task(std::coroutine_handle<promise_type> handle) : h(handle) {}
  Task(Task&& o) noexcept : h(o.h) { o.h = nullptr; }
  Task(const Task&) = delete;
  Task& operator=(Task&& o) noexcept {
    if (this != &o) {
      if (h) h.destroy();
      h = o.h;
      o.h = nullptr;
    }
    return *this;
  }
  Task& operator=(const Task&) = delete;
  // Sole ownership: destroying the Task destroys the coroutine frame. Without
  // this every completed event coroutine (and every restarted playback loop)
  // leaked its frame for the life of the process.
  ~Task() { if (h) h.destroy(); }
  struct Awaiter {
    std::coroutine_handle<promise_type> h;
    bool await_ready() const noexcept { return !h || h.done(); }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> parent) noexcept {
      h.promise().continuation = parent;
      return h;
    }
    void await_resume() noexcept {}
  };
  Awaiter operator co_await() const noexcept { return Awaiter{h}; }
};

struct WaitAwaiter {
  struct Battle* battle;
  int ms;
  bool await_ready() const;
  void await_suspend(std::coroutine_handle<> h);
  void await_resume() {}
};

struct FighterState {
  int id = 0;
  std::string userId;
  bool hasUserId = false;
  std::string name;
  std::string alias;
  bool hasAlias = false;
  int team = 0;
  bool isBot = false;
  int hp = 0, mp = 0, cp = 0;
  bool dead = false;
  std::vector<std::string> curses;
  std::string guardian;
  bool hasGuardian = false;
  int confusion = 0;
  std::string fog = "clear"; // clear | closing | closed | opening
  double fogSince = 0;
  bool isSelf = false;
  bool joining = false;

  std::string shownName() const { return hasAlias ? alias : name; }
  bool hasCurse(const std::string& c) const;
  bool isHidden() const { return fog != "clear"; }
  bool isEnemyOf(const FighterState& other) const { return (team == 0 && id != other.id) || (team != other.team); }
  std::string disease(const Rules& rules) const;
  void addCurse(const std::string& c, const Rules& rules);
  void removeCurse(const std::string& c);
  void die() { dead = true; confusion = 0; }
};

enum class BattlePhase { None, Attack, Defense, Purchase };

struct HandCardState {
  int key = 0;
  int id = 0;        // server card id; 0 for an empty place
  int modelId = 0;   // 0 = empty place
  int fakeModelId = 0;
  bool used = false;
  bool chosen = false;
  bool cover = false; // gift cover still closed
  double coverSince = 0;
  bool opening = false;
  bool waking = false;
  double wakeSince = 0;
  int place = 0;     // position among non-used cards (or from end for used)
  int entryFrom = -1;
  double enteredAt = 0;
  double chosenAt = 0;
  int animFromCell = -1;
  double animStart = 0;
};

struct BoardCardState {
  int key = 0;
  int modelId = 0;
  bool hasFace = false;
  bool disguised = false;
  bool cover = false;
  double coverSince = 0;
  int showDamage = -1; // -1 = none, else damage number shown on the face
  bool showAttackDamage = false;
  int hitRateOverride = -1;
  int mpBoost = 0;
  int cpTaken = 0;
  std::string counterCurse;
  double glowStart = 0;
  int glowType = 0; // 1 damage, 2 pulse
  double addedAt = 0;
  double fadingStart = 0;
  int fadingModelId = 0;
  bool fading = false;
};

struct EffectState {
  int key = 0;
  std::string kind;
  double start = 0;
  double duration = 0;
  int amount = 0;
  int side = 0;
  bool dark = false;
  std::string word;
  std::string stat;
  int modelId = 0;
  std::vector<int> models;
  bool isOffering = false;
  bool isBought = false;
  bool isOpen = false;
  bool hasItem = false;
  bool isAlone = false;
  int from = 0, to = 0;
  std::string curse;
  std::string curse2;
  double updatedAt = 0;
  int beforeHp = 0, beforeMp = 0, beforeCp = 0;
  int afterHp = 0, afterMp = 0, afterCp = 0;
  std::shared_ptr<ModVNode> modNode; // streamed mod event picture (kind "modevent")
};

struct PanelState {
  bool visible = false;
  bool isAttack = true;
  bool isFiltered = false;
  int attackOverride = 0;
  bool hasHitRateOverride = false;
  int hitRateOverride = 0;
};

struct BoardState {
  int attackSide = 0; // 0 left, 1 right
  bool reversed = false;
  int badgeFighter[2] = {-1, -1};
  int badgeCover[2] = {0, 0}; // 0 clear, 1 closed, 2 opening
  double badgeCoverSince[2] = {0, 0};
  std::vector<BoardCardState> cards[2];
  bool hasGuardian = false;
  std::string guardian;
  int targetSide = -1;
  int flashSide = -1;
  std::string banner; // "", "opening", "apocalypse"
  double bannerSince = 0;
  bool ending = false;
  std::vector<int> winners;
  PanelState panels[2];
  int pendingTarget = -1; // fighter id aimed at while choosing

  int attackSideIndex() const { return attackSide; }
  int targetSideIndex() const { return 1 - attackSide; }
  int affectedSide() const { return badgeFighter[targetSideIndex()] >= 0 ? targetSideIndex() : attackSide; }
};

struct TimerEntry {
  uint64_t due = 0;
  std::coroutine_handle<> handle;
  uint64_t generation = 0;
};

class Battle {
  friend struct WaitAwaiter;
 public:
  // viewerFighterId >= 0 (replay "watch as" a specific player, web
  // Replay.viewer) makes that fighter the self instead of selfUserId.
  Battle(App& app, const GameState& game, const std::string& selfUserId, const std::string& modeKey,
         int viewerFighterId = -1);
  ~Battle();

  void receive(const GameState& game);
  void tick(uint64_t nowMs);
  void close();

  // Commands from the player.
  bool canChoose(const HandCardState& card) const;
  std::vector<const ItemDef*> chosenModels() const;
  std::vector<const ItemDef*> boardModels(int side) const;
  // Attack-side models with a leading callPhenomenon trigger stripped: the
  // trigger card does not count once the phenomenon card is on the board.
  std::vector<const ItemDef*> defenseItems() const;
  HandCardState* findCardByKey(int key);
  const HandCardState* findCardByKey(int key) const;
  void toggleCard(int handKey);
  void aimAt(int fighterId);
  void submit();
  void answerOffer(bool bought);
  void changeExchange(const std::string& stat, int amount);
  const std::string& currentAttackAlert() const { return alert_; }
  double alertUntil() const { return alertUntil_; }

  // State used by the view.
  App& app;
  std::vector<FighterState> fighters;
  BoardState board;
  std::vector<HandCardState> hand;
  bool hasTrade = false;
  HandCardState tradeCard;
  std::vector<EffectState> effects;
  BattlePhase phase = BattlePhase::None;
  std::vector<int> chosenKeys; // hand card keys
  int aimFighter = -1;
  bool hasExchange = false;
  int exchangeHp = 0, exchangeMp = 0, exchangeCp = 0;
  int attackOverride = 0; // atkBy2xMP etc.
  int incomingAttackValue = 0;
  int incomingHitRate = 0;
  bool incomingHasAttack = false;
  std::vector<const ItemDef*> incomingItems;
  bool hasStarted = false;
  int doomCount = 0;
  int doomLimit = -1; // -1 = none
  bool isOver = false;
  bool fogOn = false;
  bool darknessOn = false;
  double fogSince = 0;
  std::string fogState = "off"; // off | appearing | on | fading
  bool paused = false;
  int rosterTable = 0; // 0 stats, 1 miracles

  std::string selfUserId;
  int viewerFighterId = -1; // replay viewer override; -1 = use selfUserId
  int modeIndex = 0; // 0 training, 1 private, 2 duel
  std::string modeKey;
  GameState lastReceived;
  int lastUpdateCount = 0;
  bool isPlaying() const { return isPlaying_; }
  bool canAbandon() const;
  FighterState* self();
  const FighterState* self() const;
  FighterState* fighter(int id);
  const FighterState* fighterById(int id) const;
  FighterState* fighterForEvent(const BattleEvent& ev);
  FighterState* affectedFighter();
  FighterState* attackerFighter();
  int sideOf(const FighterState* f) const;
  void setFogNow(bool on);
  void showLoss(int side, const std::vector<ItemSlot>& slots, bool leavesPlace);
  void loseOverflow(int side, const std::optional<ItemSlot>& slot, bool leavesPlace = false);
  void takeInHand(FighterState& f, const ItemSlot& slot);
  void removeRest(int side, bool offering);
  void turnAroundBoard();
  void wakeCard(int side, const ItemSlot& slot);
  void addHandEmpty();
  void pushHandCard(const ItemSlot& slot);
  // animate=false places cards instantly (used at turn boundaries so the
  // hand does not reshuffle/slide right before your turn or after submit).
  void arrangeHand(bool keepOrder = false, bool animate = true);
  void settleChosen(int commandCardId);
  void settleOwnCard(int slotId, int commandCardId);
  const ItemDef& slotModel(const ItemSlot& slot) const;
  const ItemDef& model(int id) const;
  void addBoardCard(int side, const BoardCardState& card);
  void setBadge(int side, int fighterId, bool covered = false);
  void clearBoard();
  void clearSide(int side);
  BoardCardState makeFace(const ItemSlot& slot, const std::string& kind = "");
  BoardCardState makeModelFace(int modelId, const std::string& kind = "");
  void addEffect(EffectState e, int duration);
  EffectState* effectByKey(int key);
  void removeEffect(int key);
  std::vector<FighterState*> alive();
  bool areEnemies(const FighterState& a, const FighterState& b) const { return a.isEnemyOf(b); }
  std::vector<FighterState*> enemiesOf(FighterState& f);
  std::vector<FighterState*> winners();

  // Internal playback entry points (called by the director).
  void startPlayback();
  void scheduleWait(int ms, std::coroutine_handle<> h);
  int paced(int ms) const;
  void emitEffect(const EffectState& e);
  void playSfx(const std::string& name);
  void updatePanels();
  void startTurn();
  void withdrawCommand();
  void loadGame(const GameState& game, bool initial);
  void applyTruth(const GameState& game);
  double now() const;
  void beginTurnIfIdle();
  void finishPlayback();

  // Director event handlers (implemented in battle.cpp).
  Task playEvent(const BattleEvent& ev);
  Task dispatchPlayEvent(const BattleEvent& ev);
  Task evStartGame(const BattleEvent& ev);
  Task evGift(const BattleEvent& ev);
  Task evNextTurn(const BattleEvent& ev);
  Task evAttack(const BattleEvent& ev);
  Task evDefend(const BattleEvent& ev);
  Task evAttackByGuardian(const BattleEvent& ev);
  Task evAttackDyingly(const BattleEvent& ev);
  Task evNextAttack(const BattleEvent& ev);
  Task evTarget(const BattleEvent& ev);
  Task evHit(const BattleEvent& ev);
  Task evMiss(const BattleEvent& ev);
  Task evBounce(const BattleEvent& ev);
  Task evReflect();
  Task evPray(const BattleEvent& ev);
  Task evDiscard(const BattleEvent& ev, bool offering);
  Task evPhenomenon(const BattleEvent& ev);
  Task evUseDevil(const BattleEvent& ev);
  Task evExchange(const BattleEvent& ev);
  Task evSell(const BattleEvent& ev);
  Task evBuy(const BattleEvent& ev);
  Task evCanNotBuy(const BattleEvent& ev);
  Task evAnswerOffer(const BattleEvent& ev);
  Task evAddItem(const BattleEvent& ev);
  Task evDamage(const BattleEvent& ev, bool dark);
  Task evBoost(const BattleEvent& ev, const std::string& stat);
  Task evBoostCp(const BattleEvent& ev);
  Task evBoostEverybodyCp(const BattleEvent& ev);
  Task evCollectCp(const BattleEvent& ev);
  Task evTakeCp(const BattleEvent& ev);
  Task evAddCurse(const BattleEvent& ev);
  Task evCurseEverybody(const BattleEvent& ev);
  Task evDisease(const BattleEvent& ev);
  Task evWorsenDisease(const BattleEvent& ev);
  Task evHeaven(const BattleEvent& ev);
  Task evRemoveCurses(const BattleEvent& ev);
  Task evConfuseEverybody();
  Task evSetGuardian(const BattleEvent& ev);
  Task evSetGuardianEverybody(const BattleEvent& ev);
  Task evRemoveGuardian(const BattleEvent& ev);
  Task evRemoveItems(const BattleEvent& ev, bool used);
  Task evRemoveSomething(const BattleEvent& ev);
  Task evRedraw();
  Task evReplaceItems(const BattleEvent& ev);
  Task evSelfCurse(const BattleEvent& ev);
  Task evCounterAttack(const BattleEvent& ev);
  Task evRevive(const BattleEvent& ev);
  Task evDie(const BattleEvent& ev);
  Task evEndGame(const BattleEvent& ev);
  Task evAttractDanger(const BattleEvent& ev);
  Task evSync(const BattleEvent& ev);
  Task evJoin(const BattleEvent& ev);
  Task evSetHpEverybody(const BattleEvent& ev);

  WaitAwaiter wait(int ms) { return WaitAwaiter{this, ms}; }
  Task& playbackTask() { return *playbackTask_; }

 private:
  Task playLoop();
  Task waitForDefense(FighterState* f);
  void keepOnly(const std::vector<int>& kept);
  bool fits(const std::vector<int>& kept, const HandCardState& card);
  const ItemDef* shownModel(const HandCardState& card) const;
  void startTimer(std::coroutine_handle<> h, uint64_t due);
  void pruneTimers();
  void buildInitialState(const GameState& game);
  void syncHandFromSnapshot(const GameState& game);
  void finishCardAction();
  void addHandCardFromSlot(const ItemSlot& slot);
  void removeHandCard(int cardId);
  int findHandCardById(int id) const;
  int effectKeySeq = 1;
  int cardKeySeq = 1;
  bool slotIsDream(const ItemSlot& slot) const { return slot.fakeModelId != 0; }
  std::vector<EffectState>::iterator findEffect(int key);
  void reconcileFromGame(const GameState& game);
  void loadBoardFromGame(const GameState& game);
  std::optional<AttackCommand> serverAttack;
  int attackTurnPlayerId = 0;

  std::deque<GameState> queue_;
  bool isPlaying_ = false;
  bool closed_ = false;
  uint64_t generation_ = 1;
  std::unique_ptr<Task> playbackTask_;
  std::vector<TimerEntry> timers_;
  std::string alert_;
  double alertUntil_ = 0;
};

} // namespace gf
