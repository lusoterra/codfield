#include "platform.h"

#include <cmath>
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
  ojson j;
  try {
    j = ojson::parse(text);
  } catch (...) {
    // A broken config file falls back to defaults rather than refusing to start.
    return cfg;
  }
  if (!j.is_object()) return cfg;
  // Per-field type-checked extraction (like dogfield settings.ts): one field
  // with the wrong JSON type must not discard every other field, and unknown
  // fields always survive in `extra` so the next save cannot delete them.
  auto getStr = [&](const char* k, std::string def) -> std::string {
    return (j.contains(k) && j[k].is_string()) ? j[k].get<std::string>() : def;
  };
  auto getInt = [&](const char* k, long long def) -> long long {
    if (!j.contains(k) || !j[k].is_number()) return def;
    if (j[k].is_number_integer() || j[k].is_number_unsigned()) return j[k].get<long long>();
    double d = j[k].get<double>();
    if (std::isfinite(d) && std::floor(d) == d && d >= -9.0e15 && d <= 9.0e15) return (long long)d;
    return def;
  };
  auto getBool = [&](const char* k, bool def) -> bool {
    return (j.contains(k) && j[k].is_boolean()) ? j[k].get<bool>() : def;
  };
  cfg.extra = j;
  if (j.contains("servers") && j["servers"].is_array()) {
    for (auto& s : j["servers"]) {
      if (!s.is_object() || !s.contains("url") || !s["url"].is_string()) continue;
      ServerEntry e;
      e.url = normalizeUrl(s["url"].get<std::string>());
      e.name = (s.contains("name") && s["name"].is_string()) ? s["name"].get<std::string>() : e.url;
      e.id = (s.contains("id") && s["id"].is_string()) ? s["id"].get<std::string>() : e.url;
      if (e.url.empty() || e.id == "official") continue;
      cfg.servers.push_back(e);
    }
  }
  cfg.selectedServer = getStr("selectedServer", "official");
  cfg.hasSelectedServer = j.contains("selectedServer") && j["selectedServer"].is_string();
  cfg.language = getStr("language", "");
  cfg.userName = getStr("userName", "");
  cfg.roomPassword = getStr("roomPassword", "");
  cfg.volume = (int)std::clamp<long long>(getInt("volume", 50), 0, 100);
  cfg.muted = getBool("isMute", false);
  cfg.windowAtTop = getBool("windowAtTop", false);
  cfg.autoSaveReplays = getBool("autoSaveReplays", true);
  cfg.trainingPlayerCount = (int)getInt("trainingPlayerCount", 0);
  cfg.trainingTiebreakGF = (int)getInt("trainingTiebreakGF", -1);
  cfg.lastMode = getStr("lastMode", "");
  cfg.lastRoomId = getStr("lastRoomId", "");
  {
    long long v = getInt("lastGameUpdatedAt", 0);
    cfg.lastGameUpdatedAt = v > 0 ? (uint64_t)v : 0;
  }
  if (j.contains("playerMods")) { cfg.hasPlayerMods = true; cfg.playerMods = j["playerMods"]; }
  if (j.contains("modes")) { cfg.hasModes = true; cfg.modes = j["modes"]; }
  if (j.contains("trainingMods")) { cfg.hasTrainingMods = true; cfg.trainingMods = j["trainingMods"]; }
  return cfg;
}

bool saveConfigFile(const Config& cfg) {
  ojson j = cfg.extra.is_object() ? cfg.extra : ojson::object();
  ojson servers = ojson::array();
  for (auto& s : cfg.servers) servers.push_back({{"id", s.id}, {"name", s.name}, {"url", s.url}});
  j["servers"] = servers;
  // Only persist a selection the user actually made: writing the default
  // here would make a first install auto-connect on the next launch.
  if (cfg.hasSelectedServer) j["selectedServer"] = cfg.selectedServer; else j.erase("selectedServer");
  if (!cfg.language.empty()) j["language"] = cfg.language; else j.erase("language");
  if (!cfg.userName.empty()) j["userName"] = cfg.userName; else j.erase("userName");
  if (!cfg.roomPassword.empty()) j["roomPassword"] = cfg.roomPassword; else j.erase("roomPassword");
  j["volume"] = cfg.volume;
  if (cfg.muted) j["isMute"] = true; else j.erase("isMute");
  if (cfg.windowAtTop) j["windowAtTop"] = true; else j.erase("windowAtTop");
  if (!cfg.autoSaveReplays) j["autoSaveReplays"] = false; else j.erase("autoSaveReplays");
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
  std::string wantUrl = normalizeUrl(want);
  for (auto& s : allServers(cfg)) {
    if (s.id == want || s.id == wantUrl || s.url == wantUrl) return s;
  }
  // Allow a raw URL as the selection.
  if (wantUrl.rfind("http://", 0) == 0 || wantUrl.rfind("https://", 0) == 0) {
    return ServerEntry{wantUrl, wantUrl, wantUrl, false};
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
  static const char* known[] = {"en", "es", "fr", "ja", "ko", "pt-PT", "pt", "ru", "tr", "zh-hans", "zh-hant"};
  if (!cfg.language.empty()) {
    for (auto* k : known) if (cfg.language == k) return cfg.language;
  }
  const char* env = std::getenv("LANG");
  std::string lang = env ? toLower(env) : "en";
  for (auto& c : lang)
    if (c == '_') c = '-';
  for (auto* k : known)
    if (lang.rfind(toLower(k), 0) == 0) return k;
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
  if (!j.is_object()) j = ojson::object();
  ojson entry = {{"uid", id.uid}, {"token", id.token}};
  if (!id.refresh.empty()) entry["refresh"] = id.refresh;
  if (id.expiresAt) entry["expiresAt"] = id.expiresAt;
  j[normalizeUrl(serverUrl)] = entry;
  // Tokens are credentials: create the file at 0600 before it becomes visible.
  writeFile(identitiesFile(), j.dump(2) + "\n", 0600);
}

void clearIdentity(const std::string& serverUrl) {
  bool ok = false;
  std::string text = readFile(identitiesFile(), &ok);
  if (!ok) return;
  try {
    ojson j = ojson::parse(text);
    if (!j.is_object()) j = ojson::object();
    j.erase(normalizeUrl(serverUrl));
    writeFile(identitiesFile(), j.dump(2) + "\n", 0600);
  } catch (...) {}
}

std::string cacheAssetsDir() {
  std::string dir = pathJoin(cacheDir(), "assets");
  ensureDir(dir);
  return dir;
}

} // namespace gf
