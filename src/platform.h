#pragma once
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace gf {

using ojson = nlohmann::ordered_json;

struct ServerEntry {
  std::string id;
  std::string name;
  std::string url;
  bool official = false;
};

struct Config {
  std::vector<ServerEntry> servers; // user-configured servers; the official one is built in
  std::string selectedServer = "official";
  bool hasSelectedServer = false; // user explicitly picked a server at least once
  std::string language; // empty = automatic (environment)
  std::string userName;
  std::string roomPassword; // last Hidden Melee password, prefilled like the web client
  int volume = 50;
  bool muted = false;
  bool windowAtTop = false; // false = frame centered in the window (default)
  bool autoSaveReplays = true; // save finished battles to replaysDir automatically
  int trainingPlayerCount = 0;    // 0 = not set (use rule minimum)
  int trainingTiebreakGF = -1;    // -1 = none
  std::string lastMode;
  std::string lastRoomId;
  uint64_t lastGameUpdatedAt = 0;
  bool hasPlayerMods = false;
  ojson playerMods;               // ModChanges
  bool hasModes = false;
  ojson modes;                    // record<string, boolean>
  bool hasTrainingMods = false;
  ojson trainingMods;
  ojson extra = ojson::object();
};

ServerEntry officialServer();
std::string normalizeUrl(std::string url);
Config loadConfig();
bool saveConfigFile(const Config& cfg);
// Resolves the selected server (built-in official or one from the config).
ServerEntry resolveServer(const Config& cfg);
std::vector<ServerEntry> allServers(const Config& cfg);
std::string resolveAssetsDir(int argc, char** argv);
std::string detectLanguage(const Config& cfg);

struct Identity {
  std::string uid;
  std::string token;        // local bearer token, or official Firebase idToken
  std::string refresh;      // official Firebase refresh token
  uint64_t expiresAt = 0;   // official idToken expiry (unix ms, 0 = unknown)
  bool valid() const { return !uid.empty() && !token.empty(); }
};
Identity loadIdentity(const std::string& serverUrl);
void saveIdentity(const std::string& serverUrl, const Identity& id);
void clearIdentity(const std::string& serverUrl);
std::string cacheAssetsDir();

} // namespace gf
