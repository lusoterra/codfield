#pragma once
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "platform.h"

namespace gf {

struct ItemDef {
  int id = 0; // 1-based model id
  std::string key; // "category/imageName" for original cards, "<mod>/<card>" for added ones
  std::string name;
  std::string imageName;
  std::string category; // base category (rules)
  std::string group;    // shown category, for categories added by mods
  std::string element;  // empty = none
  int atk = 0;
  bool isPlusAtk = false;
  int hitRate = 0;
  int def = 0;
  std::string ability;
  bool passive = false; // added ability works passively from hand, not a playable command
  int abilityValue = 0;
  std::string curse;
  std::string guardian;
  int price = 0;
  int cost = 0;
  int giftRate = 0;
  int appearanceRate = 0;
  int guardianAttackRate = 0;
  bool targeted = false;
  bool disabled = false;
  std::vector<std::string> modes;
  std::vector<std::string> combinesWith;
  std::vector<std::string> defendsAgainst;

  const std::string& shownCategory() const { return group.empty() ? category : group; }
  bool isWeapon() const { return category == "weapons"; }
  bool isArmor() const { return category == "armor"; }
  bool isMiracle() const { return category == "miracles"; }
  bool isSundry() const { return category == "sundries"; }
  bool isTrade() const { return category == "trade"; }
  bool isDevil() const { return category == "devils"; }
  bool isGuardianCard() const { return category == "guardians"; }
  bool isPhenomenon() const { return category == "phenomena"; }
};

struct ItemSlot {
  int id = 0;
  int modelId = 0;     // negative for a card hidden from the viewer
  int fakeModelId = 0; // dream disguise
  bool used = false;
};

struct PlayerStatus {
  int id = 0;
  std::optional<std::string> userId;
  std::string name;
  std::optional<std::string> alias;
  int team = 0;
  bool isBot = false;
  int hp = 0, mp = 0, cp = 0;
  std::vector<std::string> curses;
  std::optional<std::string> guardian;
  int confusionCount = 0;
  bool dead = false;
  std::vector<ItemSlot> items;
  int rating = 0, ratingGain = 0;

  bool hasCurse(const std::string& c) const {
    for (auto& x : curses) if (x == c) return true;
    return false;
  }
};

struct AttackCommand {
  int playerId = 0;
  std::optional<std::string> guardian;
  std::vector<int> itemModelIds;
  int atk = 0, hitRate = 0, mp = 0, cp = 0;
  int targetPlayerId = 0;
  bool reversed = false;
  int buyingItemModelId = 0;
};

struct BattleEvent {
  std::string action;
  ojson data; // every wire field
  int playerId = 0;
  std::optional<AttackCommand> attack;
  int damage = 0;
  int hp = 0, mp = 0, cp = 0;
  std::optional<std::string> curse;
  std::vector<std::string> curses;
  std::optional<std::string> guardian;
  std::vector<std::string> guardians;
  int itemModelId = 0;
  std::optional<ItemSlot> item;
  std::vector<ItemSlot> items;
  std::optional<ItemSlot> overflowItem;
  int index = 0;
  bool bought = false;
  bool natural = false;
};

struct GameState {
  std::vector<PlayerStatus> players;
  int gf = 0;
  std::optional<int> tiebreakGF;
  int attackTurnPlayerId = 0;
  std::optional<AttackCommand> attack;
  bool isOver = false;
  std::vector<BattleEvent> events;
  int updateCount = 0;
  std::string updatedAt;
};

struct RoomUser {
  std::string id, name;
  bool away = false;
};

struct RoomPlayer {
  std::string userId;
  int team = 0;
};

struct RoomState {
  std::vector<RoomUser> users;
  bool isLocked = false;
  std::vector<RoomPlayer> entries;
  std::optional<int> tiebreakGF;
  std::optional<GameState> game;
  std::optional<bool> teamsShuffled;
};

struct Patch {
  std::string key;
  ojson fields;
};

struct Rules {
  int startingHp = 40, startingMp = 10, startingCp = 20;
  int maxHp = 99, maxMp = 99, maxCp = 99;
  int initialItems = 9, maxItems = 18;
  int minPlayers = 2, maxPlayers = 9, maxTeams = 4;
  int turnSeconds = 60;
  int animationPercent = 100;
  int maxChatLength = 50;
  int confusionTurns = 3;
  int guardianLeavePercent = 10;
  int guardianActionPercent = 25;
  int diseaseWorsenPercent = 5;
  int devilPercent = 25;
  int tearHealPercent = 50;
  int broomItems = 3;
  int soapMiracles = 2;
  int tricksterItems = 2;
  int mpAttackMultiplier = 2;
  int doubleAttackStrikes = 2;
  int counterMultiplier = 2;
  int dyingAttack = 30;
  int dyingHitRate = 75;
  std::vector<int> tiebreakValues{1, 50, 75, 100, 150};
  struct Disease { std::string id; int damage = 0; };
  std::vector<Disease> diseases{{"cold", 1}, {"fever", 2}, {"hell", 5}, {"heaven", -5}};
};

struct RoomSetup {
  std::vector<std::string> mods;
  ojson settings = ojson::object();
  Rules rules;
  std::vector<Patch> patches;
  std::vector<std::string> hiddenCards;
};

struct LangInfo { std::string key; int index = 0; std::string name; };
struct CategoryDef { std::string key; int index = 0; std::string base; std::string mod; };
struct CurseDef { std::string key; int index = 0; std::string color; bool mild = false; std::string mod; };
struct ElementDef { std::string key; int index = 0; std::string color; std::vector<std::string> defendedBy; std::vector<std::string> defends; bool hasDefendedBy = false; std::string mod; };
struct GuardianDef { std::string key; int index = 0; std::string color; std::string mod; };
struct AbilityDef { std::string key; std::string base; bool passive = false; };

struct ModSettingDef {
  enum class Type { Number, Bool, String } type = Type::Number;
  double number = 0;
  bool boolean = false;
  std::string str;
  double min = 0, max = 99;
  std::vector<std::string> options;
};

struct ModInfo {
  std::string id, name, description, category, chosenBy;
  bool isDefault = false, isListed = true;
  std::vector<std::string> requiresMods;
  std::vector<std::pair<std::string, ModSettingDef>> settings;
};

struct ModeInfo {
  std::string key;
  int index = 0; // 0 training, 1 private, 2 duel (matches base)
  std::string name;
  std::string base; // training/private/duel
  std::string modId;
  bool rated = true;
  std::optional<int> waitSeconds;
  bool isQueue() const { return index == 2; }
};

Rules baseRules(const std::string& mode);
Rules parseRules(const ojson& j, const Rules& fallback);
RoomSetup parseRoomSetup(const ojson& j);
RoomSetup originalSetup(const std::string& mode);

// Decoding server documents.
ItemSlot decodeItemSlot(const ojson& j);
AttackCommand decodeAttackCommand(const ojson& j);
PlayerStatus decodePlayerStatus(const ojson& j);
BattleEvent decodeBattleEvent(const ojson& j);
GameState decodeGameState(const ojson& j);
RoomState decodeRoomState(const ojson& j);

// Replay files come in two shapes holding the same GameState documents:
// ours ({format:"godfield-replay", snapshots:[...], setup, mods}) and the
// web client's ({format:1, id, mode, updates:[...]}).
struct ReplayFrames {
    std::vector<ojson> frames;
    std::string mode = "training";
    bool webFormat = false;
};
bool parseReplayFrames(const ojson& doc, ReplayFrames& out);
// Which player a replay treats as "self": the preferred uid when it names a
// player in `firstFrame`, else the first player carrying a userId.
std::string pickReplaySelfUid(const ojson& firstFrame, const std::string& preferredUid);

} // namespace gf
