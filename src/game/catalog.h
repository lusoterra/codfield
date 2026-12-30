#pragma once
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "game/model.h"
#include "game/modstream.h"
#include "platform.h"

namespace gf {

class GameData {
 public:
  GameData();

  // Loads the base cards and texts from assets/i18n/<lang>.json.
  bool loadBase(const std::string& assetsRoot, const std::string& language, std::string* error = nullptr);
  // Parses /mods.json from the server. Empty/null JSON clears the mods.
  void setMods(const ojson& modsJson);
  // Parses the {id, client, style} entries out of the server's /main.js
  // bundle (the streamed interface payloads of its mods).
  void setModBundle(const std::string& js);
  const std::vector<ModStyleSource>& modStyles() const { return modStyles_; }
  const std::string& modBundleJs() const { return modBundleJs_; }
  const ModStyleSource* modStyle(const std::string& id) const;
  // Bump whenever the effective setup (mods on, settings, player choice)
  // changes, so the theme can be reapplied exactly when it must.
  uint64_t themeVersion() const { return themeVersion_; }
  void setConfig(Config* cfg) { cfg_ = cfg; }
  const Config* config() const { return cfg_; }
  void refreshPlayerChoice();

  // Room setup handling.
  void enterSetup(const std::string& mode, const std::optional<RoomSetup>& setup);
  const RoomSetup& setup() const { return setup_; }
  const std::string& currentMode() const { return currentMode_; }
  const Rules& rules() const { return setup_.rules; }
  RoomSetup setupForMode(const std::string& mode) const;

  // Catalog (current room's rules applied).
  const std::vector<ItemDef>& cards() const { return catalog_; }
  const ItemDef& card(int modelId) const; // 1-based; throws/aborts if invalid
  const ItemDef* cardOrNull(int modelId) const;
  const ItemDef* findCardByKey(const std::string& key) const;
  std::string cardKey(const ItemDef& card) const { return card.key; }

  // Translations.
  std::string text(const std::string& group, const std::string& key) const;
  // Strings that only exist in this native client (server browser, toasts,
  // search fields...), translated for every bundled language. Falls back to
  // English, then to the key itself.
  std::string nativeText(const std::string& key) const;
  std::string t(const std::string& group, const std::string& key) const { return text(group, key); }
  std::string game(const std::string& key) const { return text("game", key); }
  std::string app(const std::string& key) const { return text("app", key); }
  std::string modeName(const std::string& key) const { return text("modeNames", key); }
  std::string modeDescription(const std::string& key) const { return text("modeDescriptions", key); }
  std::string fmt(const std::string& tmpl, const std::string& name, const std::string& value) const;
  std::string attackSummary(int attack, int hitRate, bool isBonus) const;
  std::string attackSummaryNoHit(int attack, bool isBonus) const { return attackSummary(attack, 0, isBonus); }
  const std::string& language() const { return language_; }
  static const std::vector<std::string>& allLanguageKeys();

  // Mods and modes.
  const std::vector<CategoryDef>& categories() const { return categories_; }
  const std::vector<CurseDef>& curses() const { return curses_; }
  const std::vector<ElementDef>& elements() const { return elements_; }
  const std::vector<GuardianDef>& guardians() const { return guardians_; }
  const std::vector<ModInfo>& mods() const { return mods_; }
  const ModInfo* mod(const std::string& id) const;
  const std::vector<ModeInfo>& modes() const { return modes_; }
  const ModeInfo* mode(const std::string& key) const;
  bool isModOn(const std::string& id) const { return isModOn(id, setup_); }
  bool isModOn(const std::string& id, const RoomSetup& setup) const;
  const ojson& modSettings(const std::string& id) const;
  std::vector<std::string> menuModes() const;
  bool isModeShownByDefault(const std::string& key) const;
  bool modeCanHide(const std::string& key) const;
  const std::vector<std::string>& playerMods() const { return playerMods_; }
  // Values for the mods that a room owner can pick (data-only mod support: defaults only).
  const std::vector<std::pair<std::string, ModSettingDef>>* modSettingsOf(const std::string& id) const;
  // Text of a mod: group "mod:<id>" in the merged texts.
  std::string modText(const std::string& modId, const std::string& key) const { return text("mod:" + modId, key); }
  std::vector<std::string> playerModsForMenu() const;

  // Metadata lookup used by the palette / UI.
  int categoryIndex(const std::string& key) const;
  int elementIndex(const std::string& key) const;
  int curseIndex(const std::string& key) const;
  int guardianIndex(const std::string& key) const;
  const ElementDef* element(const std::string& key) const;
  const CurseDef* curse(const std::string& key) const;
  const GuardianDef* guardian(const std::string& key) const;
  const CategoryDef* category(const std::string& key) const;

  std::string itemImagePath(const ItemDef& item) const;

 private:
  void rebuildBaseCatalog();
  void applySetup();
  void buildTexts();
  void applyTextLayer(const ojson& layer, std::map<std::string, std::map<std::string, std::string>>& out) const;
  bool isWanted(const std::string& id) const;
  bool isModOnDepth(const std::string& id, const RoomSetup& setup, int depth) const;
  void loadLocales();
  bool settingAllowed(const ModSettingDef& s, const ojson& v) const;
  void computePlayerChoice();

  Config* cfg_ = nullptr;
  std::string assets_;
  std::string language_;

  // Original content.
  std::vector<CategoryDef> categories_;
  std::vector<CurseDef> curses_;
  std::vector<ElementDef> elements_;
  std::vector<GuardianDef> guardians_;
  std::unordered_map<std::string, AbilityDef> abilities_;
  std::vector<LangInfo> languages_;

  // Mod content.
  std::vector<ModInfo> mods_;
  std::vector<ModStyleSource> modStyles_;
  std::string modBundleJs_; // raw /main.js the styles came from (for client segments)
  uint64_t themeVersion_ = 0;
  std::vector<ModeInfo> modes_;
  std::unordered_map<std::string, RoomSetup> setups_;
  std::unordered_map<std::string, std::map<std::string, ojson>> locales_; // mod -> lang -> groups
  ojson baseItems_ = ojson::array();
  ojson baseCardContent_ = ojson::object(); // content.cards in insertion order
  ojson baseTexts_ = ojson::object();
  bool hasMods_ = false;

  // Player choices derived from config.
  std::vector<std::string> playerMods_;
  std::vector<std::string> playerDefaults_;
  ojson playerSettings_ = ojson::object();
  std::set<std::string> standardPlayerMods_; // chosenBy=player mod ids

  // Catalogs.
  std::vector<ItemDef> baseCards_;
  std::vector<ItemDef> catalog_;
  std::unordered_map<std::string, int> keyToIndex_;

  // Translations.
  std::map<std::string, std::map<std::string, std::string>> texts_;

  std::string currentMode_ = "training";
  RoomSetup setup_;
};

} // namespace gf
