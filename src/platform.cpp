#include "platform.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unistd.h>
#include <sys/stat.h>

#include "config.h"
#include "util.h"

namespace gf {

ServerEntry officialServer() {
  return ServerEntry{"official", "God Field (official)", "https://godfield.net", true};
}

std::string normalizeUrl(std::string url) {
  url = trim(url);
  while (url.size() > 1 && url.back() == '/') url.pop_back();
  return url;
}

static std::string configFile() { return pathJoin(configDir(), "config.json"); }
static std::string identitiesFile() { return pathJoin(dataDir(), "identities.json"); }

Config loadConfig() {
  Config cfg;
  bool ok = false;
  std::string text = readFile(configFile(), &ok);
  if (!ok || text.empty()) return cfg;
  try {
    ojson j = ojson::parse(text);
    if (j.contains("servers") && j["servers"].is_array()) {
      for (auto& s : j["servers"]) {
        if (!s.is_object() || !s.contains("url")) continue;
        ServerEntry e;
        e.url = normalizeUrl(s.value("url", std::string()));
        e.name = s.value("name", e.url);
        e.id = s.value("id", e.url);
        if (e.url.empty() || e.id == "official") continue;
        cfg.servers.push_back(e);
      }
    }
    cfg.selectedServer = j.value("selectedServer", std::string("official"));
    cfg.language = j.value("language", std::string());
    cfg.userName = j.value("userName", std::string());
    cfg.volume = j.value("volume", 50);
    cfg.muted = j.value("isMute", false);
    cfg.trainingPlayerCount = j.value("trainingPlayerCount", 0);
    cfg.trainingTiebreakGF = j.value("trainingTiebreakGF", -1);
    cfg.lastMode = j.value("lastMode", std::string());
    cfg.lastRoomId = j.value("lastRoomId", std::string());
    cfg.lastGameUpdatedAt = j.value("lastGameUpdatedAt", (uint64_t)0);
    if (j.contains("playerMods")) { cfg.hasPlayerMods = true; cfg.playerMods = j["playerMods"]; }
    if (j.contains("modes")) { cfg.hasModes = true; cfg.modes = j["modes"]; }
    if (j.contains("trainingMods")) { cfg.hasTrainingMods = true; cfg.trainingMods = j["trainingMods"]; }
    cfg.volume = std::clamp(cfg.volume, 0, 100);
    cfg.extra = j;
  } catch (...) {
    // A broken config file falls back to defaults rather than refusing to start.
  }
  return cfg;
}

bool saveConfigFile(const Config& cfg) {
  ojson j = cfg.extra.is_object() ? cfg.extra : ojson::object();
  ojson servers = ojson::array();
  for (auto& s : cfg.servers) servers.push_back({{"id", s.id}, {"name", s.name}, {"url", s.url}});
  j["servers"] = servers;
  j["selectedServer"] = cfg.selectedServer;
  if (!cfg.language.empty()) j["language"] = cfg.language; else j.erase("language");
  if (!cfg.userName.empty()) j["userName"] = cfg.userName; else j.erase("userName");
  j["volume"] = cfg.volume;
  if (cfg.muted) j["isMute"] = true; else j.erase("isMute");
  if (cfg.trainingPlayerCount) j["trainingPlayerCount"] = cfg.trainingPlayerCount; else j.erase("trainingPlayerCount");
  if (cfg.trainingTiebreakGF >= 0) j["trainingTiebreakGF"] = cfg.trainingTiebreakGF; else j.erase("trainingTiebreakGF");
  if (!cfg.lastMode.empty()) j["lastMode"] = cfg.lastMode; else j.erase("lastMode");
  if (!cfg.lastRoomId.empty()) j["lastRoomId"] = cfg.lastRoomId; else j.erase("lastRoomId");
  if (cfg.lastGameUpdatedAt) j["lastGameUpdatedAt"] = cfg.lastGameUpdatedAt; else j.erase("lastGameUpdatedAt");
  if (cfg.hasPlayerMods) j["playerMods"] = cfg.playerMods; else j.erase("playerMods");
  if (cfg.hasModes) j["modes"] = cfg.modes; else j.erase("modes");
  if (cfg.hasTrainingMods) j["trainingMods"] = cfg.trainingMods; else j.erase("trainingMods");
  return writeFile(configFile(), j.dump(2) + "\n");
}

std::vector<ServerEntry> allServers(const Config& cfg) {
  std::vector<ServerEntry> list;
  list.push_back(officialServer());
  for (auto& s : cfg.servers) list.push_back(s);
  return list;
}

ServerEntry resolveServer(const Config& cfg) {
  std::string want = cfg.selectedServer.empty() ? "official" : cfg.selectedServer;
  for (auto& s : allServers(cfg)) {
    if (s.id == want || s.url == want) return s;
  }
  // Allow a raw URL as the selection.
  if (want.rfind("http://", 0) == 0 || want.rfind("https://", 0) == 0) {
    return ServerEntry{want, want, normalizeUrl(want), false};
  }
  return officialServer();
}

std::string resolveAssetsDir(int argc, char** argv) {
  std::vector<std::string> candidates;
  for (int i = 1; i + 1 < argc; i++) {
    if (!strcmp(argv[i], "--assets")) candidates.push_back(argv[++i]);
  }
  if (const char* env = std::getenv("GODFIELD_ASSETS")) candidates.push_back(env);
  candidates.push_back(GF_SOURCE_ASSETS);
  std::error_code ec;
  auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (!ec) {
    auto dir = exe.parent_path();
    candidates.push_back((dir / "../share/godfield/assets").string());
    candidates.push_back((dir / "assets").string());
  }
  candidates.push_back("assets");
  for (auto& c : candidates) {
    if (std::filesystem::exists(pathJoin(c, "images/logo.webp"))) return c;
  }
  return candidates.empty() ? "assets" : candidates.front();
}

std::string detectLanguage(const Config& cfg) {
  static const char* known[] = {"en", "es", "fr", "ja", "ko", "pt", "ru", "tr", "zh-hans", "zh-hant"};
  if (!cfg.language.empty()) {
    for (auto* k : known) if (cfg.language == k) return cfg.language;
  }
  const char* env = std::getenv("LANG");
  std::string lang = env ? toLower(env) : "en";
  for (auto* k : known) if (lang.rfind(k, 0) == 0) return k;
  if (lang.rfind("zh-tw", 0) == 0 || lang.rfind("zh-hk", 0) == 0) return "zh-hant";
  if (lang.rfind("zh", 0) == 0) return "zh-hans";
  return "en";
}

Identity loadIdentity(const std::string& serverUrl) {
  bool ok = false;
  std::string text = readFile(identitiesFile(), &ok);
  if (!ok) return {};
  try {
    ojson j = ojson::parse(text);
    std::string key = normalizeUrl(serverUrl);
    if (j.contains(key) && j[key].is_object()) {
      Identity id;
      id.uid = j[key].value("uid", std::string());
      id.token = j[key].value("token", std::string());
      id.refresh = j[key].value("refresh", std::string());
      id.expiresAt = j[key].value("expiresAt", (uint64_t)0);
      return id;
    }
  } catch (...) {}
  return {};
}

void saveIdentity(const std::string& serverUrl, const Identity& id) {
  ojson j = ojson::object();
  bool ok = false;
  std::string text = readFile(identitiesFile(), &ok);
  if (ok && !text.empty()) {
    try { j = ojson::parse(text); } catch (...) { j = ojson::object(); }
  }
  ojson entry = {{"uid", id.uid}, {"token", id.token}};
  if (!id.refresh.empty()) entry["refresh"] = id.refresh;
  if (id.expiresAt) entry["expiresAt"] = id.expiresAt;
  j[normalizeUrl(serverUrl)] = entry;
  writeFile(identitiesFile(), j.dump(2) + "\n");
  // Tokens are credentials: keep the file private to the user.
  ::chmod(identitiesFile().c_str(), 0600);
}

void clearIdentity(const std::string& serverUrl) {
  bool ok = false;
  std::string text = readFile(identitiesFile(), &ok);
  if (!ok) return;
  try {
    ojson j = ojson::parse(text);
    j.erase(normalizeUrl(serverUrl));
    writeFile(identitiesFile(), j.dump(2) + "\n");
  } catch (...) {}
}

std::string cacheAssetsDir() {
  std::string dir = pathJoin(cacheDir(), "assets");
  ensureDir(dir);
  return dir;
}

} // namespace gf
