#include "game/catalog.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <functional>

#include "util.h"

namespace gf {

static std::string jstr(const ojson& j, const char* key, const std::string& def = "") {
  if (j.is_object() && j.contains(key) && j[key].is_string()) return j[key].get<std::string>();
  return def;
}
// Validates a JSON number as an int the way dogfield decode.ts does: only
// integral values within int range count, everything else falls back.
// (Raw get<int>() silently wraps on overflow and truncates fractions.)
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
static int jint(const ojson& j, const char* key, int def = 0) {
  int out;
  if (j.is_object() && j.contains(key) && toValidInt(j[key], out)) return out;
  return def;
}
static bool jbool(const ojson& j, const char* key, bool def = false) {
  if (j.is_object() && j.contains(key) && j[key].is_boolean()) return j[key].get<bool>();
  return def;
}
static std::vector<std::string> jstrs(const ojson& j, const char* key) {
  std::vector<std::string> out;
  if (j.is_object() && j.contains(key) && j[key].is_array()) {
    for (auto& v : j[key]) if (v.is_string()) out.push_back(v.get<std::string>());
  }
  return out;
}

const std::vector<std::string>& GameData::allLanguageKeys() {
  static const std::vector<std::string> keys = {"en", "es", "fr", "ja", "ko", "pt", "pt-PT", "ru", "zh-hans", "zh-hant", "tr"};
  return keys;
}

GameData::GameData() {
  categories_ = {
    {"trade", 0, ""}, {"weapons", 1, ""}, {"armor", 2, ""}, {"sundries", 3, ""},
    {"miracles", 4, ""}, {"devils", 5, ""}, {"guardians", 6, ""}, {"phenomena", 7, ""},
  };
  elements_ = {
    {"fire", 0, ""}, {"water", 1, ""}, {"wood", 2, ""}, {"stone", 3, ""}, {"light", 4, ""}, {"darkness", 5, ""},
  };
  curses_ = {
    {"cold", 0, ""}, {"fever", 1, ""}, {"hell", 2, ""}, {"heaven", 3, ""},
    {"fog", 4, ""}, {"flash", 5, ""}, {"dream", 6, ""}, {"darkcloud", 7, ""},
  };
  guardians_ = {
    {"mars", 0, ""}, {"mercury", 1, ""}, {"jupiter", 2, ""}, {"saturn", 3, ""}, {"uranus", 4, ""},
    {"pluto", 5, ""}, {"neptune", 6, ""}, {"venus", 7, ""}, {"earth", 8, ""}, {"moon", 9, ""},
  };
  const char* langs[] = {"en", "es", "fr", "ja", "ko", "pt", "ru", "zh-hans", "zh-hant", "tr", "pt-PT"};
  for (size_t i = 0; i < sizeof(langs) / sizeof(langs[0]); i++) languages_.push_back({langs[i], (int)i, langs[i]});
  modes_ = {
    {"training", 0, "training", "training", "", true, std::nullopt},
    {"private", 1, "private", "private", "", true, std::nullopt},
    {"duel", 2, "duel", "duel", "", true, std::nullopt},
  };
  setup_ = originalSetup("training");
}

Rules baseRules(const std::string& mode) {
  Rules r;
  if (mode == "duel") r.turnSeconds = 15;
  return r;
}

Rules parseRules(const ojson& j, const Rules& fb) {
  Rules r = fb;
  if (!j.is_object()) return r;
  auto geti = [&](const char* k, int& dst) {
    int v;
    if (j.contains(k) && toValidInt(j[k], v)) dst = v;
  };
  geti("startingHp", r.startingHp); geti("startingMp", r.startingMp); geti("startingCp", r.startingCp);
  geti("maxHp", r.maxHp); geti("maxMp", r.maxMp); geti("maxCp", r.maxCp);
  geti("initialItems", r.initialItems); geti("maxItems", r.maxItems);
  geti("minPlayers", r.minPlayers); geti("maxPlayers", r.maxPlayers); geti("maxTeams", r.maxTeams);
  geti("turnSeconds", r.turnSeconds); geti("animationPercent", r.animationPercent);
  geti("maxChatLength", r.maxChatLength); geti("confusionTurns", r.confusionTurns);
  geti("guardianLeavePercent", r.guardianLeavePercent); geti("guardianActionPercent", r.guardianActionPercent);
  geti("diseaseWorsenPercent", r.diseaseWorsenPercent); geti("devilPercent", r.devilPercent);
  geti("tearHealPercent", r.tearHealPercent); geti("broomItems", r.broomItems);
  geti("soapMiracles", r.soapMiracles); geti("tricksterItems", r.tricksterItems);
  geti("mpAttackMultiplier", r.mpAttackMultiplier); geti("doubleAttackStrikes", r.doubleAttackStrikes);
  geti("counterMultiplier", r.counterMultiplier); geti("dyingAttack", r.dyingAttack); geti("dyingHitRate", r.dyingHitRate);
  if (j.contains("tiebreakValues") && j["tiebreakValues"].is_array()) {
    std::vector<int> vals;
    for (auto& v : j["tiebreakValues"]) {
      int x;
      if (toValidInt(v, x)) vals.push_back(x);
    }
    if (!vals.empty()) r.tiebreakValues = vals;
  }
  if (j.contains("diseases") && j["diseases"].is_array()) {
    r.diseases.clear();
    for (auto& d : j["diseases"]) {
      if (d.is_object()) r.diseases.push_back({jstr(d, "id"), jint(d, "damage")});
    }
  }
  return r;
}

RoomSetup parseRoomSetup(const ojson& j) {
  RoomSetup s;
  if (!j.is_object()) return s;
  s.mods = jstrs(j, "mods");
  if (j.contains("settings") && j["settings"].is_object()) s.settings = j["settings"];
  s.rules = parseRules(j.contains("rules") ? j["rules"] : ojson(), Rules{});
  if (j.contains("hiddenCards") && j["hiddenCards"].is_array()) s.hiddenCards = jstrs(j, "hiddenCards");
  if (j.contains("patches") && j["patches"].is_array()) {
    for (auto& p : j["patches"]) {
      if (!p.is_object()) continue;
      s.patches.push_back({jstr(p, "key"), p.contains("fields") ? p["fields"] : ojson::object()});
    }
  }
  return s;
}

RoomSetup originalSetup(const std::string& mode) {
  RoomSetup s;
  s.rules = baseRules(mode);
  return s;
}

RoomSetup GameData::setupForMode(const std::string& mode) const {
  auto it = setups_.find(mode);
  if (it != setups_.end()) return it->second;
  std::string base = mode;
  if (auto* m = this->mode(mode)) base = m->base;
  return originalSetup(base);
}

bool GameData::loadBase(const std::string& assetsRoot, const std::string& language, std::string* error) {
  assets_ = assetsRoot;
  language_ = language;
  std::string path = pathJoin(pathJoin(assetsRoot, "i18n"), language + ".json");
  std::string raw = readFile(path);
  if (raw.empty() && language != "en") raw = readFile(pathJoin(pathJoin(assetsRoot, "i18n"), "en.json"));
  if (raw.empty()) {
    if (error) *error = "cannot load translations from " + path;
    return false;
  }
  try {
    ojson j = ojson::parse(raw);
    if (j.contains("items") && j["items"].is_array()) baseItems_ = j["items"];
    if (j.contains("texts") && j["texts"].is_object()) baseTexts_ = j["texts"];
  } catch (const std::exception& e) {
    if (error) *error = std::string("bad translation file: ") + e.what();
    return false;
  }
  computePlayerChoice();
  rebuildBaseCatalog();
  enterSetup(currentMode_, std::nullopt);
  return true;
}

void GameData::rebuildBaseCatalog() {
  baseCards_.clear();
  auto setAbility = [&](ItemDef& c, const std::string& ability) {
    auto it = abilities_.find(ability);
    c.ability = (it != abilities_.end() && !it->second.base.empty()) ? it->second.base : ability;
    c.passive = it != abilities_.end() && it->second.passive;
  };
  auto categoryOf = [&](const std::string& key) -> const CategoryDef* {
    for (auto& c : categories_) if (c.key == key) return &c;
    return nullptr;
  };
  auto decodeRow = [&](const ojson& row, int id, const std::string& keyOverride) {
    ItemDef c;
    c.id = id;
    std::string catKey = jstr(row, "category");
    const CategoryDef* cat = categoryOf(catKey);
    if (cat && !cat->base.empty()) { c.category = cat->base; c.group = cat->key; }
    else c.category = cat ? cat->key : catKey;
    c.name = jstr(row, "name");
    c.imageName = jstr(row, "imageName");
    c.key = keyOverride.empty() ? c.category + "/" + c.imageName : keyOverride;
    c.element = jstr(row, "element");
    c.atk = jint(row, "atk");
    c.isPlusAtk = row.contains("isPlusAtk") && !row["isPlusAtk"].is_null() && !(row["isPlusAtk"].is_boolean() && !row["isPlusAtk"].get<bool>());
    c.hitRate = jint(row, "hitRate");
    c.def = jint(row, "def");
    setAbility(c, jstr(row, "ability"));
    c.abilityValue = jint(row, "abilityValue");
    c.curse = jstr(row, "curse");
    c.guardian = jstr(row, "guardian");
    c.price = jint(row, "price");
    c.cost = jint(row, "cost");
    c.giftRate = jint(row, "giftRate");
    c.appearanceRate = jint(row, "appearanceRate");
    {
      int rate = jint(row, "guardianAttackRate");
      c.guardianAttackRate = rate != 0 ? rate : jint(row, "guardianActionRate");
    }
    c.targeted = jbool(row, "targeted");
    c.combinesWith = jstrs(row, "combinesWith");
    c.defendsAgainst = jstrs(row, "defendsAgainst");
    c.modes = jstrs(row, "modes");
    baseCards_.push_back(c);
  };
  for (auto& row : baseItems_) {
    if (row.is_object()) decodeRow(row, (int)baseCards_.size() + 1, "");
  }
  for (auto it = baseCardContent_.begin(); it != baseCardContent_.end(); ++it) {
    if (!it.value().is_object()) continue;
    const std::string& key = it.key();
    std::string idPart = key;
    size_t slash = key.find('/');
    if (slash != std::string::npos) idPart = key.substr(slash + 1);
    ojson fields = it.value();
    // decodeItemModel applies defaults for missing name/imageName.
    if (!fields.contains("name")) fields["name"] = idPart;
    if (!fields.contains("imageName")) fields["imageName"] = idPart;
    decodeRow(fields, (int)baseCards_.size() + 1, key);
  }
}

void GameData::setMods(const ojson& modsJson) {
  // Reset all mod-provided content.
  mods_.clear(); locales_.clear(); setups_.clear(); abilities_.clear(); baseCardContent_ = ojson::object();
  categories_.resize(8); curses_.resize(8); elements_.resize(6); guardians_.resize(10);
  modes_.resize(3);
  hasMods_ = false;
  if (!modsJson.is_object()) {
    computePlayerChoice();
    rebuildBaseCatalog();
    enterSetup(currentMode_, std::nullopt);
    return;
  }
  hasMods_ = true;
  if (modsJson.contains("mods") && modsJson["mods"].is_array()) {
    for (auto& m : modsJson["mods"]) {
      if (!m.is_object()) continue;
      ModInfo info;
      info.id = jstr(m, "id");
      info.name = jstr(m, "name", info.id);
      info.description = jstr(m, "description");
      info.category = jstr(m, "category");
      info.chosenBy = jstr(m, "chosenBy");
      info.isDefault = jbool(m, "isDefault");
      info.isListed = jbool(m, "isListed", true);
      info.requiresMods = jstrs(m, "requires");
      if (m.contains("settings") && m["settings"].is_object()) {
        for (auto it = m["settings"].begin(); it != m["settings"].end(); ++it) {
          ModSettingDef sd;
          const ojson& sv = it.value();
          if (!sv.is_object()) continue;
          if (sv.contains("options") && sv["options"].is_array()) {
            sd.type = ModSettingDef::Type::String;
            for (auto& o : sv["options"]) if (o.is_string()) sd.options.push_back(o.get<std::string>());
            sd.str = jstr(sv, "default");
          } else if (sv.contains("default") && sv["default"].is_boolean()) {
            sd.type = ModSettingDef::Type::Bool;
            sd.boolean = sv["default"].get<bool>();
          } else if (sv.contains("default") && sv["default"].is_string()) {
            sd.type = ModSettingDef::Type::String;
            sd.str = sv["default"].get<std::string>();
          } else if (sv.contains("default") && sv["default"].is_number()) {
            sd.type = ModSettingDef::Type::Number;
            sd.number = sv["default"].get<double>();
            if (sv.contains("min") && sv["min"].is_number()) sd.min = sv["min"].get<double>();
            if (sv.contains("max") && sv["max"].is_number()) sd.max = sv["max"].get<double>();
          }
          info.settings.emplace_back(it.key(), sd);
        }
      }
      mods_.push_back(info);
    }
  }
  auto parseModeIndex = [](const std::string& base) { return base == "training" ? 0 : base == "private" ? 1 : base == "duel" ? 2 : 0; };
  if (modsJson.contains("categories") && modsJson["categories"].is_object()) {
    for (auto it = modsJson["categories"].begin(); it != modsJson["categories"].end(); ++it) {
      if (category(it.key())) continue; // never duplicate a registered category
      std::string base = jstr(it.value(), "base");
      const CategoryDef* baseDef = category(base);
      if (!baseDef) continue; // unknown base: skip rather than invent index 0
      categories_.push_back({it.key(), baseDef->index, base, jstr(it.value(), "mod")});
    }
  }
  if (modsJson.contains("curses") && modsJson["curses"].is_object()) {
    for (auto it = modsJson["curses"].begin(); it != modsJson["curses"].end(); ++it) {
      if (curse(it.key())) continue;
      curses_.push_back({it.key(), (int)curses_.size(), jstr(it.value(), "color"), jbool(it.value(), "mild"), jstr(it.value(), "mod")});
    }
  }
  if (modsJson.contains("elements") && modsJson["elements"].is_object()) {
    for (auto it = modsJson["elements"].begin(); it != modsJson["elements"].end(); ++it) {
      if (element(it.key())) continue;
      ElementDef e;
      e.key = it.key(); e.index = (int)elements_.size();
      e.color = jstr(it.value(), "color");
      if (it.value().is_object() && it.value().contains("defendedBy") && it.value()["defendedBy"].is_array()) {
        e.hasDefendedBy = true;
        e.defendedBy = jstrs(it.value(), "defendedBy");
      }
      e.defends = jstrs(it.value(), "defends");
      e.mod = jstr(it.value(), "mod");
      elements_.push_back(e);
    }
  }
  if (modsJson.contains("guardians") && modsJson["guardians"].is_object()) {
    for (auto it = modsJson["guardians"].begin(); it != modsJson["guardians"].end(); ++it) {
      if (guardian(it.key())) continue;
      guardians_.push_back({it.key(), (int)guardians_.size(), jstr(it.value(), "color"), jstr(it.value(), "mod")});
    }
  }
  if (modsJson.contains("abilities") && modsJson["abilities"].is_object()) {
    for (auto it = modsJson["abilities"].begin(); it != modsJson["abilities"].end(); ++it) {
      abilities_[it.key()] = AbilityDef{it.key(), jstr(it.value(), "base"), jbool(it.value(), "passive")};
    }
  }
  if (modsJson.contains("modes") && modsJson["modes"].is_object()) {
    for (auto it = modsJson["modes"].begin(); it != modsJson["modes"].end(); ++it) {
      if (mode(it.key())) continue;
      const ojson& m = it.value();
      ModeInfo mi;
      mi.key = it.key();
      mi.base = jstr(m, "base", "training");
      mi.index = parseModeIndex(mi.base);
      mi.name = mi.key;
      mi.modId = jstr(m, "mod");
      mi.rated = true;
      mi.waitSeconds = std::nullopt;
      if (m.contains("matchmaking") && m["matchmaking"].is_object()) {
        const ojson& mm = m["matchmaking"];
        if (mm.contains("rated") && mm["rated"].is_boolean()) mi.rated = mm["rated"].get<bool>();
        int ws;
        if (mm.contains("waitSeconds") && toValidInt(mm["waitSeconds"], ws)) mi.waitSeconds = ws;
      }
      modes_.push_back(mi);
    }
  }
  if (modsJson.contains("setups") && modsJson["setups"].is_object()) {
    for (auto it = modsJson["setups"].begin(); it != modsJson["setups"].end(); ++it) {
      RoomSetup s = parseRoomSetup(it.value());
      // Fill missing rule fields from the base mode.
      std::string base = it.key();
      if (auto* m = mode(it.key())) base = m->base;
      s.rules = parseRules(it.value().contains("rules") ? it.value()["rules"] : ojson(), baseRules(base));
      setups_[it.key()] = s;
    }
  }
  if (modsJson.contains("cards") && modsJson["cards"].is_object()) baseCardContent_ = modsJson["cards"];
  if (modsJson.contains("locales") && modsJson["locales"].is_object()) {
    for (auto mit = modsJson["locales"].begin(); mit != modsJson["locales"].end(); ++mit) {
      if (!mit.value().is_object()) continue;
      for (auto lit = mit.value().begin(); lit != mit.value().end(); ++lit) {
        locales_[mit.key()][lit.key()] = lit.value();
      }
    }
  }
  computePlayerChoice();
  rebuildBaseCatalog();
  enterSetup(currentMode_, std::nullopt);
}

const ModInfo* GameData::mod(const std::string& id) const {
  for (auto& m : mods_) if (m.id == id) return &m;
  return nullptr;
}
const ModeInfo* GameData::mode(const std::string& key) const {
  for (auto& m : modes_) if (m.key == key) return &m;
  return nullptr;
}
const CategoryDef* GameData::category(const std::string& key) const {
  for (auto& c : categories_) if (c.key == key) return &c;
  return nullptr;
}
const ElementDef* GameData::element(const std::string& key) const {
  for (auto& e : elements_) if (e.key == key) return &e;
  return nullptr;
}
const CurseDef* GameData::curse(const std::string& key) const {
  for (auto& c : curses_) if (c.key == key) return &c;
  return nullptr;
}
const GuardianDef* GameData::guardian(const std::string& key) const {
  for (auto& g : guardians_) if (g.key == key) return &g;
  return nullptr;
}
int GameData::categoryIndex(const std::string& key) const { auto* c = category(key); return c ? c->index : 0; }
int GameData::elementIndex(const std::string& key) const { auto* e = element(key); return e ? e->index : 0; }
int GameData::curseIndex(const std::string& key) const { auto* c = curse(key); return c ? c->index : 0; }
int GameData::guardianIndex(const std::string& key) const { auto* g = guardian(key); return g ? g->index : 0; }

bool GameData::settingAllowed(const ModSettingDef& s, const ojson& v) const {
  if (!s.options.empty()) {
    if (!v.is_string()) return false;
    std::string x = v.get<std::string>();
    return std::find(s.options.begin(), s.options.end(), x) != s.options.end();
  }
  if (s.type == ModSettingDef::Type::Number) {
    if (!v.is_number_integer()) return false;
    double x = v.get<double>();
    return x >= s.min && x <= s.max;
  }
  if (s.type == ModSettingDef::Type::Bool) return v.is_boolean();
  return v.is_string();
}

void GameData::computePlayerChoice() {
  playerMods_.clear(); playerDefaults_.clear(); standardPlayerMods_.clear(); playerSettings_ = ojson::object();
  for (auto& m : mods_) {
    if (m.chosenBy != "player") continue;
    standardPlayerMods_.insert(m.id);
    if (m.isDefault) playerDefaults_.push_back(m.id);
  }
  const ojson* changes = (cfg_ && cfg_->hasPlayerMods) ? &cfg_->playerMods : nullptr;
  for (auto& m : mods_) {
    if (m.chosenBy != "player") continue;
    bool def = m.isDefault;
    bool on = def;
    if (m.isListed && changes && changes->is_object() && changes->contains("mods") && (*changes)["mods"].is_object() &&
        (*changes)["mods"].contains(m.id) && (*changes)["mods"][m.id].is_boolean()) {
      on = (*changes)["mods"][m.id].get<bool>();
    }
    if (on) playerMods_.push_back(m.id);
    ojson vals = ojson::object();
    for (auto& [name, s] : m.settings) {
      ojson val;
      if (s.type == ModSettingDef::Type::Bool) val = s.boolean;
      else if (s.type == ModSettingDef::Type::Number) val = s.number;
      else val = s.str;
      if (m.isListed && changes && changes->is_object() && changes->contains("settings") && (*changes)["settings"].is_object() &&
          (*changes)["settings"].contains(m.id) && (*changes)["settings"][m.id].is_object() &&
          (*changes)["settings"][m.id].contains(name) && settingAllowed(s, (*changes)["settings"][m.id][name])) {
        val = (*changes)["settings"][m.id][name];
      }
      vals[name] = val;
    }
    playerSettings_[m.id] = vals;
  }
}

void GameData::refreshPlayerChoice() {
  computePlayerChoice();
  applySetup();
}

bool GameData::isWanted(const std::string& id) const {
  // Unlisted player mods are wanted when a wanted mod requires them. Malformed
  // server mods data can contain requires-cycles, so track visited mods to
  // keep the recursion bounded instead of overflowing the stack.
  std::set<std::string> visited;
  std::function<bool(const std::string&)> want = [&](const std::string& cur) -> bool {
    if (!visited.insert(cur).second) return false;
    for (auto& x : playerMods_) if (x == cur) return true;
    auto* m = mod(cur);
    if (m && !m->isListed && m->chosenBy == "player") {
      for (auto& other : mods_) {
        for (auto& req : other.requiresMods) {
          if (req == cur && want(other.id)) return true;
        }
      }
    }
    return false;
  };
  return want(id);
}

bool GameData::isModOn(const std::string& id, const RoomSetup& setup) const {
  return isModOnDepth(id, setup, 0);
}

bool GameData::isModOnDepth(const std::string& id, const RoomSetup& setup, int depth) const {
  if (depth > 16) return false;
  for (auto& m : setup.mods) if (m == id) return true;
  if (!isWanted(id)) return false;
  auto* m = mod(id);
  if (!m) return false;
  for (auto& req : m->requiresMods) if (!isModOnDepth(req, setup, depth + 1)) return false;
  return true;
}

const ojson& GameData::modSettings(const std::string& id) const {
  static const ojson empty = ojson::object();
  if (playerSettings_.contains(id)) return playerSettings_[id];
  if (setup_.settings.is_object() && setup_.settings.contains(id)) return setup_.settings[id];
  return empty;
}

const std::vector<std::pair<std::string, ModSettingDef>>* GameData::modSettingsOf(const std::string& id) const {
  auto* m = mod(id);
  return m ? &m->settings : nullptr;
}

void GameData::applyTextLayer(const ojson& layer, std::map<std::string, std::map<std::string, std::string>>& out) const {
  if (!layer.is_object()) return;
  for (auto git = layer.begin(); git != layer.end(); ++git) {
    if (!git.value().is_object()) continue;
    auto& group = out[git.key()];
    for (auto kit = git.value().begin(); kit != git.value().end(); ++kit) {
      if (kit.value().is_string()) group[kit.key()] = kit.value().get<std::string>();
    }
  }
}

void GameData::buildTexts() {
  texts_.clear();
  auto applyLocales = [&](bool on) {
    for (const std::string& lang : {std::string("en"), language_}) {
      for (auto& m : mods_) {
        if (!mod(m.id) || isModOn(m.id) != on) continue;
        auto mit = locales_.find(m.id);
        if (mit == locales_.end()) continue;
        auto lit = mit->second.find(lang);
        if (lit == mit->second.end()) continue;
        applyTextLayer(lit->second, texts_);
      }
    }
  };
  applyLocales(false);
  applyTextLayer(baseTexts_, texts_);
  applyLocales(true);
}

void GameData::setModBundle(const std::string& js) {
  modStyles_ = parseModBundle(js);
  modBundleJs_ = js;
  themeVersion_++;
}

const ModStyleSource* GameData::modStyle(const std::string& id) const {
  for (auto& s : modStyles_) if (s.id == id) return &s;
  return nullptr;
}

void GameData::applySetup() {
  themeVersion_++;
  catalog_ = baseCards_;
  // Apply patches.
  for (auto& patch : setup_.patches) {
    ItemDef* card = nullptr;
    for (auto& c : catalog_) if (c.key == patch.key) { card = &c; break; }
    if (!card) continue;
    card->key = patch.key;
    const ojson& f = patch.fields;
    if (!f.is_object()) continue;
    auto setAbilityFn = [&](const std::string& ability) {
      auto it = abilities_.find(ability);
      card->ability = (it != abilities_.end() && !it->second.base.empty()) ? it->second.base : ability;
      card->passive = it != abilities_.end() && it->second.passive;
    };
    if (f.contains("name") && f["name"].is_string()) card->name = f["name"].get<std::string>();
    if (f.contains("imageName") && f["imageName"].is_string()) card->imageName = f["imageName"].get<std::string>();
    if (f.contains("category") && f["category"].is_string()) {
      const CategoryDef* cat = category(f["category"].get<std::string>());
      if (cat) {
        if (!cat->base.empty()) { card->category = cat->base; card->group = cat->key; }
        else { card->category = cat->key; card->group.clear(); }
      }
    }
    if (f.contains("element")) card->element = f["element"].is_string() ? f["element"].get<std::string>() : "";
    if (f.contains("atk")) card->atk = jint(f, "atk", card->atk);
    if (f.contains("isPlusAtk")) card->isPlusAtk = !f["isPlusAtk"].is_null() && !(f["isPlusAtk"].is_boolean() && !f["isPlusAtk"].get<bool>());
    if (f.contains("hitRate")) card->hitRate = jint(f, "hitRate", card->hitRate);
    if (f.contains("def")) card->def = jint(f, "def", card->def);
    if (f.contains("ability") && f["ability"].is_string()) setAbilityFn(f["ability"].get<std::string>());
    if (f.contains("abilityValue")) card->abilityValue = jint(f, "abilityValue", card->abilityValue);
    if (f.contains("curse")) card->curse = f["curse"].is_string() ? f["curse"].get<std::string>() : "";
    if (f.contains("guardian")) card->guardian = f["guardian"].is_string() ? f["guardian"].get<std::string>() : "";
    if (f.contains("price")) card->price = jint(f, "price", card->price);
    if (f.contains("cost")) card->cost = jint(f, "cost", card->cost);
    if (f.contains("giftRate")) card->giftRate = jint(f, "giftRate", card->giftRate);
    if (f.contains("appearanceRate")) card->appearanceRate = jint(f, "appearanceRate", card->appearanceRate);
    if (f.contains("guardianAttackRate")) card->guardianAttackRate = jint(f, "guardianAttackRate", card->guardianAttackRate);
    else if (f.contains("guardianActionRate")) card->guardianAttackRate = jint(f, "guardianActionRate", card->guardianAttackRate);
    if (f.contains("targeted")) card->targeted = jbool(f, "targeted");
    if (f.contains("combinesWith")) card->combinesWith = jstrs(f, "combinesWith");
    if (f.contains("defendsAgainst")) card->defendsAgainst = jstrs(f, "defendsAgainst");
    if (f.contains("modes")) card->modes = jstrs(f, "modes");
  }
  // Card names from mod locales, English first then the selected language.
  for (const std::string& lang : {std::string("en"), language_}) {
    for (auto& m : mods_) {
      if (!isModOn(m.id)) continue;
      auto mit = locales_.find(m.id);
      if (mit == locales_.end()) continue;
      auto lit = mit->second.find(lang);
      if (lit == mit->second.end()) continue;
      if (!lit->second.is_object() || !lit->second.contains("cards") || !lit->second["cards"].is_object()) continue;
      const ojson& cards = lit->second["cards"];
      for (auto it = cards.begin(); it != cards.end(); ++it) {
        // Real mod locales map card key -> name string directly (mods.ts).
        std::string name;
        if (it.value().is_string()) name = it.value().get<std::string>();
        else if (it.value().is_object() && it.value().contains("name") && it.value()["name"].is_string())
          name = it.value()["name"].get<std::string>();
        else continue;
        for (auto& c : catalog_) if (c.key == it.key()) { c.name = name; break; }
      }
    }
  }
  keyToIndex_.clear();
  for (size_t i = 0; i < catalog_.size(); i++) keyToIndex_[catalog_[i].key] = (int)i;
  buildTexts();
}

void GameData::enterSetup(const std::string& mode, const std::optional<RoomSetup>& setup) {
  currentMode_ = mode.empty() ? "training" : mode;
  setup_ = setup ? *setup : setupForMode(currentMode_);
  applySetup();
}

const ItemDef& GameData::card(int modelId) const {
  if (modelId < 1 || modelId > (int)catalog_.size()) {
    static ItemDef unknown;
    static bool init = false;
    if (!init) { init = true; unknown.id = 0; unknown.name = "?"; unknown.category = "sundries"; unknown.imageName = "fake"; }
    return unknown;
  }
  return catalog_[modelId - 1];
}
const ItemDef* GameData::cardOrNull(int modelId) const {
  if (modelId < 1 || modelId > (int)catalog_.size()) return nullptr;
  return &catalog_[modelId - 1];
}
const ItemDef* GameData::findCardByKey(const std::string& key) const {
  auto it = keyToIndex_.find(key);
  return it == keyToIndex_.end() ? nullptr : &catalog_[it->second];
}

std::string GameData::text(const std::string& group, const std::string& key) const {
  auto git = texts_.find(group);
  if (git == texts_.end()) return "";
  auto kit = git->second.find(key);
  return kit == git->second.end() ? "" : kit->second;
}

std::string GameData::fmt(const std::string& tmpl, const std::string& name, const std::string& value) const {
  std::string needle = "{{" + name + "}}";
  size_t pos = tmpl.find(needle);
  if (pos == std::string::npos) return tmpl;
  std::string out = tmpl;
  out.replace(pos, needle.size(), value);
  return out;
}

std::string GameData::attackSummary(int attack, int hitRate, bool isBonus) const {
  if (isBonus) return fmt(game("plusAtk"), "atk", std::to_string(attack));
  std::string damage = fmt(game("atk"), "atk", std::to_string(attack));
  if (hitRate == 0) return damage;
  return fmt(game("hitRate"), "hitRate", std::to_string(hitRate)) + damage;
}

std::string GameData::itemImagePath(const ItemDef& item) const {
  if (!item.imageName.empty() && item.imageName[0] == '/') return item.imageName;
  return "/images/items/" + item.shownCategory() + "/" + item.imageName + ".webp";
}

bool GameData::isModeShownByDefault(const std::string& key) const {
  const ModeInfo* m = mode(key);
  if (!m || m->modId.empty()) return true;
  const ModInfo* mi = mod(m->modId);
  return mi ? mi->isDefault : true;
}

bool GameData::modeCanHide(const std::string& key) const {
  const ModeInfo* m = mode(key);
  if (!m) return false;
  if (m->modId.empty()) {
    // Original modes can be hidden only while the hide-original-modes mod
    // is on for the player (its client code sets originalModes.canHide in
    // the web client; this is the native equivalent).
    return isModOn("hide-original-modes");
  }
  const ModInfo* mi = mod(m->modId);
  return mi ? mi->isListed : false;
}

std::vector<std::string> GameData::menuModes() const {
  std::vector<std::string> out;
  for (auto& m : modes_) {
    bool show;
    if (modeCanHide(m.key)) {
      bool hasOverride = cfg_ && cfg_->hasModes && cfg_->modes.is_object() && cfg_->modes.contains(m.key) && cfg_->modes[m.key].is_boolean();
      show = hasOverride ? cfg_->modes[m.key].get<bool>() : isModeShownByDefault(m.key);
    } else {
      show = isModeShownByDefault(m.key);
    }
    if (show) out.push_back(m.key);
  }
  return out;
}

std::vector<std::string> GameData::playerModsForMenu() const {
  std::vector<std::string> out;
  for (auto& m : mods_) if (m.chosenBy == "player" && m.isListed) out.push_back(m.id);
  return out;
}


// Strings that exist only in this native client (server browser, settings
// additions, toasts, search fields). The game texts in texts_ come from the
// original assets; these are translated here for every bundled language.
static const std::map<std::string, std::map<std::string, const char*>> kNativeTexts = {
    {
        "en",
        {
            {"server.title", "Server"},
            {"server.addTitle", "Add a server"},
            {"server.addButton", "Add"},
            {"server.remove", "Remove"},
            {"server.builtin", "Built in"},
            {"server.close", "Close"},
            {"server.namePh", "Name"},
            {"server.urlPh", "IP / domain"},
            {"server.urlError", "URL must start with http:// or https://"},
            {"server.toast", "Server: "},
            {"app.connecting", "Connecting..."},
            {"app.signInFailed", "Sign-in failed: "},
            {"app.officialSignInFailed", "Official server sign-in failed: "},
            {"app.officialNotReady", "Official server support is not ready yet. Add a custom server in Server."},
            {"app.modeUnavailable", "This mode is not available in the native client yet."},
            {"app.createRoomFailed", "Creating the room failed: "},
            {"app.noRoomId", "The server did not return a room id."},
            {"app.joinRoomFailed", "Joining the room failed: "},
            {"app.reconnecting", "Connection lost - reconnecting..."},
            {"app.noLongerInRoom", "You are no longer in this room."},
            {"app.roomGone", "The room no longer exists."},
            {"app.selectServer", "Select a server first (Server button)."},
            {"app.serverSignInFailed", "Server sign-in failed: "},
            {"settings.credits", "Credits"},
            {"settings.interfaceMods", "Interface mods"},
            {"settings.modes", "Modes"},
            {"settings.saveReplays", "Save replays locally"},
            {"settings.on", "On"},
            {"settings.off", "Off"},
            {"settings.searchMods", "Search mods"},
            {"settings.windowPosition", "Window position"},
            {"settings.windowCenter", "Centered"},
            {"settings.windowTop", "Top"},
            {"settings.deleteAccountToast", "Account deletion is not implemented yet."},
            {"settings.nativeClient", "Native C++ client"},
            {"bible.searchCards", "Search cards"},
            {"bible.noCards", "No cards found"},
        },
    },
    {
        "es",
        {
            {"server.title", "Servidor"},
            {"server.addTitle", "Añadir un servidor"},
            {"server.addButton", "Añadir"},
            {"server.remove", "Eliminar"},
            {"server.builtin", "Integrado"},
            {"server.close", "Cerrar"},
            {"server.namePh", "Nombre"},
            {"server.urlPh", "IP / dominio"},
            {"server.urlError", "La URL debe empezar con http:// o https://"},
            {"server.toast", "Servidor: "},
            {"app.connecting", "Conectando..."},
            {"app.signInFailed", "Error al iniciar sesión: "},
            {"app.officialSignInFailed", "Error al iniciar sesión en el servidor oficial: "},
            {"app.officialNotReady", "El soporte del servidor oficial aún no está listo. Añade un servidor personalizado en Servidor."},
            {"app.modeUnavailable", "Este modo aún no está disponible en el cliente nativo."},
            {"app.createRoomFailed", "Error al crear la sala: "},
            {"app.noRoomId", "El servidor no devolvió un ID de sala."},
            {"app.joinRoomFailed", "Error al unirse a la sala: "},
            {"app.reconnecting", "Conexión perdida - reconectando..."},
            {"app.noLongerInRoom", "Ya no estás en esta sala."},
            {"app.roomGone", "La sala ya no existe."},
            {"app.selectServer", "Selecciona primero un servidor (botón Servidor)."},
            {"app.serverSignInFailed", "Error al iniciar sesión en el servidor: "},
            {"settings.credits", "Créditos"},
            {"settings.interfaceMods", "Mods de interfaz"},
            {"settings.modes", "Modos"},
            {"settings.saveReplays", "Guardar repeticiones localmente"},
            {"settings.on", "Activado"},
            {"settings.off", "Desactivado"},
            {"settings.searchMods", "Buscar mods"},
            {"settings.windowPosition", "Posición de la ventana"},
            {"settings.windowCenter", "Centrada"},
            {"settings.windowTop", "Arriba"},
            {"settings.deleteAccountToast", "La eliminación de cuentas aún no está implementada."},
            {"settings.nativeClient", "Cliente nativo en C++"},
            {"bible.searchCards", "Buscar cartas"},
            {"bible.noCards", "No se encontraron cartas"},
        },
    },
    {
        "fr",
        {
            {"server.title", "Serveur"},
            {"server.addTitle", "Ajouter un serveur"},
            {"server.addButton", "Ajouter"},
            {"server.remove", "Retirer"},
            {"server.builtin", "Intégré"},
            {"server.close", "Fermer"},
            {"server.namePh", "Nom"},
            {"server.urlPh", "IP / domaine"},
            {"server.urlError", "L'URL doit commencer par http:// ou https://"},
            {"server.toast", "Serveur : "},
            {"app.connecting", "Connexion..."},
            {"app.signInFailed", "Échec de la connexion : "},
            {"app.officialSignInFailed", "Échec de la connexion au serveur officiel : "},
            {"app.officialNotReady", "La prise en charge du serveur officiel n'est pas encore prête. Ajoutez un serveur personnalisé dans Serveur."},
            {"app.modeUnavailable", "Ce mode n'est pas encore disponible dans le client natif."},
            {"app.createRoomFailed", "Échec de la création de la salle : "},
            {"app.noRoomId", "Le serveur n'a pas renvoyé d'identifiant de salle."},
            {"app.joinRoomFailed", "Échec pour rejoindre la salle : "},
            {"app.reconnecting", "Connexion perdue - reconnexion..."},
            {"app.noLongerInRoom", "Vous n'êtes plus dans cette salle."},
            {"app.roomGone", "La salle n'existe plus."},
            {"app.selectServer", "Sélectionnez d'abord un serveur (bouton Serveur)."},
            {"app.serverSignInFailed", "Échec de la connexion au serveur : "},
            {"settings.credits", "Crédits"},
            {"settings.interfaceMods", "Mods d'interface"},
            {"settings.modes", "Modes"},
            {"settings.saveReplays", "Enregistrer les rediffusions localement"},
            {"settings.on", "Activé"},
            {"settings.off", "Désactivé"},
            {"settings.searchMods", "Rechercher des mods"},
            {"settings.windowPosition", "Position de la fenêtre"},
            {"settings.windowCenter", "Centrée"},
            {"settings.windowTop", "En haut"},
            {"settings.deleteAccountToast", "La suppression de compte n'est pas encore implémentée."},
            {"settings.nativeClient", "Client natif en C++"},
            {"bible.searchCards", "Rechercher des cartes"},
            {"bible.noCards", "Aucune carte trouvée"},
        },
    },
    {
        "ja",
        {
            {"server.title", "サーバー"},
            {"server.addTitle", "サーバーを追加"},
            {"server.addButton", "追加"},
            {"server.remove", "削除"},
            {"server.builtin", "内蔵"},
            {"server.close", "閉じる"},
            {"server.namePh", "名前"},
            {"server.urlPh", "IP / ドメイン"},
            {"server.urlError", "URL は http:// または https:// で始まらなければなりません"},
            {"server.toast", "サーバー: "},
            {"app.connecting", "接続中..."},
            {"app.signInFailed", "ログインに失敗しました: "},
            {"app.officialSignInFailed", "公式サーバーへのログインに失敗しました: "},
            {"app.officialNotReady", "公式サーバーのサポートはまだ準備できていません。サーバーからカスタムサーバーを追加してください。"},
            {"app.modeUnavailable", "このモードはネイティブクライアントではまだ利用できません。"},
            {"app.createRoomFailed", "ルームの作成に失敗しました: "},
            {"app.noRoomId", "サーバーからルーム ID が返されませんでした。"},
            {"app.joinRoomFailed", "ルームへの参加に失敗しました: "},
            {"app.reconnecting", "接続が切れました。再接続しています..."},
            {"app.noLongerInRoom", "このルームにはもう参加していません。"},
            {"app.roomGone", "ルームは存在しません。"},
            {"app.selectServer", "まずサーバーを選択してください（サーバーボタン）。"},
            {"app.serverSignInFailed", "サーバーへのログインに失敗しました: "},
            {"settings.credits", "クレジット"},
            {"settings.interfaceMods", "インターフェイス mod"},
            {"settings.modes", "モード"},
            {"settings.saveReplays", "リプレイをローカルに保存"},
            {"settings.on", "オン"},
            {"settings.off", "オフ"},
            {"settings.searchMods", "mod を検索"},
            {"settings.windowPosition", "ウィンドウの位置"},
            {"settings.windowCenter", "中央"},
            {"settings.windowTop", "上部"},
            {"settings.deleteAccountToast", "アカウントの削除はまだ実装されていません。"},
            {"settings.nativeClient", "ネイティブ C++ クライアント"},
            {"bible.searchCards", "カードを検索"},
            {"bible.noCards", "カードが見つかりません"},
        },
    },
    {
        "ko",
        {
            {"server.title", "서버"},
            {"server.addTitle", "서버 추가"},
            {"server.addButton", "추가"},
            {"server.remove", "제거"},
            {"server.builtin", "내장"},
            {"server.close", "닫기"},
            {"server.namePh", "이름"},
            {"server.urlPh", "IP / 도메인"},
            {"server.urlError", "URL은 http:// 또는 https://로 시작해야 합니다"},
            {"server.toast", "서버: "},
            {"app.connecting", "연결 중..."},
            {"app.signInFailed", "로그인 실패: "},
            {"app.officialSignInFailed", "공식 서버 로그인 실패: "},
            {"app.officialNotReady", "공식 서버 지원이 아직 준비되지 않았습니다. 서버에서 맞춤 서버를 추가하세요."},
            {"app.modeUnavailable", "이 모드는 네이티브 클라이언트에서 아직 사용할 수 없습니다."},
            {"app.createRoomFailed", "방 만들기 실패: "},
            {"app.noRoomId", "서버가 방 ID를 반환하지 않았습니다."},
            {"app.joinRoomFailed", "방 입장 실패: "},
            {"app.reconnecting", "연결이 끊어졌습니다 - 다시 연결 중..."},
            {"app.noLongerInRoom", "더 이상 이 방에 있지 않습니다."},
            {"app.roomGone", "방이 더 이상 존재하지 않습니다."},
            {"app.selectServer", "먼저 서버를 선택하세요(서버 버튼)."},
            {"app.serverSignInFailed", "서버 로그인 실패: "},
            {"settings.credits", "크레딧"},
            {"settings.interfaceMods", "인터페이스 모드"},
            {"settings.modes", "모드"},
            {"settings.saveReplays", "리플레이를 로컬에 저장"},
            {"settings.on", "켜짐"},
            {"settings.off", "꺼짐"},
            {"settings.searchMods", "모드 검색"},
            {"settings.windowPosition", "창 위치"},
            {"settings.windowCenter", "가운데"},
            {"settings.windowTop", "위쪽"},
            {"settings.deleteAccountToast", "계정 삭제는 아직 구현되지 않았습니다."},
            {"settings.nativeClient", "네이티브 C++ 클라이언트"},
            {"bible.searchCards", "카드 검색"},
            {"bible.noCards", "카드를 찾을 수 없습니다"},
        },
    },
    {
        "pt",
        {
            {"server.title", "Servidor"},
            {"server.addTitle", "Adicionar um servidor"},
            {"server.addButton", "Adicionar"},
            {"server.remove", "Remover"},
            {"server.builtin", "Integrado"},
            {"server.close", "Fechar"},
            {"server.namePh", "Nome"},
            {"server.urlPh", "IP / domínio"},
            {"server.urlError", "O URL deve começar com http:// ou https://"},
            {"server.toast", "Servidor: "},
            {"app.connecting", "Conectando..."},
            {"app.signInFailed", "Falha no login: "},
            {"app.officialSignInFailed", "Falha no login no servidor oficial: "},
            {"app.officialNotReady", "O suporte ao servidor oficial ainda não está pronto. Adicione um servidor personalizado em Servidor."},
            {"app.modeUnavailable", "Este modo ainda não está disponível no cliente nativo."},
            {"app.createRoomFailed", "Falha ao criar a sala: "},
            {"app.noRoomId", "O servidor não retornou um ID de sala."},
            {"app.joinRoomFailed", "Falha ao entrar na sala: "},
            {"app.reconnecting", "Conexão perdida - reconectando..."},
            {"app.noLongerInRoom", "Você não está mais nesta sala."},
            {"app.roomGone", "A sala não existe mais."},
            {"app.selectServer", "Selecione primeiro um servidor (botão Servidor)."},
            {"app.serverSignInFailed", "Falha no login no servidor: "},
            {"settings.credits", "Créditos"},
            {"settings.interfaceMods", "Mods de interface"},
            {"settings.modes", "Modos"},
            {"settings.saveReplays", "Salvar repetições localmente"},
            {"settings.on", "Ativado"},
            {"settings.off", "Desativado"},
            {"settings.searchMods", "Buscar mods"},
            {"settings.windowPosition", "Posição da janela"},
            {"settings.windowCenter", "Centralizado"},
            {"settings.windowTop", "Topo"},
            {"settings.deleteAccountToast", "A exclusão de conta ainda não foi implementada."},
            {"settings.nativeClient", "Cliente nativo em C++"},
            {"bible.searchCards", "Buscar cartas"},
            {"bible.noCards", "Nenhuma carta encontrada"},
        },
    },
    {
        "pt-PT",
        {
            {"server.title", "Servidor"},
            {"server.addTitle", "Adicionar um servidor"},
            {"server.addButton", "Adicionar"},
            {"server.remove", "Remover"},
            {"server.builtin", "Integrado"},
            {"server.close", "Fechar"},
            {"server.namePh", "Nome"},
            {"server.urlPh", "IP / domínio"},
            {"server.urlError", "O URL tem de começar por http:// ou https://"},
            {"server.toast", "Servidor: "},
            {"app.connecting", "A ligar..."},
            {"app.signInFailed", "Falha no início de sessão: "},
            {"app.officialSignInFailed", "Falha no início de sessão no servidor oficial: "},
            {"app.officialNotReady", "O suporte ao servidor oficial ainda não está pronto. Adicione um servidor personalizado em Servidor."},
            {"app.modeUnavailable", "Este modo ainda não está disponível no cliente nativo."},
            {"app.createRoomFailed", "Falha ao criar a sala: "},
            {"app.noRoomId", "O servidor não devolveu um ID de sala."},
            {"app.joinRoomFailed", "Falha ao entrar na sala: "},
            {"app.reconnecting", "Ligação perdida - a religar..."},
            {"app.noLongerInRoom", "Já não está nesta sala."},
            {"app.roomGone", "A sala já não existe."},
            {"app.selectServer", "Selecionar primeiro um servidor (botão Servidor)."},
            {"app.serverSignInFailed", "Falha no início de sessão no servidor: "},
            {"settings.credits", "Créditos"},
            {"settings.interfaceMods", "Mods de interface"},
            {"settings.modes", "Modos"},
            {"settings.saveReplays", "Guardar repetições localmente"},
            {"settings.on", "Ativado"},
            {"settings.off", "Desativado"},
            {"settings.searchMods", "Pesquisar mods"},
            {"settings.windowPosition", "Posição da janela"},
            {"settings.windowCenter", "Centrado"},
            {"settings.windowTop", "Topo"},
            {"settings.deleteAccountToast", "A eliminação de conta ainda não foi implementada."},
            {"settings.nativeClient", "Cliente nativo em C++"},
            {"bible.searchCards", "Pesquisar cartas"},
            {"bible.noCards", "Nenhuma carta encontrada"},
        },
    },
    {
        "ru",
        {
            {"server.title", "Сервер"},
            {"server.addTitle", "Добавить сервер"},
            {"server.addButton", "Добавить"},
            {"server.remove", "Удалить"},
            {"server.builtin", "Встроенный"},
            {"server.close", "Закрыть"},
            {"server.namePh", "Название"},
            {"server.urlPh", "IP / домен"},
            {"server.urlError", "URL должен начинаться с http:// или https://"},
            {"server.toast", "Сервер: "},
            {"app.connecting", "Подключение..."},
            {"app.signInFailed", "Ошибка входа: "},
            {"app.officialSignInFailed", "Ошибка входа на официальный сервер: "},
            {"app.officialNotReady", "Поддержка официального сервера ещё не готова. Добавьте пользовательский сервер в разделе «Сервер»."},
            {"app.modeUnavailable", "Этот режим ещё недоступен в нативном клиенте."},
            {"app.createRoomFailed", "Не удалось создать комнату: "},
            {"app.noRoomId", "Сервер не вернул ID комнаты."},
            {"app.joinRoomFailed", "Не удалось войти в комнату: "},
            {"app.reconnecting", "Соединение потеряно - переподключение..."},
            {"app.noLongerInRoom", "Вы больше не в этой комнате."},
            {"app.roomGone", "Комната больше не существует."},
            {"app.selectServer", "Сначала выберите сервер (кнопка «Сервер»)."},
            {"app.serverSignInFailed", "Ошибка входа на сервер: "},
            {"settings.credits", "Авторы"},
            {"settings.interfaceMods", "Интерфейсные моды"},
            {"settings.modes", "Режимы"},
            {"settings.saveReplays", "Сохранять повторы локально"},
            {"settings.on", "Вкл"},
            {"settings.off", "Выкл"},
            {"settings.searchMods", "Поиск модов"},
            {"settings.windowPosition", "Положение окна"},
            {"settings.windowCenter", "По центру"},
            {"settings.windowTop", "Сверху"},
            {"settings.deleteAccountToast", "Удаление аккаунта ещё не реализовано."},
            {"settings.nativeClient", "Нативный клиент на C++"},
            {"bible.searchCards", "Поиск карт"},
            {"bible.noCards", "Карты не найдены"},
        },
    },
    {
        "tr",
        {
            {"server.title", "Sunucu"},
            {"server.addTitle", "Sunucu ekle"},
            {"server.addButton", "Ekle"},
            {"server.remove", "Kaldır"},
            {"server.builtin", "Yerleşik"},
            {"server.close", "Kapat"},
            {"server.namePh", "Ad"},
            {"server.urlPh", "IP / alan adı"},
            {"server.urlError", "URL http:// veya https:// ile başlamalıdır"},
            {"server.toast", "Sunucu: "},
            {"app.connecting", "Bağlanılıyor..."},
            {"app.signInFailed", "Oturum açma başarısız: "},
            {"app.officialSignInFailed", "Resmî sunucuda oturum açma başarısız: "},
            {"app.officialNotReady", "Resmî sunucu desteği henüz hazır değil. Sunucu bölümünden özel bir sunucu ekleyin."},
            {"app.modeUnavailable", "Bu mod yerli istemcide henüz kullanılamıyor."},
            {"app.createRoomFailed", "Oda oluşturulamadı: "},
            {"app.noRoomId", "Sunucu bir oda kimliği döndürmedi."},
            {"app.joinRoomFailed", "Odaya katılınamadı: "},
            {"app.reconnecting", "Bağlantı koptu - yeniden bağlanılıyor..."},
            {"app.noLongerInRoom", "Artık bu odada değilsiniz."},
            {"app.roomGone", "Oda artık mevcut değil."},
            {"app.selectServer", "Önce bir sunucu seçin (Sunucu düğmesi)."},
            {"app.serverSignInFailed", "Sunucuda oturum açma başarısız: "},
            {"settings.credits", "Kredi"},
            {"settings.interfaceMods", "Arayüz modları"},
            {"settings.modes", "Modlar"},
            {"settings.saveReplays", "Tekrarları yerel olarak kaydet"},
            {"settings.on", "Açık"},
            {"settings.off", "Kapalı"},
            {"settings.searchMods", "Mod ara"},
            {"settings.windowPosition", "Pencere konumu"},
            {"settings.windowCenter", "Ortalı"},
            {"settings.windowTop", "Üst"},
            {"settings.deleteAccountToast", "Hesap silme henüz uygulanmadı."},
            {"settings.nativeClient", "Yerli C++ istemcisi"},
            {"bible.searchCards", "Kart ara"},
            {"bible.noCards", "Kart bulunamadı"},
        },
    },
    {
        "zh-hans",
        {
            {"server.title", "服务器"},
            {"server.addTitle", "添加服务器"},
            {"server.addButton", "添加"},
            {"server.remove", "删除"},
            {"server.builtin", "内置"},
            {"server.close", "关闭"},
            {"server.namePh", "名称"},
            {"server.urlPh", "IP / 域名"},
            {"server.urlError", "URL 必须以 http:// 或 https:// 开头"},
            {"server.toast", "服务器："},
            {"app.connecting", "正在连接..."},
            {"app.signInFailed", "登录失败："},
            {"app.officialSignInFailed", "官方服务器登录失败："},
            {"app.officialNotReady", "官方服务器支持尚未就绪。请在服务器中添加自定义服务器。"},
            {"app.modeUnavailable", "此模式在原生客户端中尚不可用。"},
            {"app.createRoomFailed", "创建房间失败："},
            {"app.noRoomId", "服务器未返回房间 ID。"},
            {"app.joinRoomFailed", "加入房间失败："},
            {"app.reconnecting", "连接丢失 - 正在重新连接..."},
            {"app.noLongerInRoom", "您已不在此房间中。"},
            {"app.roomGone", "该房间已不存在。"},
            {"app.selectServer", "请先选择服务器（服务器按钮）。"},
            {"app.serverSignInFailed", "服务器登录失败："},
            {"settings.credits", "制作名单"},
            {"settings.interfaceMods", "界面模组"},
            {"settings.modes", "模式"},
            {"settings.saveReplays", "在本地保存回放"},
            {"settings.on", "开"},
            {"settings.off", "关"},
            {"settings.searchMods", "搜索模组"},
            {"settings.windowPosition", "窗口位置"},
            {"settings.windowCenter", "居中"},
            {"settings.windowTop", "顶部"},
            {"settings.deleteAccountToast", "删除帐户功能尚未实现。"},
            {"settings.nativeClient", "原生 C++ 客户端"},
            {"bible.searchCards", "搜索卡牌"},
            {"bible.noCards", "未找到卡牌"},
        },
    },
    {
        "zh-hant",
        {
            {"server.title", "伺服器"},
            {"server.addTitle", "新增伺服器"},
            {"server.addButton", "新增"},
            {"server.remove", "移除"},
            {"server.builtin", "內建"},
            {"server.close", "關閉"},
            {"server.namePh", "名稱"},
            {"server.urlPh", "IP / 網域"},
            {"server.urlError", "URL 必須以 http:// 或 https:// 開頭"},
            {"server.toast", "伺服器："},
            {"app.connecting", "正在連線..."},
            {"app.signInFailed", "登入失敗："},
            {"app.officialSignInFailed", "官方伺服器登入失敗："},
            {"app.officialNotReady", "官方版本伺服器支援尚未就緒。請在伺服器中新增自訂伺服器。"},
            {"app.modeUnavailable", "此模式在原生用戶端中尚不可用。"},
            {"app.createRoomFailed", "建立房間失敗："},
            {"app.noRoomId", "伺服器未回傳房間 ID。"},
            {"app.joinRoomFailed", "加入房間失敗："},
            {"app.reconnecting", "連線中斷 - 正在重新連線..."},
            {"app.noLongerInRoom", "您已不在此房間中。"},
            {"app.roomGone", "該房間已不存在。"},
            {"app.selectServer", "請先選擇伺服器（伺服器按鈕）。"},
            {"app.serverSignInFailed", "伺服器登入失敗："},
            {"settings.credits", "製作名單"},
            {"settings.interfaceMods", "介面模組"},
            {"settings.modes", "模式"},
            {"settings.saveReplays", "在本機儲存重播"},
            {"settings.on", "開"},
            {"settings.off", "關"},
            {"settings.searchMods", "搜尋模組"},
            {"settings.windowPosition", "视窗位置"},
            {"settings.windowCenter", "置中"},
            {"settings.windowTop", "顶部"},
            {"settings.deleteAccountToast", "刪除帳號功能尚未實作。"},
            {"settings.nativeClient", "原生 C++ 用戶端"},
            {"bible.searchCards", "搜尋卡牌"},
            {"bible.noCards", "找不到卡牌"},
        },
    },
};

static const std::map<std::string, std::map<std::string, const char*>> kNativeTexts2 = {
    {"en", {{"app.privacy1", "This app does not collect, transmit or sell any personal data of its own. It has no analytics, trackers or accounts of its own."},
            {"app.privacy2", "Your settings and the anonymous account tokens for the servers you use are stored only on this device. When you select a server, the app connects to godfield.net or to your chosen custom server; those servers receive your IP address and what playing needs (your prophet name and your room and battle actions) under their own privacy policies, so please review theirs before playing."},
            {"app.privacy3", "God Field is a fan project by its players. This app is not affiliated with Guuji, Ami or godfield.net."},
            {"credits.assetsNote", "God Field artwork, music, sounds and texts belong to their authors. This client is an unofficial fan project."}}},
    {"es", {{"app.privacy1", "Esta aplicación no recopila, transmite ni vende ningún dato personal propio. No tiene analíticas, rastreadores ni cuentas propias."},
            {"app.privacy2", "Tu configuración y los tokens anónimos de las cuentas de los servidores que usas se guardan solo en este dispositivo. Cuando seleccionas un servidor, la aplicación se conecta a godfield.net o al servidor personalizado que elijas; esos servidores reciben tu dirección IP y lo necesario para jugar (tu nombre de profeta y tus acciones en salas y batallas) según sus propias políticas de privacidad, así que revísalas antes de jugar."},
            {"app.privacy3", "God Field es un proyecto fan de sus jugadores. Esta aplicación no está afiliada a Guuji, Ami ni a godfield.net."},
            {"credits.assetsNote", "Las ilustraciones, la música, los sonidos y los textos de God Field pertenecen a sus autores. Este cliente es un proyecto fan no oficial."}}},
    {"fr", {{"app.privacy1", "Cette application ne collecte, ne transmet ni ne vend aucune donnée personnelle qui lui soit propre. Elle n'a ni analytique, ni traceurs, ni comptes propres."},
            {"app.privacy2", "Vos réglages et les jetons de compte anonyme des serveurs que vous utilisez ne sont stockés que sur cet appareil. Quand vous sélectionnez un serveur, l'application se connecte à godfield.net ou au serveur personnalisé de votre choix ; ces serveurs reçoivent votre adresse IP et ce qui est nécessaire pour jouer (votre nom de prophète et vos actions en salle et en combat) selon leurs propres politiques de confidentialité, veuillez les consulter avant de jouer."},
            {"app.privacy3", "God Field est un projet fan de ses joueurs. Cette application n'est affiliée ni à Guuji, ni à Ami, ni à godfield.net."},
            {"credits.assetsNote", "Les illustrations, la musique, les sons et les textes de God Field appartiennent à leurs auteurs. Ce client est un projet fan non officiel."}}},
    {"ja", {{"app.privacy1", "このアプリ自体が個人データを収集、送信、販売することはありません。アプリ自身の解析、トラッカー、アカウントはありません。"},
            {"app.privacy2", "設定と、使用するサーバーごとの匿名アカウントトークンはこの端末にのみ保存されます。サーバーを選択すると、アプリは godfield.net または選択したカスタムサーバーに接続します。それらのサーバーはあなたの IP アドレスと、プレイに必要な情報（預言者名、ルームやバトルの操作）を受け取り、それぞれのプライバシーポリシーが適用されますので、プレイ前にご確認ください。"},
            {"app.privacy3", "God Field はプレイヤーによるファンプロジェクトです。このアプリは Guuji、Ami、godfield.net とは関係ありません。"},
            {"credits.assetsNote", "God Field のアートワーク、音楽、効果音、テキストは各作者に帰属します。このクライアントは非公式のファンプロジェクトです。"}}},
    {"ko", {{"app.privacy1", "이 앱은 자체적으로 개인정보를 수집, 전송 또는 판매하지 않습니다. 자체 분석, 추적기 또는 계정이 없습니다."},
            {"app.privacy2", "설정과 사용하는 서버의 익명 계정 토큰은 이 기기에만 저장됩니다. 서버를 선택하면 앱은 godfield.net 또는 선택한 맞춤 서버에 연결됩니다. 해당 서버는 귀하의 IP 주소와 플레이에 필요한 정보(예언자 이름, 방과 전투 행동)를 자체 개인정보처리방침에 따라 수신하므로, 플레이 전에 확인하세요."},
            {"app.privacy3", "God Field는 플레이어들의 팬 프로젝트입니다. 이 앱은 Guuji, Ami, godfield.net과 관련이 없습니다."},
            {"credits.assetsNote", "God Field의 아트워크, 음악, 소리, 텍스트는 각 저작자에게 귀속됩니다. 이 클라이언트는 비공식 팬 프로젝트입니다."}}},
    {"pt", {{"app.privacy1", "Este aplicativo não coleta, transmite ou vende nenhum dado pessoal próprio. Ele não tem análises, rastreadores nem contas próprias."},
            {"app.privacy2", "Suas configurações e os tokens anônimos das contas dos servidores que você usa são armazenados apenas neste dispositivo. Quando você seleciona um servidor, o aplicativo se conecta ao godfield.net ou ao servidor personalizado escolhido; esses servidores recebem seu endereço IP e o necessário para jogar (seu nome de profeta e suas ações em salas e batalhas) sob suas próprias políticas de privacidade, então leia-as antes de jogar."},
            {"app.privacy3", "God Field é um projeto de fãs de seus jogadores. Este aplicativo não é afiliado a Guuji, Ami ou godfield.net."},
            {"credits.assetsNote", "As ilustrações, músicas, sons e textos de God Field pertencem aos seus autores. Este cliente é um projeto de fãs não oficial."}}},
    {"ru", {{"app.privacy1", "Это приложение не собирает, не передаёт и не продаёт никакие персональные данные от своего имени. У него нет аналитики, трекеров или собственных аккаунтов."},
            {"app.privacy2", "Ваши настройки и анонимные токены аккаунтов используемых серверов хранятся только на этом устройстве. Когда вы выбираете сервер, приложение подключается к godfield.net или к выбранному вами пользовательскому серверу; эти серверы получают ваш IP-адрес и данные, необходимые для игры (имя пророка и ваши действия в комнатах и боях), в соответствии с их собственными политиками конфиденциальности - ознакомьтесь с ними перед игрой."},
            {"app.privacy3", "God Field - фан-проект его игроков. Это приложение не связано с Guuji, Ami или godfield.net."},
            {"credits.assetsNote", "Иллюстрации, музыка, звуки и тексты God Field принадлежат их авторам. Этот клиент - неофициальный фан-проект."}}},
    {"tr", {{"app.privacy1", "Bu uygulama kendisine ait hiçbir kişisel veriyi toplamaz, iletmez veya satmaz. Kendi analizleri, izleyicileri veya hesapları yoktur."},
            {"app.privacy2", "Ayarlarınız ve kullandığınız sunucuların anonim hesap belirteçleri yalnızca bu cihazda saklanır. Bir sunucu seçtiğinizde uygulama godfield.net adresine veya seçtiğiniz özel sunucuya bağlanır; bu sunucular IP adresinizi ve oynamak için gerekenleri (peygamber adınız ile oda ve savaş eylemleriniz) kendi gizlilik politikaları kapsamında alır, lütfen oynamadan önce onları inceleyin."},
            {"app.privacy3", "God Field, oyuncularının bir hayran projesidir. Bu uygulama Guuji, Ami veya godfield.net ile ilişkili değildir."},
            {"credits.assetsNote", "God Field çizimleri, müziği, sesleri ve metinleri yazarlarına aittir. Bu istemci resmî olmayan bir hayran projesidir."}}},
    {"zh-hans", {{"app.privacy1", "本应用不收集、传输或出售任何自身个人数据。它没有自己的分析、跟踪器或账户。"},
            {"app.privacy2", "您的设置和所用服务器的匿名账户令牌仅存储在本设备上。当您选择服务器时，应用会连接到 godfield.net 或您选择的自定义服务器；这些服务器会收到您的 IP 地址和游戏所需的数据（您的先知名称以及房间和战斗操作），受其各自隐私政策的约束，请在游玩前查阅。"},
            {"app.privacy3", "God Field 是玩家们的同人项目。本应用与 Guuji、Ami 或 godfield.net 无隶属关系。"},
            {"credits.assetsNote", "God Field 的美术、音乐、音效和文本归其作者所有。本客户端是非官方同人项目。"}}},
    {"zh-hant", {{"app.privacy1", "本應用不收集、傳輸或出售任何自身個人資料。它沒有自己的分析、追蹤器或帳戶。"},
            {"app.privacy2", "您的設定和所用伺服器的匿名帳戶權杖僅儲存在本裝置上。當您選擇伺服器時，應用會連線到 godfield.net 或您選擇的自訂伺服器；這些伺服器會收到您的 IP 位址和遊戲所需的資料（您的先知名稱以及房間和戰鬥操作），受其各自隱私權政策約束，請在遊玩前查閱。"},
            {"app.privacy3", "God Field 是玩家們的同人專案。本應用與 Guuji、Ami 或 godfield.net 無隸屬關係。"},
            {"credits.assetsNote", "God Field 的美術、音樂、音效和文字歸其作者所有。本用戶端是非官方同人專案。"}}},
};

static const std::map<std::string, std::map<std::string, const char*>> kNativeTexts3 = {
    {"en", {{"settings.copyAccount", "Copy account"}, {"settings.copyAccountHint", "Double-click to select all, then Ctrl+C - or use the Copy button."}, {"settings.exportAccount", "Export account"}, {"settings.importAccount", "Import account"}, {"settings.importFromFile", "Import from file..."}, {"settings.pasteAccountPh", "Paste account JSON"}, {"settings.accountCopied", "Account copied to clipboard."}, {"settings.accountDownloaded", "Account file saved."}, {"settings.accountImported", "Account imported."}, {"settings.accountImportFailed", "Could not import that account."}, {"settings.noAccount", "No account yet - connect to a server first."}, {"replays.title", "Replays"}, {"replays.play", "Play"}, {"replays.delete", "Delete"}, {"replays.openFile", "Open file..."}, {"replays.save", "Save replay"}, {"replays.saved", "Replay saved."}, {"replays.empty", "No saved replays yet."}, {"replays.loadError", "Could not open that replay file."}, {"replays.serverSection", "On this server"}, {"replays.localSection", "Saved on this PC"}, {"replays.allGames", "All games"}, {"replays.myGames", "My games"}, {"replays.loadMore", "Load more"}, {"replays.export", "Export"}, {"replays.watchAgain", "Replay"}, {"replays.noHand", "No hand"}, {"replays.whoseHand", "Whose hand"}}},
    {"es", {{"settings.copyAccount", "Copiar cuenta"}, {"settings.copyAccountHint", "Haz doble clic para seleccionar todo y luego Ctrl+C, o usa el botón Copiar."}, {"settings.exportAccount", "Exportar cuenta"}, {"settings.importAccount", "Importar cuenta"}, {"settings.importFromFile", "Importar desde archivo..."}, {"settings.pasteAccountPh", "Pega el JSON de la cuenta"}, {"settings.accountCopied", "Cuenta copiada al portapapeles."}, {"settings.accountDownloaded", "Archivo de cuenta guardado."}, {"settings.accountImported", "Cuenta importada."}, {"settings.accountImportFailed", "No se pudo importar esa cuenta."}, {"settings.noAccount", "Aún no hay cuenta: conéctate primero a un servidor."}, {"replays.title", "Repeticiones"}, {"replays.play", "Reproducir"}, {"replays.delete", "Eliminar"}, {"replays.openFile", "Abrir archivo..."}, {"replays.save", "Guardar repetición"}, {"replays.saved", "Repetición guardada."}, {"replays.empty", "Aún no hay repeticiones guardadas."}, {"replays.loadError", "No se pudo abrir ese archivo de repetición."}, {"replays.serverSection", "En este servidor"}, {"replays.localSection", "Guardado en este PC"}, {"replays.allGames", "Todas las partidas"}, {"replays.myGames", "Mis partidas"}, {"replays.loadMore", "Cargar más"}, {"replays.export", "Exportar"}, {"replays.watchAgain", "Repetición"}, {"replays.noHand", "Sin mano"}, {"replays.whoseHand", "Qué mano mostrar"}}},
    {"fr", {{"settings.copyAccount", "Copier le compte"}, {"settings.copyAccountHint", "Double-cliquez pour tout sélectionner, puis Ctrl+C - ou utilisez le bouton Copier."}, {"settings.exportAccount", "Exporter le compte"}, {"settings.importAccount", "Importer le compte"}, {"settings.importFromFile", "Importer depuis un fichier..."}, {"settings.pasteAccountPh", "Collez le JSON du compte"}, {"settings.accountCopied", "Compte copié dans le presse-papiers."}, {"settings.accountDownloaded", "Fichier de compte enregistré."}, {"settings.accountImported", "Compte importé."}, {"settings.accountImportFailed", "Impossible d'importer ce compte."}, {"settings.noAccount", "Pas encore de compte - connectez-vous d'abord à un serveur."}, {"replays.title", "Rejoues"}, {"replays.play", "Lire"}, {"replays.delete", "Supprimer"}, {"replays.openFile", "Ouvrir un fichier..."}, {"replays.save", "Enregistrer la rejoue"}, {"replays.saved", "Rejoue enregistrée."}, {"replays.empty", "Aucune rejoue enregistrée pour le moment."}, {"replays.loadError", "Impossible d'ouvrir ce fichier de rejoue."}, {"replays.serverSection", "Sur ce serveur"}, {"replays.localSection", "Enregistré sur cet ordinateur"}, {"replays.allGames", "Toutes les parties"}, {"replays.myGames", "Mes parties"}, {"replays.loadMore", "Charger plus"}, {"replays.export", "Exporter"}, {"replays.watchAgain", "Rejouer"}, {"replays.noHand", "Aucune main"}, {"replays.whoseHand", "Quelle main afficher"}}},
    {"ja", {{"settings.copyAccount", "アカウントをコピー"}, {"settings.copyAccountHint", "ダブルクリックで全選択してから Ctrl+C、またはコピーボタンを使用してください。"}, {"settings.exportAccount", "アカウントをエクスポート"}, {"settings.importAccount", "アカウントをインポート"}, {"settings.importFromFile", "ファイルからインポート..."}, {"settings.pasteAccountPh", "アカウント JSON を貼り付け"}, {"settings.accountCopied", "アカウントをクリップボードにコピーしました。"}, {"settings.accountDownloaded", "アカウントファイルを保存しました。"}, {"settings.accountImported", "アカウントをインポートしました。"}, {"settings.accountImportFailed", "そのアカウントをインポートできませんでした。"}, {"settings.noAccount", "アカウントがまだありません。まずサーバーに接続してください。"}, {"replays.title", "リプレイ"}, {"replays.play", "再生"}, {"replays.delete", "削除"}, {"replays.openFile", "ファイルを開く..."}, {"replays.save", "リプレイを保存"}, {"replays.saved", "リプレイを保存しました。"}, {"replays.empty", "保存されたリプレイはまだありません。"}, {"replays.loadError", "そのリプレイファイルを開けませんでした。"}, {"replays.serverSection", "このサーバー上"}, {"replays.localSection", "このPCに保存済み"}, {"replays.allGames", "すべてのゲーム"}, {"replays.myGames", "私のゲーム"}, {"replays.loadMore", "さらに読み込む"}, {"replays.export", "エクスポート"}, {"replays.watchAgain", "リプレイ"}, {"replays.noHand", "手なし"}, {"replays.whoseHand", "手を表示"}}},
    {"ko", {{"settings.copyAccount", "계정 복사"}, {"settings.copyAccountHint", "더블 클릭으로 모두 선택한 후 Ctrl+C를 누르거나 복사 버튼을 사용하세요."}, {"settings.exportAccount", "계정 내보내기"}, {"settings.importAccount", "계정 가져오기"}, {"settings.importFromFile", "파일에서 가져오기..."}, {"settings.pasteAccountPh", "계정 JSON 붙여넣기"}, {"settings.accountCopied", "계정이 클립보드에 복사되었습니다."}, {"settings.accountDownloaded", "계정 파일이 저장되었습니다."}, {"settings.accountImported", "계정을 가져왔습니다."}, {"settings.accountImportFailed", "해당 계정을 가져올 수 없습니다."}, {"settings.noAccount", "아직 계정이 없습니다 - 먼저 서버에 연결하세요."}, {"replays.title", "리플레이"}, {"replays.play", "재생"}, {"replays.delete", "삭제"}, {"replays.openFile", "파일 열기..."}, {"replays.save", "리플레이 저장"}, {"replays.saved", "리플레이가 저장되었습니다."}, {"replays.empty", "저장된 리플레이가 아직 없습니다."}, {"replays.loadError", "해당 리플레이 파일을 열 수 없습니다."}, {"replays.serverSection", "이 서버에서"}, {"replays.localSection", "이 PC에 저장됨"}, {"replays.allGames", "모든 게임"}, {"replays.myGames", "내 게임"}, {"replays.loadMore", "더 불러오기"}, {"replays.export", "내보내기"}, {"replays.watchAgain", "리플레이"}, {"replays.noHand", "손 없음"}, {"replays.whoseHand", "표시할 손"}}},
    {"pt", {{"settings.copyAccount", "Copiar conta"}, {"settings.copyAccountHint", "Clique duas vezes para selecionar tudo e depois Ctrl+C - ou use o botão Copiar."}, {"settings.exportAccount", "Exportar conta"}, {"settings.importAccount", "Importar conta"}, {"settings.importFromFile", "Importar de arquivo..."}, {"settings.pasteAccountPh", "Cole o JSON da conta"}, {"settings.accountCopied", "Conta copiada para a área de transferência."}, {"settings.accountDownloaded", "Arquivo da conta salvo."}, {"settings.accountImported", "Conta importada."}, {"settings.accountImportFailed", "Não foi possível importar essa conta."}, {"settings.noAccount", "Ainda sem conta - conecte-se primeiro a um servidor."}, {"replays.title", "Replays"}, {"replays.play", "Reproduzir"}, {"replays.delete", "Excluir"}, {"replays.openFile", "Abrir arquivo..."}, {"replays.save", "Salvar replay"}, {"replays.saved", "Replay salvo."}, {"replays.empty", "Nenhum replay salvo ainda."}, {"replays.loadError", "Não foi possível abrir esse arquivo de replay."}, {"replays.serverSection", "Neste servidor"}, {"replays.localSection", "Salvo neste PC"}, {"replays.allGames", "Todos os jogos"}, {"replays.myGames", "Meus jogos"}, {"replays.loadMore", "Carregar mais"}, {"replays.export", "Exportar"}, {"replays.watchAgain", "Replay"}, {"replays.noHand", "Sem mão"}, {"replays.whoseHand", "Mão de quem"}}},
    {"ru", {{"settings.copyAccount", "Копировать аккаунт"}, {"settings.copyAccountHint", "Дважды щелкните, чтобы выделить всё, затем Ctrl+C - или используйте кнопку копирования."}, {"settings.exportAccount", "Экспортировать аккаунт"}, {"settings.importAccount", "Импортировать аккаунт"}, {"settings.importFromFile", "Импортировать из файла..."}, {"settings.pasteAccountPh", "Вставьте JSON аккаунта"}, {"settings.accountCopied", "Аккаунт скопирован в буфер обмена."}, {"settings.accountDownloaded", "Файл аккаунта сохранён."}, {"settings.accountImported", "Аккаунт импортирован."}, {"settings.accountImportFailed", "Не удалось импортировать этот аккаунт."}, {"settings.noAccount", "Аккаунта ещё нет - сначала подключитесь к серверу."}, {"replays.title", "Повторы"}, {"replays.play", "Играть"}, {"replays.delete", "Удалить"}, {"replays.openFile", "Открыть файл..."}, {"replays.save", "Сохранить повтор"}, {"replays.saved", "Повтор сохранён."}, {"replays.empty", "Сохранённых повторов пока нет."}, {"replays.loadError", "Не удалось открыть этот файл повтора."}, {"replays.serverSection", "На этом сервере"}, {"replays.localSection", "Сохранено на этом ПК"}, {"replays.allGames", "Все игры"}, {"replays.myGames", "Мои игры"}, {"replays.loadMore", "Загрузить ещё"}, {"replays.export", "Экспорт"}, {"replays.watchAgain", "Повтор"}, {"replays.noHand", "Без руки"}, {"replays.whoseHand", "Чья рука"}}},
    {"tr", {{"settings.copyAccount", "Hesabı kopyala"}, {"settings.copyAccountHint", "Tümünü seçmek için çift tıklayın, sonra Ctrl+C - veya Kopyala düğmesini kullanın."}, {"settings.exportAccount", "Hesabı dışa aktar"}, {"settings.importAccount", "Hesabı içe aktar"}, {"settings.importFromFile", "Dosyadan içe aktar..."}, {"settings.pasteAccountPh", "Hesap JSON'unu yapıştırın"}, {"settings.accountCopied", "Hesap panoya kopyalandı."}, {"settings.accountDownloaded", "Hesap dosyası kaydedildi."}, {"settings.accountImported", "Hesap içe aktarıldı."}, {"settings.accountImportFailed", "Bu hesap içe aktarılamadı."}, {"settings.noAccount", "Henüz hesap yok - önce bir sunucuya bağlanın."}, {"replays.title", "Tekrarlar"}, {"replays.play", "Oynat"}, {"replays.delete", "Sil"}, {"replays.openFile", "Dosya aç..."}, {"replays.save", "Tekrarı kaydet"}, {"replays.saved", "Tekrar kaydedildi."}, {"replays.empty", "Henüz kaydedilmiş tekrar yok."}, {"replays.loadError", "Bu tekrar dosyası açılamadı."}, {"replays.serverSection", "Bu sunucuda"}, {"replays.localSection", "Bu bilgisayarda kayıtlı"}, {"replays.allGames", "Tüm oyunlar"}, {"replays.myGames", "Oyunlarım"}, {"replays.loadMore", "Daha fazla yükle"}, {"replays.export", "Dışa aktar"}, {"replays.watchAgain", "Tekrar"}, {"replays.noHand", "El yok"}, {"replays.whoseHand", "Hangi el"}}},
    {"zh-hans", {{"settings.copyAccount", "复制账户"}, {"settings.copyAccountHint", "双击全选，然后按 Ctrl+C - 或使用复制按钮。"}, {"settings.exportAccount", "导出账户"}, {"settings.importAccount", "导入账户"}, {"settings.importFromFile", "从文件导入..."}, {"settings.pasteAccountPh", "粘贴账户 JSON"}, {"settings.accountCopied", "账户已复制到剪贴板。"}, {"settings.accountDownloaded", "账户文件已保存。"}, {"settings.accountImported", "账户已导入。"}, {"settings.accountImportFailed", "无法导入该账户。"}, {"settings.noAccount", "尚无账户 - 请先连接到服务器。"}, {"replays.title", "回放"}, {"replays.play", "播放"}, {"replays.delete", "删除"}, {"replays.openFile", "打开文件..."}, {"replays.save", "保存回放"}, {"replays.saved", "回放已保存。"}, {"replays.empty", "尚无已保存的回放。"}, {"replays.loadError", "无法打开该回放文件。"}, {"replays.serverSection", "在此服务器上"}, {"replays.localSection", "保存在此电脑"}, {"replays.allGames", "所有对局"}, {"replays.myGames", "我的对局"}, {"replays.loadMore", "加载更多"}, {"replays.export", "导出"}, {"replays.watchAgain", "回放"}, {"replays.noHand", "无手牌"}, {"replays.whoseHand", "显示谁的手牌"}}},
    {"zh-hant", {{"settings.copyAccount", "複製帳戶"}, {"settings.copyAccountHint", "雙擊全選，然後按 Ctrl+C - 或使用複製按鈕。"}, {"settings.exportAccount", "匯出帳戶"}, {"settings.importAccount", "匯入帳戶"}, {"settings.importFromFile", "從檔案匯入..."}, {"settings.pasteAccountPh", "貼上帳戶 JSON"}, {"settings.accountCopied", "帳戶已複製到剪貼簿。"}, {"settings.accountDownloaded", "帳戶檔案已儲存。"}, {"settings.accountImported", "帳戶已匯入。"}, {"settings.accountImportFailed", "無法匯入該帳戶。"}, {"settings.noAccount", "尚無帳戶 - 請先連線到伺服器。"}, {"replays.title", "重播"}, {"replays.play", "播放"}, {"replays.delete", "刪除"}, {"replays.openFile", "開啟檔案..."}, {"replays.save", "儲存重播"}, {"replays.saved", "重播已儲存。"}, {"replays.empty", "尚無已儲存的重播。"}, {"replays.loadError", "無法開啟該重播檔案。"}, {"replays.serverSection", "在此伺服器上"}, {"replays.localSection", "儲存在此電腦"}, {"replays.allGames", "所有對局"}, {"replays.myGames", "我的對局"}, {"replays.loadMore", "載入更多"}, {"replays.export", "匯出"}, {"replays.watchAgain", "重播"}, {"replays.noHand", "無手牌"}, {"replays.whoseHand", "顯示誰的手牌"}}},
};

static const std::map<std::string, std::map<std::string, const char*>> kNativeTexts4 = {
    {"en", {{"lobby.cancel", "Cancel"}, {"lobby.room", "Room"}, {"lobby.mods", "Mods"}, {"lobby.create", "Create"}, {"lobby.join", "Join"}, {"lobby.codePh", "Room code"}, {"lobby.copied", "Room code copied."}, {"lobby.waiting", "Waiting for opponents..."}}},
    {"es", {{"lobby.cancel", "Cancelar"}, {"lobby.room", "Sala"}, {"lobby.mods", "Mods"}, {"lobby.create", "Crear"}, {"lobby.join", "Unirse"}, {"lobby.codePh", "Código de sala"}, {"lobby.copied", "Código de sala copiado."}, {"lobby.waiting", "Esperando rivales..."}}},
    {"fr", {{"lobby.cancel", "Annuler"}, {"lobby.room", "Salle"}, {"lobby.mods", "Mods"}, {"lobby.create", "Créer"}, {"lobby.join", "Rejoindre"}, {"lobby.codePh", "Code de salle"}, {"lobby.copied", "Code de salle copié."}, {"lobby.waiting", "En attente d'adversaires..."}}},
    {"ja", {{"lobby.cancel", "キャンセル"}, {"lobby.room", "ルーム"}, {"lobby.mods", "Mod"}, {"lobby.create", "作成"}, {"lobby.join", "参加"}, {"lobby.codePh", "ルームコード"}, {"lobby.copied", "ルームコードをコピーしました。"}, {"lobby.waiting", "相手を待っています..."}}},
    {"ko", {{"lobby.cancel", "취소"}, {"lobby.room", "방"}, {"lobby.mods", "모드"}, {"lobby.create", "만들기"}, {"lobby.join", "입장"}, {"lobby.codePh", "방 코드"}, {"lobby.copied", "방 코드가 복사되었습니다."}, {"lobby.waiting", "상대를 기다리는 중..."}}},
    {"pt", {{"lobby.cancel", "Cancelar"}, {"lobby.room", "Sala"}, {"lobby.mods", "Mods"}, {"lobby.create", "Criar"}, {"lobby.join", "Entrar"}, {"lobby.codePh", "Código da sala"}, {"lobby.copied", "Código da sala copiado."}, {"lobby.waiting", "Aguardando adversários..."}}},
    {"ru", {{"lobby.cancel", "Отмена"}, {"lobby.room", "Комната"}, {"lobby.mods", "Моды"}, {"lobby.create", "Создать"}, {"lobby.join", "Войти"}, {"lobby.codePh", "Код комнаты"}, {"lobby.copied", "Код комнаты скопирован."}, {"lobby.waiting", "Ожидание соперников..."}}},
    {"tr", {{"lobby.cancel", "İptal"}, {"lobby.room", "Oda"}, {"lobby.mods", "Modlar"}, {"lobby.create", "Oluştur"}, {"lobby.join", "Katıl"}, {"lobby.codePh", "Oda kodu"}, {"lobby.copied", "Oda kodu kopyalandı."}, {"lobby.waiting", "Rakipler bekleniyor..."}}},
    {"zh-hans", {{"lobby.cancel", "取消"}, {"lobby.room", "房间"}, {"lobby.mods", "模组"}, {"lobby.create", "创建"}, {"lobby.join", "加入"}, {"lobby.codePh", "房间代码"}, {"lobby.copied", "房间代码已复制。"}, {"lobby.waiting", "正在等待对手..."}}},
    {"zh-hant", {{"lobby.cancel", "取消"}, {"lobby.room", "房間"}, {"lobby.mods", "模組"}, {"lobby.create", "建立"}, {"lobby.join", "加入"}, {"lobby.codePh", "房間代碼"}, {"lobby.copied", "房間代碼已複製。"}, {"lobby.waiting", "正在等待對手..."}}},
};

std::string GameData::nativeText(const std::string& key) const {
  auto findIn = [&](const std::string& lang) -> const char* {
    for (const auto* table : {&kNativeTexts, &kNativeTexts2, &kNativeTexts3, &kNativeTexts4}) {
      auto lit = table->find(lang);
      if (lit == table->end()) continue;
      auto kit = lit->second.find(key);
      if (kit != lit->second.end()) return kit->second;
    }
    return nullptr;
  };
  if (const char* s = findIn(language_)) return s;
  // European Portuguese falls back to Brazilian for client-only strings
  // that have no pt-PT entry yet (the pt-PT table above covers the rest).
  if (language_ == "pt-PT") {
    if (const char* s = findIn("pt")) return s;
  }
  if (const char* s = findIn("en")) return s;
  return key;
}

} // namespace gf
