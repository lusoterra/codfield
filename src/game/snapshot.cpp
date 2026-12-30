#include "game/model.h"

#include <climits>
#include <cmath>
#include <string>

namespace gf {

// Mirrors dogfield decode.ts integer(): only integral numbers within int
// range decode, everything else falls back. Raw get<int>() truncates
// fractions and wraps out-of-range values into unrelated numbers.
static bool toValidInt(const ojson& v, int& out) {
  if (v.is_number_integer()) {
    long long x = v.get<long long>();
    if (x < INT_MIN || x > INT_MAX) return false;
    out = (int)x;
    return true;
  }
  if (v.is_number_unsigned()) {
    unsigned long long x = v.get<unsigned long long>();
    if (x > (unsigned long long)INT_MAX) return false;
    out = (int)x;
    return true;
  }
  if (v.is_number_float()) {
    double d = v.get<double>();
    if (!std::isfinite(d) || std::floor(d) != d || d < (double)INT_MIN || d > (double)INT_MAX) return false;
    out = (int)d;
    return true;
  }
  return false;
}

static std::string s(const ojson& j, const char* k, const std::string& def = "") {
  if (j.is_object() && j.contains(k) && j[k].is_string()) return j[k].get<std::string>();
  return def;
}
static std::optional<std::string> os(const ojson& j, const char* k) {
  if (j.is_object() && j.contains(k) && j[k].is_string()) return j[k].get<std::string>();
  return std::nullopt;
}
static int i(const ojson& j, const char* k, int def = 0) {
  int out;
  if (j.is_object() && j.contains(k) && toValidInt(j[k], out)) return out;
  return def;
}
static std::optional<int> oi(const ojson& j, const char* k) {
  int out;
  if (j.is_object() && j.contains(k) && toValidInt(j[k], out)) return out;
  return std::nullopt;
}
static bool b(const ojson& j, const char* k, bool def = false) {
  if (j.is_object() && j.contains(k) && j[k].is_boolean()) return j[k].get<bool>();
  return def;
}
static std::vector<std::string> strs(const ojson& j, const char* k) {
  std::vector<std::string> out;
  if (j.is_object() && j.contains(k) && j[k].is_array()) {
    for (auto& v : j[k]) if (v.is_string()) out.push_back(v.get<std::string>());
  }
  return out;
}

ItemSlot decodeItemSlot(const ojson& j) {
  ItemSlot s;
  s.id = i(j, "id");
  s.modelId = i(j, "modelId");
  s.fakeModelId = i(j, "fakeModelId");
  s.used = b(j, "used");
  return s;
}

AttackCommand decodeAttackCommand(const ojson& j) {
  AttackCommand c;
  c.playerId = i(j, "playerId");
  c.guardian = os(j, "guardian");
  if (j.is_object() && j.contains("itemModelIds") && j["itemModelIds"].is_array()) {
    for (auto& v : j["itemModelIds"]) {
      int x;
      if (toValidInt(v, x)) c.itemModelIds.push_back(x);
    }
  }
  c.atk = i(j, "atk");
  c.hitRate = i(j, "hitRate");
  c.mp = i(j, "mp");
  c.cp = i(j, "cp");
  c.targetPlayerId = i(j, "targetPlayerId");
  c.reversed = b(j, "reversed");
  c.buyingItemModelId = i(j, "buyingItemModelId");
  return c;
}

PlayerStatus decodePlayerStatus(const ojson& j) {
  PlayerStatus p;
  p.id = i(j, "id");
  p.userId = os(j, "userId");
  p.name = s(j, "name");
  p.alias = os(j, "alias");
  p.team = i(j, "team");
  p.isBot = j.is_object() && (j.contains("isBot") ? j["isBot"].is_boolean() && j["isBot"].get<bool>() : (j.contains("isAI") && j["isAI"].is_boolean() && j["isAI"].get<bool>()));
  p.hp = i(j, "hp");
  p.mp = i(j, "mp");
  p.cp = i(j, "cp");
  p.curses = strs(j, "curses");
  p.guardian = os(j, "guardian");
  p.confusionCount = i(j, "confusionCount");
  p.dead = b(j, "dead");
  if (j.is_object() && j.contains("items") && j["items"].is_array()) {
    for (auto& v : j["items"]) p.items.push_back(decodeItemSlot(v));
  }
  p.rating = i(j, "rating");
  p.ratingGain = i(j, "ratingGain");
  return p;
}

BattleEvent decodeBattleEvent(const ojson& j) {
  BattleEvent e;
  e.data = j;
  e.action = s(j, "action");
  e.playerId = i(j, "playerId");
  if (j.is_object() && j.contains("attack") && j["attack"].is_object()) e.attack = decodeAttackCommand(j["attack"]);
  e.damage = i(j, "damage");
  e.hp = i(j, "hp");
  e.mp = i(j, "mp");
  e.cp = i(j, "cp");
  e.curse = os(j, "curse");
  e.curses = strs(j, "curses");
  e.guardian = os(j, "guardian");
  e.guardians = strs(j, "guardians");
  e.itemModelId = i(j, "itemModelId");
  if (j.is_object() && j.contains("item") && j["item"].is_object()) e.item = decodeItemSlot(j["item"]);
  if (j.is_object() && j.contains("items") && j["items"].is_array()) {
    for (auto& v : j["items"]) e.items.push_back(decodeItemSlot(v));
  }
  if (j.is_object() && j.contains("overflowItem") && j["overflowItem"].is_object()) e.overflowItem = decodeItemSlot(j["overflowItem"]);
  e.index = i(j, "index");
  e.bought = b(j, "bought");
  e.natural = b(j, "natural");
  return e;
}

GameState decodeGameState(const ojson& j) {
  GameState g;
  if (!j.is_object()) return g;
  if (j.contains("players") && j["players"].is_array()) {
    for (auto& v : j["players"]) g.players.push_back(decodePlayerStatus(v));
  }
  g.gf = i(j, "gf");
  g.tiebreakGF = oi(j, "tiebreakGF");
  g.attackTurnPlayerId = i(j, "attackTurnPlayerId");
  if (j.contains("attacks") && j["attacks"].is_array() && !j["attacks"].empty()) g.attack = decodeAttackCommand(j["attacks"][0]);
  g.isOver = b(j, "isOver");
  if (j.contains("events") && j["events"].is_array()) {
    for (auto& v : j["events"]) g.events.push_back(decodeBattleEvent(v));
  }
  g.updateCount = i(j, "updateCount");
  g.updatedAt = s(j, "updatedAt");
  return g;
}

RoomState decodeRoomState(const ojson& j) {
  RoomState r;
  if (!j.is_object()) return r;
  if (j.contains("users") && j["users"].is_array()) {
    for (auto& u : j["users"]) {
      if (!u.is_object()) continue;
      r.users.push_back({s(u, "id"), s(u, "name"), b(u, "away")});
    }
  }
  r.isLocked = b(j, "isLocked");
  if (j.contains("entries") && j["entries"].is_array()) {
    for (auto& e : j["entries"]) {
      if (!e.is_object()) continue;
      r.entries.push_back({s(e, "userId"), i(e, "team")});
    }
  }
  r.tiebreakGF = oi(j, "tiebreakGF");
  if (j.contains("game") && j["game"].is_object()) r.game = decodeGameState(j["game"]);
  if (j.contains("teamsShuffled") && j["teamsShuffled"].is_boolean()) r.teamsShuffled = j["teamsShuffled"].get<bool>();
  return r;
}

bool parseReplayFrames(const ojson& doc, ReplayFrames& out) {
    out = ReplayFrames{};
    if (!doc.is_object()) return false;
    const ojson* frames = nullptr;
    bool web = false;
    if (doc.contains("snapshots") && doc["snapshots"].is_array()) {
        frames = &doc["snapshots"];
    } else if (doc.contains("updates") && doc["updates"].is_array()) {
        frames = &doc["updates"];
        web = true;
    } else {
        return false;
    }
    if (frames->empty()) return false;
    for (auto& f : *frames) {
        if (!f.is_object()) return false;
        out.frames.push_back(f);
    }
    std::string mode = s(doc, "mode");
    out.mode = mode.empty() ? std::string("training") : mode;
    out.webFormat = web;
    return true;
}

std::string pickReplaySelfUid(const ojson& firstFrame, const std::string& preferredUid) {
    if (firstFrame.is_object() && firstFrame.contains("players") && firstFrame["players"].is_array()) {
        std::string firstWithUid;
        for (auto& p : firstFrame["players"]) {
            std::optional<std::string> uid = os(p, "userId");
            if (!uid || uid->empty()) continue;
            if (*uid == preferredUid) return *uid;
            if (firstWithUid.empty()) firstWithUid = *uid;
        }
        if (!firstWithUid.empty()) return firstWithUid;
    }
    return preferredUid;
}

} // namespace gf
