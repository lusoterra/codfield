#include "app/app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <unistd.h>

#include "config.h"
#include "game/engine.h"
#include "ui/icons.h"
#include "ui/modview.h"
#include "ui/theme.h"
#include "util.h"

namespace gf {

static std::string argValue(int argc, char** argv, const char* name) {
  for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], name)) return argv[i + 1];
  return "";
}
static bool hasArg(int argc, char** argv, const char* name) {
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], name)) return true;
  return false;
}

static void accountSaveCallback(void* userdata, const char* const* filelist, int) {
  auto* app = (App*)userdata;
  if (app && filelist && filelist[0]) app->pendingExportPath = filelist[0];
}
static void accountOpenCallback(void* userdata, const char* const* filelist, int) {
  auto* app = (App*)userdata;
  if (app && filelist && filelist[0]) app->pendingImportPath = filelist[0];
}

std::string App::exportAccountJson() {
  const Identity& id = api.identity();
  ojson j = ojson::object();
  j["godfieldAccount"] = 1;
  j["server"] = api.currentUrl();
  j["uid"] = id.uid;
  j["token"] = id.token;
  if (!id.refresh.empty()) j["refresh"] = id.refresh;
  if (id.expiresAt) j["expiresAt"] = id.expiresAt;
  // Compact single-line JSON: the Copy account dialog shows it in a
  // one-line selectable field, and import parses either form.
  return j.dump();
}

bool App::applyAccountJson(const std::string& text) {
  try {
    ojson j = ojson::parse(text);
    if (!j.is_object() || !j.contains("uid") || !j["uid"].is_string() ||
        !j.contains("token") || !j["token"].is_string())
      throw std::runtime_error("bad account shape");
    Identity id;
    id.uid = j["uid"].get<std::string>();
    id.token = j["token"].get<std::string>();
    if (id.uid.empty() || id.token.empty()) throw std::runtime_error("empty account");
    if (j.contains("refresh") && j["refresh"].is_string()) id.refresh = j["refresh"].get<std::string>();
    if (j.contains("expiresAt")) {
      const ojson& v = j["expiresAt"];
      if (v.is_number_integer() && v.get<long long>() > 0) id.expiresAt = (uint64_t)v.get<long long>();
      else if (v.is_number_unsigned()) id.expiresAt = v.get<uint64_t>();
    }
    std::string srv = (j.contains("server") && j["server"].is_string()) ? j["server"].get<std::string>() : api.currentUrl();
    if (srv.empty()) srv = server.url;
    api.importIdentity(id, srv);
    showToast(data.nativeText("settings.accountImported"), 3.0);
    if (serverChosen && normalizeUrl(srv) == api.currentUrl()) {
      authReady = false;
      api.ensureAuth([this](bool ok, const std::string& e) { onAuth(ok, e); });
    }
    return true;
  } catch (...) {
    showToast(data.nativeText("settings.accountImportFailed"), 3.0);
    return false;
  }
}

void App::pickAccountFileForExport() {
  SDL_DialogFileFilter filters[] = {{"JSON", "json"}};
  SDL_ShowSaveFileDialog(accountSaveCallback, this, window, filters, 1, "godfield-account.json");
}

void App::pickAccountFileForImport() {
  SDL_DialogFileFilter filters[] = {{"JSON", "json"}};
  SDL_ShowOpenFileDialog(accountOpenCallback, this, window, filters, 1, nullptr, false);
}

static void replayOpenCallback(void* userdata, const char* const* filelist, int) {
  auto* app = (App*)userdata;
  if (app && filelist && filelist[0]) app->pendingReplayPath = filelist[0];
}

static void replayExportCallback(void* userdata, const char* const* filelist, int) {
  auto* app = (App*)userdata;
  if (app && filelist && filelist[0]) app->pendingReplayExportPath = filelist[0];
}

std::string App::replaysDir() {
  std::string dir = pathJoin(dataDir(), "replays");
  ensureDir(dir);
  return dir;
}

void App::refreshReplayList() {
  replayFiles.clear();
  std::error_code ec;
  std::vector<std::string> names;
  for (const auto& e : std::filesystem::directory_iterator(replaysDir(), ec)) {
    if (!e.is_regular_file(ec)) continue;
    std::string p = e.path().string();
    if (p.ends_with(".json")) names.push_back(p);
  }
  std::sort(names.begin(), names.end(), std::greater<std::string>());
  for (auto& p : names) {
    ReplayEntry entry;
    entry.path = p;
    entry.title = std::filesystem::path(p).stem().string();
    try {
      ojson j = ojson::parse(readFile(p));
      if (j.is_object()) {
        if (j.contains("savedAt") && j["savedAt"].is_string()) entry.savedAt = j["savedAt"].get<std::string>();
        if (j.contains("mode") && j["mode"].is_string()) entry.mode = j["mode"].get<std::string>();
        if (!entry.savedAt.empty() || !entry.mode.empty()) {
          entry.title = entry.savedAt;
          if (!entry.mode.empty()) {
            if (!entry.title.empty()) entry.title += " · ";
            entry.title += entry.mode;
          }
          if (j.contains("snapshots") && j["snapshots"].is_array() && !j["snapshots"].empty() &&
              j["snapshots"][0].is_object() && j["snapshots"][0].contains("players") &&
              j["snapshots"][0]["players"].is_array()) {
            entry.title += " · " + std::to_string(j["snapshots"][0]["players"].size()) + "P";
          }
        }
      }
    } catch (...) {}
    replayFiles.push_back(entry);
  }
}

ojson App::buildReplayDoc() {
  std::time_t t = std::time(nullptr);
  std::tm tm{};
  localtime_r(&t, &tm);
  char savedAt[32];
  std::strftime(savedAt, sizeof(savedAt), "%Y-%m-%d %H:%M", &tm);
  std::string mode = roomMode.empty() ? std::string("training") : roomMode;
  ojson doc = ojson::object();
  doc["format"] = "godfield-replay";
  doc["version"] = 1;
  doc["mode"] = mode;
  doc["savedAt"] = savedAt;
  doc["selfUserId"] = replaySelfUid;
  if (replaySetup.is_object()) doc["setup"] = replaySetup;
  if (!lastModsJson.empty()) {
    try { doc["mods"] = ojson::parse(lastModsJson); } catch (...) {}
  }
  doc["snapshots"] = replaySnaps;
  return doc;
}

bool App::saveReplayToFile(bool announce) {
  if (replaySnaps.size() < 2) return false;
  std::time_t t = std::time(nullptr);
  std::tm tm{};
  localtime_r(&t, &tm);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
  std::string mode = roomMode.empty() ? std::string("training") : roomMode;
  std::string path = pathJoin(replaysDir(), std::string(stamp) + "_" + mode + ".json");
  if (writeFile(path, buildReplayDoc().dump(2))) {
    replaySaved = true;
    replaySavedPath = path;
    if (announce) {
      replaySavedToastPending = false;
      showToast(data.nativeText("replays.saved"), 2.5);
    } else {
      // The final snapshot arrived before its death/ending animations played;
      // the toast waits until the victory screen is actually showing.
      replaySavedToastPending = true;
    }
    return true;
  }
  return false;
}

void App::exportReplayToFile() {
  if (replaySnaps.size() < 2) return;
  std::time_t t = std::time(nullptr);
  std::tm tm{};
  localtime_r(&t, &tm);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
  std::string mode = roomMode.empty() ? std::string("training") : roomMode;
  std::string def = pathJoin(replaysDir(), std::string(stamp) + "_" + mode + ".json");
  SDL_DialogFileFilter filters[] = {{"JSON", "json"}};
  SDL_ShowSaveFileDialog(replayExportCallback, this, window, filters, 1, def.c_str());
}

bool App::playSavedReplay() {
  if (replaySnaps.size() < 2) return false;
  if (!replaySaved || replaySavedPath.empty()) {
    if (!saveReplayToFile(false)) return false;
  }
  return playReplayFile(replaySavedPath);
}

bool App::playReplayFile(const std::string& path) { return playReplayJson(readFile(path), 0); }

bool App::playReplayJson(const std::string& jsonText, int seatId) {
  try {
    ojson j = ojson::parse(jsonText);
    ReplayFrames replay;
    if (!parseReplayFrames(j, replay)) throw std::runtime_error("bad replay shape");
    std::string mode = replay.mode;
    std::string selfUid;
    // A server seat (1-based, from replays:list) picks our player in the
    // first frame; otherwise the saved selfUserId, then the web pick rule.
    if (seatId > 0 && replay.frames[0].is_object() && replay.frames[0].contains("players") &&
        replay.frames[0]["players"].is_array() &&
        (size_t)(seatId - 1) < replay.frames[0]["players"].size()) {
      const ojson& sp = replay.frames[0]["players"][seatId - 1];
      if (sp.is_object() && sp.contains("userId") && sp["userId"].is_string() && !sp["userId"].get<std::string>().empty())
        selfUid = sp["userId"].get<std::string>();
    }
    if (selfUid.empty() && !replay.webFormat && j.contains("selfUserId") && j["selfUserId"].is_string())
      selfUid = j["selfUserId"].get<std::string>();
    if (selfUid.empty()) selfUid = pickReplaySelfUid(replay.frames[0], api.identity().uid);
    // Swap in the replay's own mods/setup so its cards resolve correctly,
    // restoring the live session's mods on exit. Web-format replays carry
    // neither, so keep the session's mods and the mode's default setup.
    replayPrevModsJson = lastModsJson;
    if (!replay.webFormat) {
      if (j.contains("mods") && j["mods"].is_object()) data.setMods(j["mods"]);
      else data.setMods(ojson());
    }
    // Apply the recording's own setup whenever it carries one - web
    // recordings include setup.rules (so a server-set animationPercent,
    // e.g. max speed for fun, rides along), native saves include the
    // whole setup. Without one, the mode defaults apply.
    if (j.contains("setup") && j["setup"].is_object())
      data.enterSetup(mode, parseRoomSetup(j["setup"]));
    else
      data.enterSetup(mode, std::nullopt);
    if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
    battle.reset();
    roomMode = mode;
    roomId.clear();
    roomMember = false;
    joiningRoom = false;
    roomHasGame = true;
    // Replay player state: keep the frames so playback can seek, step
    // and switch whose hand is shown (web replays Replay class).
    replayFrames = replay.frames;
    replayPlayers.clear();
    for (auto& fr : replay.frames) {
      if (!fr.is_object() || !fr.contains("players") || !fr["players"].is_array()) continue;
      for (auto& pl : fr["players"]) {
        if (!pl.is_object() || !pl.contains("id") || !pl["id"].is_number()) continue;
        int pid = pl["id"].get<int>();
        std::string pname = pl.contains("name") && pl["name"].is_string() ? pl["name"].get<std::string>() : "";
        bool found = false;
        for (auto& e : replayPlayers)
          if (e.first == pid) { if (!pname.empty()) e.second = pname; found = true; break; }
        if (!found) replayPlayers.push_back({pid, pname});
      }
    }
    replayViewerId = 0;
    if (!selfUid.empty() && replay.frames[0].is_object() && replay.frames[0].contains("players") &&
        replay.frames[0]["players"].is_array()) {
      for (auto& pl : replay.frames[0]["players"]) {
        if (pl.is_object() && pl.contains("userId") && pl.contains("id") && pl["id"].is_number() &&
            pl["userId"].is_string() && pl["userId"].get<std::string>() == selfUid) {
          replayViewerId = pl["id"].get<int>();
          break;
        }
      }
    }
    replaySpeedIdx = 0;
    replayPlaying = true;
    replaySeekDragging = false;
    replaySavedToastPending = false;
    replayActive = true;
    replayOpen = false;
    screen = Screen::Battle;
    seekReplay(0);
    return true;
  } catch (...) {
    battle.reset();
    replayActive = false;
    showToast(data.nativeText("replays.loadError"), 3.0);
    return false;
  }
}

void App::fetchServerReplays(bool loadMore) {
  if (serverReplaysLoading) return;
  if (api.isOfficial()) {
    // The native client cannot fetch replay files from the official backend
    // (no /api/replays route reachable), so the server section stays hidden.
    serverReplaysLoaded = true;
    serverReplaysFailed = true;
    return;
  }
  serverReplaysLoading = true;
  ojson data = ojson::object();
  data["mine"] = serverReplaysMine;
  if (loadMore && !serverReplays.empty()) data["before"] = serverReplays.back().id;
  ojson payload = ojson::object();
  payload["data"] = data;
  api.callFunction("replays:list", payload, [this, loadMore](bool ok, const ojson& res, const std::string&) {
    serverReplaysLoading = false;
    serverReplaysLoaded = true;
    if (!ok || !res.is_object()) {
      serverReplaysFailed = true;
      if (!loadMore) serverReplays.clear();
      return;
    }
    serverReplaysFailed = false;
    const ojson* rows = nullptr;
    if (res.contains("replays") && res["replays"].is_array()) rows = &res["replays"];
    else if (res.contains("data") && res["data"].is_object() && res["data"].contains("replays") && res["data"]["replays"].is_array())
      rows = &res["data"]["replays"];
    if (!loadMore) serverReplays.clear();
    if (rows) {
      auto gets = [](const ojson& j, const char* k) {
        return (j.is_object() && j.contains(k) && j[k].is_string()) ? j[k].get<std::string>() : std::string();
      };
      auto geti = [](const ojson& j, const char* k, int def) {
        if (!j.is_object() || !j.contains(k)) return def;
        try { return j[k].get<int>(); } catch (...) { return def; }
      };
      for (auto& r : *rows) {
        if (!r.is_object()) continue;
        ServerReplayEntry e;
        e.id = gets(r, "id");
        if (e.id.empty()) continue;
        e.mode = gets(r, "mode");
        e.endedAt = gets(r, "endedAt");
        e.gf = geti(r, "gf", 0);
        e.seat = geti(r, "seat", 0);
        if (r.contains("players") && r["players"].is_array()) {
          for (auto& pl : r["players"]) {
            std::string name = gets(pl, "name");
            if (!e.playersText.empty()) e.playersText += ", ";
            e.playersText += name;
            if (pl.is_object() && pl.contains("won") && pl["won"].is_boolean() && pl["won"].get<bool>()) e.playersText += " *";
          }
        }
        serverReplays.push_back(std::move(e));
      }
    }
    serverReplaysHasMore = res.contains("hasMore") && res["hasMore"].is_boolean() && res["hasMore"].get<bool>();
  });
}

void App::playServerReplay(const ServerReplayEntry& entry) {
  ServerReplayEntry e = entry;
  api.fetchReplay(e.id, [this, e](bool ok, const std::string& body) {
    if (!ok || body.empty()) {
      showToast(data.nativeText("replays.loadError"), 3.0);
      return;
    }
    playReplayJson(body, e.seat);
  });
}

void App::exportServerReplay(const ServerReplayEntry& entry) {
  ServerReplayEntry e = entry;
  api.fetchReplay(e.id, [this, e](bool ok, const std::string& body) {
    if (!ok || body.empty()) {
      showToast(data.nativeText("replays.loadError"), 3.0);
      return;
    }
    std::string date = e.endedAt.size() >= 10 ? e.endedAt.substr(0, 10) : std::string("replay");
    std::string name = "god-field-" + date + "-" + (e.id.size() >= 6 ? e.id.substr(0, 6) : e.id) + ".json";
    if (writeFile(pathJoin(replaysDir(), name), body)) {
      refreshReplayList();
      showToast(data.nativeText("replays.saved"), 2.5);
    } else {
      showToast(data.nativeText("replays.loadError"), 3.0);
    }
  });
}

void App::seekReplay(int pos) {
  if (replayFrames.empty()) return;
  int end = (int)replayFrames.size() - 1;
  pos = std::clamp(pos, 0, end);
  // The viewer's userId (for the Battle's self matching); empty when
  // nobody's hand is shown - the viewerFighterId override still applies.
  std::string uid;
  if (replayViewerId > 0) {
    for (auto& fr : replayFrames) {
      if (!fr.is_object() || !fr.contains("players") || !fr["players"].is_array()) continue;
      for (auto& pl : fr["players"]) {
        if (pl.is_object() && pl.contains("id") && pl["id"].is_number() && pl["id"].get<int>() == replayViewerId &&
            pl.contains("userId") && pl["userId"].is_string()) {
          uid = pl["userId"].get<std::string>();
          break;
        }
      }
      if (!uid.empty()) break;
    }
  }
  battle.reset();
  GameState first = decodeGameState(replayFrames[(size_t)pos]);
  battle = std::make_unique<Battle>(*this, first, uid, roomMode, replayViewerId > 0 ? replayViewerId : -1);
  replayFeedPos = pos;
  if (pos >= end) replayPlaying = false;
}

void App::exitReplay() {
  battle.reset();
  replayActive = false;
  replayFrames.clear();
  replayPlayers.clear();
  replayFeedPos = -1;
  replayPlaying = true;
  replayViewerId = 0;
  replaySeekDragging = false;
  roomHasGame = false;
  if (!replayPrevModsJson.empty()) {
    try { data.setMods(ojson::parse(replayPrevModsJson)); } catch (...) { data.setMods(ojson()); }
  } else {
    data.setMods(ojson());
  }
  data.enterSetup(roomMode.empty() ? std::string("training") : roomMode, std::nullopt);
  screen = Screen::Menu;
}

void App::pickReplayFile() {
  SDL_DialogFileFilter filters[] = {{"JSON", "json"}};
  SDL_ShowOpenFileDialog(replayOpenCallback, this, window, filters, 1, nullptr, false);
}

bool App::init(int argc, char** argv) {
  opts.screenshot = argValue(argc, argv, "--screenshot");
  opts.replayPath = argValue(argc, argv, "--replay");
  opts.serverOverride = argValue(argc, argv, "--server");
  opts.nameOverride = argValue(argc, argv, "--name");
  opts.languageOverride = argValue(argc, argv, "--lang");
  opts.startTraining = hasArg(argc, argv, "--start-training");
  opts.autoEnter = hasArg(argc, argv, "--auto-enter") || opts.startTraining;
  opts.autoPlay = hasArg(argc, argv, "--autoplay");
  {
    std::string f = argValue(argc, argv, "--frames");
    if (!f.empty()) opts.frames = std::atoi(f.c_str());
  }
  {
    std::string f = argValue(argc, argv, "--exit-after-ms");
    if (!f.empty()) opts.exitAfterMs = std::atoi(f.c_str());
  }
  {
    std::string f = argValue(argc, argv, "--training-players");
    if (!f.empty()) opts.trainingPlayers = std::atoi(f.c_str());
  }

  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
    fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return false;
  }
  SDL_SetAppMetadata("God Field", GF_VERSION[0] ? GF_VERSION : "dev", "godfield");
  window = SDL_CreateWindow("God Field", 1280, 800, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!window) { fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError()); return false; }
  SDL_SetWindowMinimumSize(window, 420, 320);
  cursorArrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
  cursorPointer = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
  cursorText = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);
  std::string err;
  assetsDir = resolveAssetsDir(argc, argv);
  // Embedded window icon (X11 _NET_WM_ICON, Wayland xdg-toplevel-icon when
  // available). Installed builds also ship a .desktop entry + hicolor icon,
  // which is what most Wayland docks actually use.
  {
    ImageData icon;
    if (loadImageFile(pathJoin(pathJoin(assetsDir, "images"), "icon.webp"), icon, &err)) {
      if (SDL_Surface* surf = SDL_CreateSurface(icon.w, icon.h, SDL_PIXELFORMAT_RGBA32)) {
        if (SDL_LockSurface(surf) == 0) {
          for (int row = 0; row < icon.h; row++)
            memcpy((uint8_t*)surf->pixels + (size_t)row * surf->pitch, &icon.rgba[(size_t)row * icon.w * 4], (size_t)icon.w * 4);
          SDL_UnlockSurface(surf);
        }
        SDL_SetWindowIcon(window, surf);
        SDL_DestroySurface(surf);
      }
    }
    err.clear();
  }
  if (!vk.init(window, &err)) { fprintf(stderr, "vulkan: %s\n", err.c_str()); return false; }
  {
    std::string fontPath = pathJoin(pathJoin(assetsDir, "fonts"), "roboto.ttf");
    if (!std::filesystem::exists(fontPath)) fontPath.clear();
    if (!text.init(&vk, fontPath, &err)) { fprintf(stderr, "text: %s\n", err.c_str()); return false; }
  }
  if (!p.init(&vk, &text, &err)) { fprintf(stderr, "painter: %s\n", err.c_str()); return false; }
  images.init(&vk, assetsDir);
  audio.init(assetsDir);

  config = loadConfig();
  if (!opts.nameOverride.empty()) config.userName = opts.nameOverride;
  nameInput = config.userName;
  lastVolume = config.volume > 0 ? config.volume : 50;
  data.setConfig(&config);
  std::string lang = !opts.languageOverride.empty() ? opts.languageOverride : detectLanguage(config);
  if (!data.loadBase(assetsDir, lang, &err)) { fprintf(stderr, "data: %s\n", err.c_str()); return false; }

  network.init();
  network.drain(); // no-op; initializes queue thread-safety

  audio.setVolume(config.volume, config.muted);

  ServerEntry initial = resolveServer(config);
  if (!opts.serverOverride.empty()) {
    std::string url = normalizeUrl(opts.serverOverride);
    if (url == "official") initial = officialServer();
    else initial = ServerEntry{url, url, url, false};
  }
  // No network on first launch: stay offline until the user picks a server
  // in the Server menu (switchServer), unless they picked one before, passed
  // --server, or asked for an automated training run.
  bool connectNow = !opts.serverOverride.empty() || opts.autoEnter || opts.startTraining || config.hasSelectedServer;
  server = initial;
  server.url = normalizeUrl(server.url);
  if (connectNow) connectToServer(initial, false);

  SDL_StartTextInput(window);
  startMs = monotonicMs();
  frameNow = startMs;
  nowMs = 0;
  return true;
}

void App::close() {
  if (activeBuffer) activeBuffer = nullptr;
  if (cursorArrow) SDL_DestroyCursor(cursorArrow);
  if (cursorPointer) SDL_DestroyCursor(cursorPointer);
  if (cursorText) SDL_DestroyCursor(cursorText);
  cursorArrow = cursorPointer = cursorText = nullptr;
  SDL_StopTextInput(window);
  battle.reset();
  if (userCountWatch) { api.unwatch(userCountWatch); userCountWatch = 0; }
  if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
  network.shutdown();
  audio.shutdown();
  vk.shutdown();
  if (window) SDL_DestroyWindow(window);
  window = nullptr;
  SDL_Quit();
}

void App::saveConfig() { saveConfigFile(config); }

void App::showToast(const std::string& msg, double seconds) {
  toast = msg;
  toastUntil = nowMs + seconds * 1000.0;
}

std::string App::currentUserName() const { return config.userName; }

bool App::hover(const Rect& r) const {
  if (!interactive() && uiLayer == 0) return false;
  return contains(r, mx, my);
}
bool App::pressed(const Rect& r) const { return hover(r) && mouseDown; }
bool App::clicked(const Rect& r) const {
  if (!interactive()) return false;
  return contains(r, mx, my) && mouseUpThisFrame;
}
bool App::takeClick(const Rect& r) { return clicked(r); }

void App::openModScreen(const std::string& modId, const std::string& screenName, const std::string& propsJson) {
    if (screen != Screen::ModScreen) modScreenReturn = screen;
    pendingModScreenId = modId;
    pendingModScreen = screenName;
    pendingModScreenProps = propsJson;
    pageScroll = 0;
    pageScrollMax = 0;
    screen = Screen::ModScreen;
}

void App::openDialog(Dialog d) {
  // A dialog and the Bible must never be open at once (dialogs are not
  // drawn under the Bible, which left stale dialog/input state behind).
  if (bibleOpen) bibleOpen = false;
  dialog = d;
  dialogJustOpened = true;
}
void App::closeDialog() {
  if (dialog == Dialog::ModContent) {
    if (getenv("GODFIELD_DEBUG_MODVIEWS")) fprintf(stderr, "mods: closeDialog (mod content)\n");
    if (modRuntime) modRuntime->syncDialogClosed();
  }
  dialog = Dialog::None;
  activeFieldId.clear();
  activeBuffer = nullptr;
  activeSubmit = nullptr;
}

bool App::canGoBack() const {
  return replayActive || replayOpen || privacyOpen || creditsOpen || bibleOpen || !config.userName.empty() || dialog != Dialog::None ||
         screen == Screen::Settings || screen == Screen::ModScreen;
}

void App::goBack() {
  play("click");
  if (replayActive) { exitReplay(); return; }
  if (replayOpen) { replayOpen = false; wheelDelta = 0; return; }
  if (chatLogOpen) { chatLogOpen = false; return; }
  if (creditsOpen) { creditsOpen = false; wheelDelta = 0; return; }
  if (privacyOpen) { privacyOpen = false; wheelDelta = 0; return; }
  if (bibleOpen) { bibleOpen = false; wheelDelta = 0; return; }
  if (dialog != Dialog::None) { closeDialog(); return; }
  if (activeBuffer) { activeFieldId.clear(); activeBuffer = nullptr; activeSubmit = nullptr; }
  if (screen == Screen::Battle) {
    if (battle && battle->canAbandon()) openDialog(Dialog::Abandon);
    else leaveRoom();
    return;
  }
  if (screen == Screen::Training) { leaveRoom(); return; }
  if (screen == Screen::Settings) { toggleSettings(); return; }
  if (screen == Screen::ModScreen) { screen = modScreenReturn; return; }
  if (screen == Screen::OpenRooms || screen == Screen::Duel) { screen = Screen::Menu; return; }
  if (screen == Screen::Menu) { screen = Screen::Home; return; }
}

void App::submitName(const std::string& rawName) {
  std::string name = trim(rawName);
  // Shorten by display width (18 columns; wide characters count double).
  {
    auto chars = splitUtf8(name);
    while (!chars.empty() && textWidthUnits([&] {
      std::string s;
      for (auto& c : chars) s += c;
      return s;
    }()) > 18) chars.pop_back();
    name.clear();
    for (auto& c : chars) name += c;
  }
  bool changed = name != config.userName;
  config.userName = name;
  nameInput = name;
  if (changed) {
    config.lastMode.clear();
    config.lastRoomId.clear();
    config.lastGameUpdatedAt = 0;
  }
  saveConfig();
  if (name.empty()) return;
  if (!serverChosen) {
    showToast(data.nativeText("app.selectServer"), 3.0);
    return;
  }
  if (!authReady) {
    if (authFailed) showToast(authError == "official" ? data.nativeText("app.officialNotReady") : (data.nativeText("app.signInFailed") + authError), 4.0);
    else { pendingEnter = true; showToast(data.nativeText("app.connecting"), 2.0); }
    return;
  }
  pendingEnter = false;
  screen = Screen::Menu;
  activeFieldId.clear();
  activeBuffer = nullptr;
  activeSubmit = nullptr;
  if (!hasUpdatedAccount) {
    hasUpdatedAccount = true;
    api.callFunction("update-account", ojson::object(), [](bool, const ojson&, const std::string&) {});
  }
  data.enterSetup("training", std::nullopt);
  if (opts.startTraining) {
    autoStartPending = true;
    chooseModeCard("training");
  }
}

void App::toggleBible() {
  play("click");
  if (dialog != Dialog::None) closeDialog();
  privacyOpen = false;
  creditsOpen = false;
  replayOpen = false;
  bibleOpen = !bibleOpen;
  wheelDelta = 0;
  if (activeBuffer) { activeFieldId.clear(); activeBuffer = nullptr; activeSubmit = nullptr; }
}

void App::toggleSettings() {
  play("click");
  privacyOpen = false;
  creditsOpen = false;
  replayOpen = false;
  if (screen == Screen::Settings) screen = config.userName.empty() ? Screen::Home : Screen::Menu;
  else {
    screen = Screen::Settings;
    pageScroll = 0;
  }
  activeFieldId.clear();
  activeBuffer = nullptr;
  activeSubmit = nullptr;
}

// ---------------------------------------------------------------- network

ojson App::liteFighterJson(const FighterState& f) {
    ojson j = ojson::object();
    j["id"] = f.id;
    ojson dead = ojson::object();
    dead["value"] = f.dead;
    j["dead"] = dead;
    ojson isBot = ojson::object();
    isBot["value"] = f.isBot;
    j["isBot"] = isBot;
    j["userId"] = f.hasUserId ? ojson(f.userId) : ojson(nullptr);
    j["shownName"] = f.shownName();
    j["name"] = f.name;
    ojson team = ojson::object();
    team["key"] = f.team;
    j["team"] = team;
    ojson hp = ojson::object();
    hp["value"] = f.hp;
    j["hp"] = hp;
    ojson mp = ojson::object();
    mp["value"] = f.mp;
    j["mp"] = mp;
    ojson cp = ojson::object();
    cp["value"] = f.cp;
    j["cp"] = cp;
    ojson stats = ojson::object();
    stats["hp"] = f.hp;
    stats["mp"] = f.mp;
    stats["cp"] = f.cp;
    ojson statsWrap = ojson::object();
    statsWrap["value"] = stats;
    j["stats"] = statsWrap;
    ojson guardian = ojson::object();
    guardian["value"] = f.hasGuardian && !f.guardian.empty() ? ojson(f.guardian) : ojson(nullptr);
    j["guardian"] = guardian;
    j["isHidden"] = f.fog != "clear";
    return j;
}

ojson App::liteBattleJson() {
    if (liteBattleCacheFrame == frameNow && liteBattleCacheBattle == (void*)battle.get()) return liteBattleCacheValue;
    ojson battleValue = ojson::object();
    ojson inner = ojson::object();
    std::string phase;
    if (battle)
        phase = battle->phase == BattlePhase::Attack    ? "attack"
                : battle->phase == BattlePhase::Defense ? "defense"
                : battle->phase == BattlePhase::Purchase
                    ? "purchase"
                    : "";
    ojson phaseObj = ojson::object();
    phaseObj["value"] = phase;
    inner["phase"] = phaseObj;
    ojson chosenArr = ojson::array();
    if (battle) {
        for (auto* m : battle->chosenModels()) {
            ojson shown = ojson::object();
            shown["key"] = m->key;
            ojson entry = ojson::object();
            entry["shown"] = shown;
            chosenArr.push_back(entry);
        }
    }
    ojson chosenWrap = ojson::object();
    chosenWrap["value"] = chosenArr;
    inner["chosen"] = chosenWrap;
    ojson aimWrap = ojson::object();
    aimWrap["value"] = battle && battle->aimFighter >= 0 ? ojson(battle->aimFighter) : ojson(nullptr);
    inner["aim"] = aimWrap;
    ojson exchangeWrap = ojson::object();
    exchangeWrap["value"] = battle && battle->hasExchange;
    inner["exchange"] = exchangeWrap;
    ojson command = ojson::object();
    command["value"] = inner;
    ojson isOver = ojson::object();
    isOver["value"] = battle && battle->isOver;
    battleValue["isOver"] = isOver;
    // Web battle signals expose their fields directly as well as via .value
    // (moon-amulet reads command.phase); mirror them at the top level.
    command["phase"] = phaseObj;
    command["chosen"] = chosenWrap;
    command["aim"] = aimWrap;
    command["exchange"] = exchangeWrap;
    battleValue["command"] = command;
    battleValue["self"] = battle && battle->self() ? liteFighterJson(*battle->self()) : ojson(nullptr);
    ojson shownWrap = ojson::object();
    shownWrap["value"] = nullptr;
    battleValue["shown"] = shownWrap;
    ojson fighters = ojson::object();
    ojson all = ojson::array(), alive = ojson::array();
    if (battle) {
        for (auto& f : battle->fighters) {
            all.push_back(liteFighterJson(f));
            if (!f.dead) alive.push_back(liteFighterJson(f));
        }
    }
    fighters["all"] = all;
    fighters["alive"] = alive;
    ojson winners = ojson::array();
    if (battle) {
        for (int id : battle->board.winners) {
            FighterState* wf = battle->fighter(id);
            if (wf) winners.push_back(liteFighterJson(*wf));
        }
    }
    fighters["winners"] = winners;
    battleValue["fighters"] = fighters;
    // Board shape streamed battle wraps read (dungeon's ending check,
    // flash-look's thinking/game-over additions).
    {
        ojson board = ojson::object();
        board["attackSide"] = battle ? battle->board.attackSide : 0;
        board["targetSide"] = battle ? battle->board.targetSideIndex() : 1;
        ojson endingWrap = ojson::object();
        if (battle && battle->board.ending) {
            ojson ending = ojson::object();
            ojson winners = ojson::array();
            for (int id : battle->board.winners) {
                FighterState* wf = battle->fighter(id);
                ojson w = ojson::object();
                ojson wt = ojson::object();
                wt["key"] = wf ? wf->team : 0;
                w["team"] = wt;
                w["id"] = id;
                winners.push_back(w);
            }
            ending["winners"] = winners;
            endingWrap["value"] = ending;
        } else {
            endingWrap["value"] = nullptr;
        }
        board["ending"] = endingWrap;
        ojson cardsWrap = ojson::object();
        ojson sides = ojson::array();
        for (int s = 0; s < 2; s++) {
            ojson arr = ojson::array();
            if (battle) {
                for (auto& c : battle->board.cards[s]) {
                    ojson e = ojson::object();
                    e["key"] = c.key;
                    e["modelId"] = c.modelId;
                    arr.push_back(e);
                }
            }
            sides.push_back(arr);
        }
        cardsWrap["value"] = sides;
        board["cards"] = cardsWrap;
        ojson badgesWrap = ojson::object();
        ojson badges = ojson::array();
        for (int s = 0; s < 2; s++) {
            ojson b = ojson::object();
            FighterState* bf = battle && battle->board.badgeFighter[s] >= 0 ? battle->fighter(battle->board.badgeFighter[s]) : nullptr;
            b["fighter"] = bf ? liteFighterJson(*bf) : ojson(nullptr);
            badges.push_back(b);
        }
        badgesWrap["value"] = badges;
        board["badges"] = badgesWrap;
        battleValue["board"] = board;
    }
    // Currently playing effects (flash-look's EffectsView wrap maps these).
    {
        ojson playing = ojson::array();
        if (battle) {
            for (auto& e : battle->effects) {
                ojson entry = ojson::object();
                entry["key"] = e.key;
                ojson eff = ojson::object();
                eff["kind"] = e.kind;
                eff["word"] = e.word;
                eff["outcome"] = e.word;
                eff["side"] = e.side;
                eff["to"] = e.side;
                eff["amount"] = e.amount;
                eff["isDark"] = e.dark;
                eff["dark"] = e.dark;
                eff["modelId"] = e.modelId;
                eff["stat"] = e.stat;
                if (e.kind == "damage" && e.dark) eff["kind"] = "damage";
                entry["effect"] = eff;
                playing.push_back(entry);
            }
        }
        ojson playingWrap = ojson::object();
        playingWrap["value"] = playing;
        ojson effects = ojson::object();
        effects["playing"] = playingWrap;
        battleValue["effects"] = effects;
    }
    // Hand shape for hand wraps (flash-look's FlashHand, PrayCard).
    {
        auto handCardJson = [](const HandCardState& c) {
            ojson e = ojson::object();
            e["key"] = c.key;
            ojson place = ojson::object();
            place["from"] = c.used ? "end" : "start";
            place["index"] = c.place;
            ojson placeWrap = ojson::object();
            placeWrap["value"] = place;
            e["place"] = placeWrap;
            e["entry"] = nullptr;
            ojson usedWrap = ojson::object();
            usedWrap["value"] = c.used;
            e["used"] = usedWrap;
            ojson modelWrap = ojson::object();
            modelWrap["value"] = c.modelId > 0 ? ojson(c.modelId) : ojson(nullptr);
            e["model"] = modelWrap;
            return e;
        };
        ojson cards = ojson::array();
        if (battle) for (auto& c : battle->hand) cards.push_back(handCardJson(c));
        ojson cardsWrap = ojson::object();
        cardsWrap["value"] = cards;
        ojson tradeWrap = ojson::object();
        tradeWrap["value"] = battle && battle->hasTrade ? handCardJson(battle->tradeCard) : ojson(nullptr);
        ojson hand = ojson::object();
        hand["cards"] = cardsWrap;
        hand["trade"] = tradeWrap;
        bool hasWeapon = false;
        if (battle && battle->hasTrade && battle->tradeCard.modelId > 0) {
            const ItemDef* td = data.cardOrNull(battle->tradeCard.modelId);
            hasWeapon = td && td->isWeapon();
        }
        hand["hasWeapon"] = hasWeapon;
        battleValue["hand"] = hand;
    }
    liteBattleCacheFrame = frameNow;
    liteBattleCacheBattle = (void*)battle.get();
    liteBattleCacheValue = battleValue;
    return battleValue;
}

ojson App::liteRoomJson() {
    ojson j = ojson::object();
    j["id"] = roomId;
    j["page"] = bibleOpen ? "bible"
                          : screen == Screen::Menu   ? "menu"
                          : screen == Screen::Settings ? "settings"
                          : screen == Screen::Home   ? "home"
                          : screen == Screen::Battle ? "battle"
                                                       : "room";
    j["userName"] = config.userName;
    j["userId"] = api.identity().uid;
    {
        std::string mkey = screen == Screen::ModScreen && !pendingModScreen.empty() ? pendingModScreen
                           : roomMode.empty()                        ? data.currentMode()
                                                                     : roomMode;
        ojson modeObj = ojson::object();
        modeObj["key"] = mkey;
        const ModeInfo* mm = data.mode(mkey);
        modeObj["index"] = mm ? mm->index : 0;
        j["mode"] = modeObj;
    }
    ojson users = ojson::array();
    for (auto& u : roomState.users) {
        ojson e = ojson::object();
        e["userId"] = u.id;
        e["displayName"] = u.name;
        e["name"] = u.name;
        e["away"] = u.away;
        users.push_back(e);
    }
    ojson usersWrap = ojson::object();
    usersWrap["value"] = users;
    j["users"] = usersWrap;
    ojson chat = ojson::array();
    for (auto& c : chatLog) {
        ojson e = ojson::object();
        e["sender"] = c.sender;
        e["text"] = c.text;
        e["team"] = c.team;
        chat.push_back(e);
    }
    ojson chatWrap = ojson::object();
    chatWrap["value"] = chat;
    j["chat"] = chatWrap;
    ojson modsWrap = ojson::object();
    modsWrap["value"] = roomModsDoc.is_object() ? roomModsDoc : ojson::object();
    j["mods"] = modsWrap;
    ojson battleWrap = ojson::object();
    if (!battle) {
        // No battle yet: mods check room.battle.value for null
        // (e.g. the starting-cards picker closes when a battle starts).
        battleWrap["value"] = nullptr;
    } else {
        battleWrap["value"] = liteBattleJson();
    }
    j["battle"] = battleWrap;
    return j;
}

void App::playModSound(const std::string& name) {
    if (modRuntime) {
        if (auto url = modRuntime->soundOverride(name)) {
            if (!url->empty() && (*url)[0] == '/' && !server.official) {
                std::string dir = pathJoin(cacheDir(), "mod-sounds");
                ensureDir(dir);
                std::string file = pathJoin(dir, std::to_string(std::hash<std::string>{}(*url)) + ".mp3");
                if (std::filesystem::exists(file)) {
                    audio.playFile(file);
                    return;
                }
                api.fetchText(*url, [this, file](int status, const std::string& body) {
                    if (status == 200 && !body.empty() && writeFile(file, body)) audio.playFile(file);
                });
                return;
            }
        }
    }
    audio.play(name);
}

void App::connectToServer(const ServerEntry& entry, bool persist) {
  serverChosen = true;
  if (userCountWatch) { api.unwatch(userCountWatch); userCountWatch = 0; }
  if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
  battle.reset();
  roomHasGame = false;
  roomMember = false;
  joiningRoom = false;
  recoveringRoom = false;
  roomRecoverAttempts = 0;
  recoveringUserCount = false;
  stopChatWatches();
  chatLogOpen = false;
  replaySnaps.clear();
  replaySaved = false;
  replaySavedPath.clear();
  replaySavedToastPending = false;
  replayLastCount = 0;
  replayActive = false;
  roomState = RoomState{};
  roomMode.clear();
  roomId.clear();
  lastSetupDump.clear();
  server = entry;
  server.url = normalizeUrl(server.url);
  if (persist) {
    config.selectedServer = server.official ? "official" : server.id;
    config.hasSelectedServer = true;
    saveConfig();
  }
  authReady = false;
  authFailed = false;
  authError.clear();
  modsLoaded = false;
  lastModsJson.clear();
  modsEtag.clear();
  modsRefreshInFlight = false;
  bundleFetchInFlight = false;
  data.setModBundle("");
  images.clearRemote();
  for (auto& [subId, watchId] : modSubWatches) api.unwatch(watchId);
  modSubWatches.clear();
  // Mod images stream from the server that hosts the mods (callbacks land
  // on the main thread via Network::drain, like all texture creation).
  if (server.official) {
    images.setRemoteFetcher(nullptr);
  } else {
    images.setRemoteFetcher([this](const std::string& path, std::function<void(bool, const std::string&)> cb) {
      api.fetchText(path, [cb](int status, const std::string& body) { cb(status == 200, body); });
    });
  }
  userCount = ojson::object();
  hasUpdatedAccount = false;
  autoTrainingStarted = false;
  data.setMods(ojson());
  if (screen == Screen::Training || screen == Screen::Battle) screen = Screen::Menu;
  api.configure(&network, server);
  if (server.official) {
    // The official service has no /mods.json; it uses the base content only.
    data.setMods(ojson());
    modsLoaded = true;
    api.ensureAuth([this](bool ok, const std::string& error) { onAuth(ok, error); });
    return;
  }
  api.fetchMods([this](int status, const std::string& body, const std::string& etag) { onModsFetched(status, body, etag); });
  api.ensureAuth([this](bool ok, const std::string& error) { onAuth(ok, error); });
}

void App::onModsFetched(int status, const std::string& body, const std::string& etag) {
  modsEtag = etag;
  if (status == 200) {
    try {
      ojson j = ojson::parse(body);
      lastModsJson = body;
      data.setMods(j);
      modsLoaded = true;
      fetchModBundle();
      prefetchModImages();
      return;
    } catch (...) {
    }
  }
  data.setMods(ojson());
  modsLoaded = true;
}

void App::fetchModBundle() {
  if (server.official || bundleFetchInFlight) return;
  bundleFetchInFlight = true;
  // The server compiles every mod's style.css (and client code) into its web
  // bundle; the styles stream to us inside /main.js.
  api.fetchText("/main.js", [this](int status, const std::string& body) {
    bundleFetchInFlight = false;
    if (status != 200 || body.size() > 32u * 1024 * 1024) return;
    data.setModBundle(body);
    fprintf(stderr, "mods: streamed %zu mod styles from server bundle\n", data.modStyles().size());
    if (!modRuntime) {
        modRuntime = std::make_unique<ModRuntime>();
        ModRuntimeHost host;
        host.isModOn = [this](const std::string& id) { return data.isModOn(id); };
        host.modSettingsJson = [this](const std::string& id) { return data.modSettings(id).dump(); };
        host.modText = [this](const std::string& id, const std::string& key) -> std::optional<std::string> {
            // Desktop wording: the replays mod's browser "Download" is an
            // export to a local file here.
            if (id == "replays" && key == "download") return data.nativeText("replays.export");
            std::string t = data.modText(id, key);
            if (t.empty()) return std::nullopt;
            return t;
        };
        host.callAction = [this](const std::string& id, const std::string& name, const std::string& dataJson, int ticket) {
            ojson payload = ojson::object();
            payload["mode"] = roomMode;
            payload["roomId"] = roomId;
            try {
                payload["data"] = ojson::parse(dataJson);
            } catch (...) {
                payload["data"] = nullptr;
            }
            api.callFunction(id + ":" + name, payload, [this, ticket](bool ok, const ojson& res, const std::string&) {
                if (modRuntime) modRuntime->resolveTicket(ticket, ok ? res.dump() : "{}");
            });
        };
        host.callQuery = [this](const std::string& id, const std::string& name, const std::string& dataJson, int ticket) {
            ojson payload = ojson::object();
            try {
                payload["data"] = ojson::parse(dataJson);
            } catch (...) {
                payload["data"] = nullptr;
            }
            api.callFunction(id + ":" + name, payload, [this, ticket](bool ok, const ojson& res, const std::string&) {
                if (modRuntime) modRuntime->resolveTicket(ticket, ok ? res.dump() : "{}");
            });
        };
        host.playerData = [this](const std::string& id, int ticket) {
            std::string path = "playerData/" + id + "/" + api.identity().uid;
            api.getDoc(path, [this, ticket](bool ok, const ojson& doc, const std::string&) {
                if (modRuntime) modRuntime->resolveTicket(ticket, ok && doc.is_object() ? doc.dump() : "{}");
            });
        };
        host.playSound = [this](const std::string& name) { playModSound(name); };
        host.stateJson = [this]() {
            const Rules& r = data.rules();
            ojson rules = ojson::object();
            rules["startingHp"] = r.startingHp;
            rules["startingMp"] = r.startingMp;
            rules["startingCp"] = r.startingCp;
            rules["maxHp"] = r.maxHp;
            rules["maxMp"] = r.maxMp;
            rules["maxCp"] = r.maxCp;
            rules["initialItems"] = r.initialItems;
            rules["maxItems"] = r.maxItems;
            rules["minPlayers"] = r.minPlayers;
            rules["maxPlayers"] = r.maxPlayers;
            rules["maxTeams"] = r.maxTeams;
            rules["turnSeconds"] = r.turnSeconds;
            rules["animationPercent"] = r.animationPercent;
            rules["maxChatLength"] = r.maxChatLength;
            rules["confusionTurns"] = r.confusionTurns;
            rules["guardianLeavePercent"] = r.guardianLeavePercent;
            rules["guardianActionPercent"] = r.guardianActionPercent;
            rules["diseaseWorsenPercent"] = r.diseaseWorsenPercent;
            rules["devilPercent"] = r.devilPercent;
            rules["tearHealPercent"] = r.tearHealPercent;
            rules["broomItems"] = r.broomItems;
            rules["soapMiracles"] = r.soapMiracles;
            rules["tricksterItems"] = r.tricksterItems;
            rules["mpAttackMultiplier"] = r.mpAttackMultiplier;
            rules["doubleAttackStrikes"] = r.doubleAttackStrikes;
            rules["counterMultiplier"] = r.counterMultiplier;
            rules["dyingAttack"] = r.dyingAttack;
            rules["dyingHitRate"] = r.dyingHitRate;
            rules["tiebreakValues"] = r.tiebreakValues;
            ojson diseases = ojson::array();
            for (auto& d : r.diseases) {
                ojson e = ojson::object();
                e["id"] = d.id;
                e["damage"] = d.damage;
                diseases.push_back(e);
            }
            rules["diseases"] = diseases;
            ojson j = ojson::object();
            j["rules"] = rules;
            j["language"] = data.language();
            return j.dump();
        };
        host.roomJson = [this]() { return liteRoomJson().dump(); };
        host.modeJson = [this]() {
            ojson j = ojson::object();
            std::string key = screen == Screen::ModScreen && !pendingModScreen.empty() ? pendingModScreen
                            : roomMode.empty()                        ? data.currentMode()
                                                                      : roomMode;
            j["key"] = key;
            const ModeInfo* m = data.mode(key);
            j["index"] = m ? m->index : 0;
            return j.dump();
        };
        host.openScreen = [this](const std::string& id, const std::string& screen, const std::string& propsJson) {
            openModScreen(id, screen, propsJson);
        };
        host.openDialog = [this](int dialogId, const std::string& label) {
            if (getenv("GODFIELD_DEBUG_MODVIEWS")) fprintf(stderr, "mods: openDialog %d (%s)\n", dialogId, label.c_str());
            modDialogId = dialogId;
            modDialogLabel = label;
            pageScroll = 0;
            pageScrollMax = 0;
            openDialog(Dialog::ModContent);
        };
        host.catalogVersion = [this]() { return (long long)data.themeVersion(); };
        host.catalogJson = [this]() {
            uint64_t v = data.themeVersion();
            if (v != modCatalogCachedVersion) {
                modCatalogCachedVersion = v;
                ojson arr = ojson::array();
                for (auto& c : data.cards()) {
                    ojson e = ojson::object();
                    e["id"] = c.id;
                    e["key"] = c.key;
                    e["name"] = c.name;
                    e["category"] = c.shownCategory();
                    e["giftRate"] = c.giftRate;
                    e["imagePath"] = data.itemImagePath(c);
                    arr.push_back(e);
                }
                modCatalogJson = arr.dump();
            }
            return modCatalogJson;
        };
        host.gameText = [this](const std::string& group, const std::string& key) -> std::optional<std::string> {
            std::string t = data.text(group, key);
            if (t.empty()) return std::nullopt;
            return t;
        };
        host.scheduleTimer = [this](int timerId, int ms) {
            modTimers.push_back({frameNow + (uint64_t)std::max(0, ms), timerId});
        };
        host.subscribe = [this](int subId, const std::string& path) {
            if (modSubWatches.count(subId)) return;
            int watchId = api.watchDoc(path, [this, subId](const ojson& doc) {
                if (modRuntime) modRuntime->deliverSubscription(subId, doc.is_object() ? doc.dump() : "{}");
            });
            modSubWatches[subId] = watchId;
        };
        host.unsubscribe = [this](int subId) {
            auto it = modSubWatches.find(subId);
            if (it != modSubWatches.end()) {
                api.unwatch(it->second);
                modSubWatches.erase(it);
            }
        };
        host.cancelTimer = [this](int timerId) {
            modTimers.erase(std::remove_if(modTimers.begin(), modTimers.end(), [timerId](const std::pair<uint64_t, int>& e) { return e.second == timerId; }),
                            modTimers.end());
        };
        host.closeDialog = [this]() { closeDialog(); };
        host.createRoom = [this](const std::string& modeKey, const std::string& password, int ticket) {
            auto finish = [this, ticket]() {
                if (modRuntime) modRuntime->resolveTicket(ticket, "{}");
            };
            if (password.empty()) {
                chooseModeCard(modeKey);
                finish();
                return;
            }
            ojson payload = ojson::object();
            payload["mode"] = modeKey;
            payload["userName"] = config.userName;
            payload["password"] = password;
            api.callFunction("create-room", payload, [this, modeKey, finish](bool ok, const ojson& res, const std::string& err) {
                if (!ok) {
                    showToast(data.nativeText("app.createRoomFailed") + err, 4.0);
                    finish();
                    return;
                }
                std::string rid =
                    res.is_object() && res.contains("roomId") && res["roomId"].is_string() ? res["roomId"].get<std::string>() : "";
                if (!rid.empty()) enterRoom(modeKey, rid);
                finish();
            });
        };
        host.openMode = [this](const std::string& modeKey, const std::string& roomId_) {
            if (getenv("GODFIELD_DEBUG_MODVIEWS")) fprintf(stderr, "mods: openMode(%s, %s)\n", modeKey.c_str(), roomId_.c_str());
            if (!modeKey.empty() && !roomId_.empty()) enterRoom(modeKey, roomId_);
        };
        if (!modRuntime->init(host)) {
            fprintf(stderr, "mods: client runtime unavailable, client mods will not run\n");
            modRuntime.reset();
            return;
        }
    }
    std::vector<std::string> clientIds;
    for (auto& style : data.modStyles())
        if (style.hasClient) clientIds.push_back(style.id);
    modRuntime->loadBundle(body, clientIds);
  });
}

void App::checkModsChanged() {
  // Mirrors the web client's reloadIfModsChanged, applied live instead of
  // via a page reload: if the server restarted with other mods, refetch.
  if (server.official || modsRefreshInFlight || bundleFetchInFlight || modsEtag.empty() || !modsLoaded) return;
  modsRefreshInFlight = true;
  api.fetchModsVersion([this](int status, const std::string& etag) {
    modsRefreshInFlight = false;
    if (status != 200 || etag.empty() || etag == modsEtag) return;
    fprintf(stderr, "mods: server mods changed, refreshing\n");
    images.clearRemote();
    api.fetchMods([this](int s, const std::string& b, const std::string& e) { onModsFetched(s, b, e); });
  });
}

void App::prefetchModImages() {
    if (server.official) return;
    // Only absolute imageName paths are warmed eagerly (they exist solely on
    // the server). Ordinary mod-card images stream lazily the first time a
    // screen draws them (ImageCache::asset), which bounds the fetch burst.
    for (auto& card : data.cards()) {
        if (!card.imageName.empty() && card.imageName[0] == '/') images.prefetchRemote(data.itemImagePath(card));
    }
}

void App::onAuth(bool ok, const std::string& error) {
  if (!ok) {
    authFailed = true;
    authReady = false;
    authError = error;
    showToast(server.official ? (data.nativeText("app.officialSignInFailed") + error) : (data.nativeText("app.signInFailed") + error), 4.0);
    return;
  }
  authFailed = false;
  authReady = true;
  authError.clear();
  if (userCountWatch) api.unwatch(userCountWatch);
  startUserCountWatch();
  checkModsChanged();
  if (pendingEnter && !config.userName.empty()) {
    pendingEnter = false;
    submitName(config.userName);
  } else if (opts.autoEnter && !config.userName.empty() && screen == Screen::Home) {
    submitName(config.userName);
  }
}

void App::onUserCount(const ojson& doc) {
  if (doc.is_object()) userCount = doc;
}

void App::startUserCountWatch() {
  userCountWatch = api.watchDoc("status/user_count", [this](const ojson& doc) { onUserCount(doc); },
                                [this](long status) { onUserCountStatus(status); });
}

void App::onUserCountStatus(long status) {
  // A server restart can invalidate the session token: re-authenticate and
  // recreate the watch with the fresh token instead of retrying a dead one.
  if ((status == 403 || status == 401) && !recoveringUserCount) {
    recoveringUserCount = true;
    api.reauthenticate([this](bool ok) {
      recoveringUserCount = false;
      if (!ok) return;
      if (userCountWatch) { api.unwatch(userCountWatch); userCountWatch = 0; }
      startUserCountWatch();
    });
  }
}

void App::switchServer(const ServerEntry& entry) {
  closeDialog();
  connectToServer(entry, true);
  screen = Screen::Home;
  showToast(data.nativeText("server.toast") + entry.name, 2.0);
}

void App::addServer(const std::string& rawName, const std::string& rawUrl) {
  std::string url = normalizeUrl(rawUrl);
  if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) {
    addServerError = data.nativeText("server.urlError");
    return;
  }
  std::string name = trim(rawName);
  if (name.empty()) name = url;
  // Update an existing entry with the same URL, otherwise append.
  bool found = false;
  for (auto& s : config.servers) {
    if (s.url == url) { s.name = name; found = true; break; }
  }
  if (!found) {
    ServerEntry e;
    e.url = url;
    e.name = name;
    e.id = "srv-" + std::to_string(std::hash<std::string>{}(url));
    if (e.id == "official") e.id = "srv-official";
    config.servers.push_back(e);
  }
  saveConfig();
  addServerError.clear();
  serverNameInput.clear();
  serverUrlInput.clear();
  dialog = Dialog::Servers;
}

void App::removeServer(const std::string& id) {
  for (auto it = config.servers.begin(); it != config.servers.end(); ++it) {
    if (it->id == id) { config.servers.erase(it); break; }
  }
  if (config.selectedServer == id) config.selectedServer = "official";
  saveConfig();
  if (server.id == id) connectToServer(officialServer(), false);
}

void App::setLanguage(const std::string& lang) {
  config.language = lang;
  saveConfig();
  std::string err;
  data.loadBase(assetsDir, lang, &err);
  if (!lastModsJson.empty()) {
    try { data.setMods(ojson::parse(lastModsJson)); } catch (...) { data.setMods(ojson()); }
  } else {
    data.setMods(ojson());
  }
  // Refresh the name of the current mode setup.
  if (!roomId.empty()) data.enterSetup(roomMode, std::nullopt);
  closeDialog();
}

// ---------------------------------------------------------------- room / training

void App::chooseModeCard(const std::string& modeKey) {
  const ModeInfo* m = data.mode(modeKey);
  if (!m) return;
  if (authReady) checkModsChanged();
  if (!authReady) {
    if (!serverChosen) showToast(data.nativeText("app.selectServer"), 3.0);
    else if (authFailed) showToast(data.nativeText("app.signInFailed") + authError, 4.0);
    else showToast(data.nativeText("app.connecting"), 2.0);
    return;
  }
  // A streamed client mod's screen for this mode wins, like the web
  // client's modWithScreen (the mod must be on in the mode's setup).
  if (modRuntime) {
    for (auto& mod : data.mods()) {
      if (modRuntime->hasScreen(mod.id, modeKey) && data.isModOn(mod.id, data.setupForMode(modeKey))) {
        openModScreen(mod.id, modeKey, "{}");
        return;
      }
    }
  }
  // Queue modes (Royal Duel and mod queues) open their start page first;
  // private rooms ask for a password / room code before creating or joining.
  if (m->isQueue()) {
    duelMode = modeKey;
    duelRecordLoaded = false;
    duelRating = duelGames = -1;
    showRanking = false;
    rankingLoaded = false;
    screen = Screen::Duel;
    fetchDuelRecord();
    return;
  }
  // Open Melee has its own screen in the web client (the mod's room list):
  // it is open by design, so there is no password prompt - players pick a
  // listed room or create one by name. Creating sends the room name as the
  // private-base password, which is what makes the room findable by name.
  if (modeKey == "open-melee") {
    screen = Screen::OpenRooms;
    openRooms.clear();
    openRoomsLoaded = false;
    openRoomsScroll = 0;
    fetchOpenRooms();
    return;
  }
  if (m->index == 1) {
    // Hidden Melee (and other private-based modes without their own screen):
    // the web client asks for a password and requires a non-empty one; the
    // same password re-enters the room it created, which is how friends
    // join. The password is remembered and prefilled, like the web client.
    pendingPrivateMode = modeKey;
    privatePasswordInput = config.roomPassword;
    openDialog(Dialog::PrivateRoom);
    return;
  }
  ojson payload = ojson::object();
  payload["mode"] = modeKey;
  payload["userName"] = config.userName;
  if (m->base == "training") payload["lang"] = data.language();
  api.callFunction("create-room", payload, [this, modeKey](bool ok, const ojson& res, const std::string& err) {
    if (!ok) { showToast(data.nativeText("app.createRoomFailed") + err, 4.0); return; }
    std::string rid = res.is_object() && res.contains("roomId") && res["roomId"].is_string() ? res["roomId"].get<std::string>() : "";
    if (rid.empty()) { showToast(data.nativeText("app.noRoomId"), 3.0); return; }
    enterRoom(modeKey, rid);
  });
}

void App::enterRoom(const std::string& mode, const std::string& id) {
  if (dialog == Dialog::ModContent) closeDialog();
  roomModsDoc = ojson::object();
  trainingModsApplied = false;
  roomMode = mode;
  roomId = id;
  roomMember = false;
  joiningRoom = false;
  roomHasGame = false;
  roomState = RoomState{};
  lastSetupDump.clear();
  battle.reset();
  replaySnaps.clear();
  replaySaved = false;
  replaySavedPath.clear();
  replaySavedToastPending = false;
  replayLastCount = 0;
  activeFieldId.clear();
  activeBuffer = nullptr;
  activeSubmit = nullptr;
  if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
  data.enterSetup(mode, std::nullopt);
  const ModeInfo* mi = data.mode(mode);
  if (mi && mi->isQueue()) {
    screen = Screen::Queue;
    queueStartMs = nowMs;
  } else if (mi && mi->index == 1) {
    screen = Screen::Lobby;
  } else {
    screen = Screen::Training;
  }
  lastRoomActivityMs = nowMs;
  if (mi && mi->index == 1) startChatWatches();
  autoTrainingStarted = false;
  std::string path = "modes/" + mode + "/rooms/" + id;
  roomWatch = api.watchDoc(path, [this](const ojson& doc) { onRoomSnapshot(doc); },
                           [this](long status) { onRoomWatchStatus(status); });
}

void App::sendRoomAction(const std::string& action, const ojson& payload, bool activity, JsonCallback cb) {
  (void)activity;
  lastRoomActivityMs = nowMs;
  ojson p = payload.is_object() ? payload : ojson::object();
  p["mode"] = roomMode;
  p["roomId"] = roomId;
  api.callFunction(action, p, [this, cb, action](bool ok, const ojson& res, const std::string& err) {
    if (!ok && cb) cb(false, res, err);
    else if (cb) cb(true, res, err);
  });
}

void App::leaveRoom() {
  std::string leftMode = roomMode;
  if (dialog == Dialog::ModContent) closeDialog();
  if (roomId.empty()) { screen = Screen::Menu; return; }
  if (roomMember && !roomMode.empty()) {
    ojson p = ojson::object();
    p["mode"] = roomMode;
    p["roomId"] = roomId;
    api.callFunction("leave-room", p, [](bool, const ojson&, const std::string&) {});
  }
  if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
  stopChatWatches();
  battle.reset();
  replaySnaps.clear();
  replaySaved = false;
  replaySavedPath.clear();
  replaySavedToastPending = false;
  replayLastCount = 0;
  roomHasGame = false;
  roomMember = false;
  joiningRoom = false;
  roomMode.clear();
  roomId.clear();
  lastSetupDump.clear();
  data.enterSetup("training", std::nullopt);
  screen = Screen::Menu;
  // Leaving a room of a mode with a streamed screen returns to that
  // screen, like the web client's navigation.
  if (modRuntime && !leftMode.empty()) {
    for (auto& mod : data.mods()) {
      if (modRuntime->hasScreen(mod.id, leftMode) && data.isModOn(mod.id, data.setupForMode(leftMode))) {
        openModScreen(mod.id, leftMode, "{}");
        break;
      }
    }
  }
}

void App::startTraining() {
  if (roomId.empty()) return;
  const Rules& r = data.rules();
  int count = config.trainingPlayerCount ? config.trainingPlayerCount : r.minPlayers;
  count = std::clamp(count, r.minPlayers, r.maxPlayers);
  ojson p = ojson::object();
  p["lang"] = data.language();
  p["playerCount"] = count;
  if (config.trainingTiebreakGF >= 0) {
    if (std::find(r.tiebreakValues.begin(), r.tiebreakValues.end(), config.trainingTiebreakGF) != r.tiebreakValues.end())
      p["gf"] = config.trainingTiebreakGF;
  }
  play("click");
  sendRoomAction("start-game", p);
}

void App::resetGame() {
  if (replayActive) return;
  play("click");
  sendRoomAction("reset-game", ojson::object(), false, [this](bool ok, const ojson&, const std::string&) {
    if (ok) { battle.reset(); roomHasGame = false; }
  });
}

void App::onRoomWatchStatus(long status) {
  auto eject = [this](long code) {
    if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
    battle.reset();
    roomHasGame = false;
    roomMember = false;
    roomId.clear();
    roomMode.clear();
    recoveringRoom = false;
    roomRecoverAttempts = 0;
    data.enterSetup("training", std::nullopt);
    screen = Screen::Menu;
    showToast(code == 403 ? data.nativeText("app.noLongerInRoom") : data.nativeText("app.roomGone"), 3.0);
  };
  if (status == 404) {
    if (!roomId.empty()) eject(status);
    return;
  }
  if (status == 403 || status == 401) {
    if (roomId.empty() || recoveringRoom) return;
    if (roomRecoverAttempts >= 3) {
      eject(status);
      return;
    }
    // The session was invalidated (typically a server restart). Re-authenticate
    // and recreate the watch with the fresh token; the next snapshot rejoins
    // the room automatically when membership was dropped.
    recoveringRoom = true;
    roomRecoverAttempts++;
    std::string mode = roomMode, id = roomId;
    showToast(data.nativeText("app.reconnecting"), 3.0);
    api.reauthenticate([this, mode, id](bool ok) {
      recoveringRoom = false;
      if (!ok || roomId != id || roomMode != mode) return;
      if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
      std::string path = "modes/" + mode + "/rooms/" + id;
      roomWatch = api.watchDoc(path, [this](const ojson& doc) { onRoomSnapshot(doc); },
                               [this](long s) { onRoomWatchStatus(s); });
    });
  }
}

void App::startChatWatches() {
  stopChatWatches();
  chatLog.clear();
  chatQueue.clear();
  chatCrossing.clear();
  chatDraft.clear();
  chatToTeam = false;
  chatLastKey.clear();
  chatTeamKey = -1;
  chatNextSpawnAt = 0;
  if (roomId.empty()) return;
  std::string pathAll = "modes/" + roomMode + "/rooms/" + roomId + "/messages/all";
  chatAllStartedAt = nowMs;
  chatWatchAll = api.watchDoc(pathAll, [this](const ojson& d) { onChatDoc(d, false); });
  refreshChatAudience();
}

void App::stopChatWatches() {
  if (chatWatchAll) { api.unwatch(chatWatchAll); chatWatchAll = 0; }
  if (chatWatchTeam) { api.unwatch(chatWatchTeam); chatWatchTeam = 0; }
  chatTeamKey = -1;
}

void App::refreshChatAudience() {
  if (roomId.empty()) return;
  const ModeInfo* mi = data.mode(roomMode);
  if (!mi || mi->index != 1) return;
  int team = -1;
  if (battle && battle->self()) team = battle->self()->team;
  if (team <= 0) {
    if (chatWatchTeam) { api.unwatch(chatWatchTeam); chatWatchTeam = 0; }
    chatTeamKey = -1;
    if (chatToTeam) {
      chatDraft.clear();
      chatToTeam = false;
    }
    return;
  }
  if (chatTeamKey == team && chatWatchTeam) return;
  if (chatWatchTeam) { api.unwatch(chatWatchTeam); chatWatchTeam = 0; }
  chatTeamKey = team;
  chatTeamStartedAt = nowMs;
  std::string path = "modes/" + roomMode + "/rooms/" + roomId + "/messages/team" + std::to_string(team);
  chatWatchTeam = api.watchDoc(path, [this](const ojson& d) { onChatDoc(d, true); });
}

void App::onChatDoc(const ojson& doc, bool teamChannel) {
  // The server repeats the last message to a new listener; ignore the first
  // two seconds of each channel like the web client.
  double started = teamChannel ? chatTeamStartedAt : chatAllStartedAt;
  if (nowMs - started < 2000) return;
  if (!doc.is_object() || doc.empty()) return;
  std::string userId = (doc.contains("userId") && doc["userId"].is_string()) ? doc["userId"].get<std::string>() : "";
  std::string text = (doc.contains("text") && doc["text"].is_string()) ? doc["text"].get<std::string>() : "";
  if (text.empty()) return;
  std::string upd = (doc.contains("__documentUpdateTime") && doc["__documentUpdateTime"].is_string())
                         ? doc["__documentUpdateTime"].get<std::string>()
                         : "";
  std::string key = userId + "|" + text + "|" + upd;
  if (key == chatLastKey) return;
  chatLastKey = key;
  int inFlight = 0;
  for (auto& e : chatQueue) if (e.userId == userId) inFlight++;
  for (auto& c : chatCrossing) if (c.entry.userId == userId) inFlight++;
  if (inFlight >= 3) return; // MAX_CHAT_MESSAGES_PER_USER
  std::string sender;
  for (auto& u : roomState.users) {
    if (u.id == userId) { sender = u.name; break; }
  }
  if (sender.empty() && doc.contains("name") && doc["name"].is_string()) sender = doc["name"].get<std::string>();
  if (sender.empty()) sender = userId;
  ChatEntry entry{userId, sender, text, teamChannel};
  chatLog.push_back(entry);
  if (chatLog.size() > 40) chatLog.erase(chatLog.begin());
  chatQueue.push_back(entry);
}

bool App::sendChat() {
  std::string text = trim(chatDraft);
  if (text.empty()) return false;
  std::string selfUid = api.identity().uid;
  int inFlight = 0;
  for (auto& e : chatQueue) if (e.userId == selfUid) inFlight++;
  for (auto& c : chatCrossing) if (c.entry.userId == selfUid) inFlight++;
  if (inFlight >= 3) return false;
  ojson payload = ojson::object();
  payload["text"] = text;
  payload["team"] = (chatToTeam && chatTeamKey > 0) ? ojson(chatTeamKey) : ojson(nullptr);
  sendRoomAction("post-message", payload, true);
  chatDraft.clear();
  return true;
}

void App::fetchOpenRooms() {
  lastOpenListMs = nowMs;
  ojson payload = ojson::object();
  payload["data"] = nullptr;
  api.callFunction("open-melee:list", payload, [this](bool ok, const ojson& res, const std::string&) {
    openRoomsLoaded = ok;
    openRooms.clear();
    if (!ok || !res.is_object()) return;
    const ojson* rooms = nullptr;
    if (res.contains("rooms") && res["rooms"].is_array()) rooms = &res["rooms"];
    else if (res.contains("data") && res["data"].is_object() && res["data"].contains("rooms") && res["data"]["rooms"].is_array()) rooms = &res["data"]["rooms"];
    if (!rooms) return;
    auto geti = [](const ojson& j, const char* k, int def) {
      if (!j.is_object() || !j.contains(k)) return def;
      const ojson& v = j[k];
      if (v.is_number_integer()) return (int)v.get<long long>();
      if (v.is_number_unsigned()) return (int)v.get<unsigned long long>();
      if (v.is_number_float()) {
        double d = v.get<double>();
        if (std::isfinite(d) && std::floor(d) == d && std::fabs(d) < 1e9) return (int)d;
      }
      return def;
    };
    auto gets = [](const ojson& j, const char* k) {
      return (j.is_object() && j.contains(k) && j[k].is_string()) ? j[k].get<std::string>() : std::string();
    };
    for (auto& r : *rooms) {
      if (!r.is_object()) continue;
      OpenRoomInfo info;
      info.id = gets(r, "id");
      if (info.id.empty()) continue;
      info.name = gets(r, "name");
      info.state = gets(r, "state");
      if (info.state.empty()) info.state = "waiting";
      info.users = geti(r, "users", 0);
      info.gf = geti(r, "gf", 0);
      if (r.contains("limit") && !r["limit"].is_null()) { info.hasLimit = true; info.limit = geti(r, "limit", 0); }
      info.places = geti(r, "places", 0);
      if (r.contains("players") && r["players"].is_array()) {
        for (auto& pl : r["players"]) {
          int team = geti(pl, "team", 0);
          bool dead = pl.is_object() && pl.contains("dead") && pl["dead"].is_boolean() && pl["dead"].get<bool>();
          info.players.push_back({team, dead});
        }
      }
      openRooms.push_back(std::move(info));
    }
  });
}

void App::fetchDuelRecord() {
  if (duelMode.empty()) return;
  ojson payload = ojson::object();
  payload["mode"] = duelMode;
  api.callFunction("get-record", payload, [this](bool ok, const ojson& res, const std::string&) {
    duelRecordLoaded = true;
    if (!ok || !res.is_object()) { duelRating = duelGames = -1; return; }
    auto geti = [](const ojson& j, const char* k) {
      if (!j.contains(k)) return 0;
      const ojson& v = j[k];
      if (v.is_number_integer()) return (int)v.get<long long>();
      if (v.is_number_unsigned()) return (int)v.get<unsigned long long>();
      if (v.is_number_float()) {
        double d = v.get<double>();
        if (std::isfinite(d) && std::floor(d) == d) return (int)d;
      }
      return 0;
    };
    duelRating = 1500 + geti(res, "rating");
    duelGames = geti(res, "gameCount");
  });
}

void App::loadRanking() {
  if (rankingLoaded || duelMode.empty()) return;
  rankingLoaded = true;
  api.getDoc("rankings/" + duelMode, [this](bool ok, const ojson& doc, const std::string&) {
    rankingRows.clear();
    if (!ok || !doc.is_object() || !doc.contains("records") || !doc["records"].is_array()) return;
    int rank = 0;
    int previous = 0;
    bool first = true;
    for (auto& rec : doc["records"]) {
      if (!rec.is_object()) continue;
      std::string name = (rec.contains("userName") && rec["userName"].is_string()) ? rec["userName"].get<std::string>() : "";
      int rating = 0;
      if (rec.contains("rating") && rec["rating"].is_number_integer()) rating = (int)rec["rating"].get<long long>();
      else if (rec.contains("rating") && rec["rating"].is_number_unsigned()) rating = (int)rec["rating"].get<unsigned long long>();
      if (first || rating != previous) rank = (int)rankingRows.size() + 1;
      first = false;
      previous = rating;
      rankingRows.push_back({name, {rank, 1500 + rating}});
    }
  });
}

void App::onRoomSnapshot(const ojson& doc) {
  if (roomId.empty()) return;
  if (doc.is_null() || !doc.is_object() || doc.empty()) {
    if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
    battle.reset();
    roomHasGame = false;
    roomMember = false;
    roomId.clear();
    roomMode.clear();
    data.enterSetup("training", std::nullopt);
    if (dialog == Dialog::ModContent) closeDialog();
    screen = Screen::Menu;
    return;
  }
  roomRecoverAttempts = 0;
  if (doc.contains("mods") && doc["mods"].is_object()) {
    roomModsDoc = doc["mods"];
    if (getenv("GODFIELD_DEBUG_MODVIEWS")) {
      std::string keys;
      for (auto it = roomModsDoc.begin(); it != roomModsDoc.end(); ++it) keys += (keys.empty() ? "" : ",") + it.key();
      fprintf(stderr, "mods: room doc mods keys: %s\n", keys.c_str());
    }
  }
  // Setup (mods and rules) can change between battles.
  std::string dump = doc.contains("setup") ? doc["setup"].dump() : "";
  if (doc.contains("setup") && doc["setup"].is_object()) {
    if (dump != lastSetupDump) {
      lastSetupDump = dump;
      data.enterSetup(roomMode, parseRoomSetup(doc["setup"]));
    }
  } else if (!lastSetupDump.empty() || lastSetupDump.empty()) {
    if (lastSetupDump != "<default>") {
      lastSetupDump = "<default>";
      data.enterSetup(roomMode, std::nullopt);
    }
  }
  roomState = decodeRoomState(doc);
  std::string selfUid = api.identity().uid;
  bool member = false;
  for (auto& u : roomState.users) if (u.id == selfUid) { member = true; break; }
  if (!member) {
    bool wasDropped = false;
    if (doc.is_object() && doc.contains("droppedUserIds") && doc["droppedUserIds"].is_array()) {
      for (auto& v : doc["droppedUserIds"])
        if (v.is_string() && v.get<std::string>() == selfUid) wasDropped = true;
    }
    if (roomMember && !wasDropped) {
      // Removed by the owner (not dropped for absence): leave instead of rejoining.
      if (roomWatch) { api.unwatch(roomWatch); roomWatch = 0; }
      stopChatWatches();
      battle.reset();
      roomHasGame = false;
      roomMember = false;
      joiningRoom = false;
      roomMode.clear();
      roomId.clear();
      lastSetupDump.clear();
      recoveringRoom = false;
      roomRecoverAttempts = 0;
      data.enterSetup("training", std::nullopt);
      if (dialog == Dialog::ModContent) closeDialog();
      screen = Screen::Menu;
      showToast(data.nativeText("app.noLongerInRoom"), 3.0);
      return;
    }
    if (!joiningRoom && !config.userName.empty()) {
      joiningRoom = true;
      roomMember = false;
      ojson p = ojson::object();
      p["mode"] = roomMode;
      p["roomId"] = roomId;
      p["userName"] = config.userName;
      api.callFunction("join-room", p, [this](bool ok, const ojson&, const std::string& err) {
        joiningRoom = false;
        if (!ok) showToast(data.nativeText("app.joinRoomFailed") + err, 4.0);
      });
    }
    return;
  }
  roomMember = true;
  joiningRoom = false;

  if (!trainingModsApplied) {
    trainingModsApplied = true;
    const ModeInfo* mi = data.mode(roomMode);
    if (mi && mi->base == "training" && config.hasTrainingMods && config.trainingMods.is_object()) {
      // Reapply the remembered training mods choice once per room, like
      // the web client's rememberMods for Training.
      ojson payload = ojson::object();
      payload["mods"] = config.trainingMods.value("mods", ojson::array());
      payload["settings"] = config.trainingMods.value("settings", ojson::object());
      if (payload["mods"] != ojson(data.setup().mods) || payload["settings"] != data.setup().settings)
        sendRoomAction("set-mods", payload, true);
    }
  }

  if (roomState.game) {
    const GameState& g = *roomState.game;
    if (!battle) {
      replaySnaps.clear();
      replaySaved = false;
      replaySavedPath.clear();
      replaySavedToastPending = false;
      replaySelfUid = api.identity().uid;
      replaySetup = (doc.contains("setup") && doc["setup"].is_object()) ? doc["setup"] : ojson();
      replayLastCount = 0;
    }
    if (doc.contains("game") && doc["game"].is_object() && (long long)g.updateCount != (long long)replayLastCount) {
      replaySnaps.push_back(doc["game"]);
      replayLastCount = g.updateCount;
    }
    if (!battle) {
      battle = std::make_unique<Battle>(*this, g, api.identity().uid, roomMode);
      roomHasGame = true;
      screen = Screen::Battle;
    } else {
      battle->receive(g);
      roomHasGame = true;
      screen = Screen::Battle;
    }
    refreshChatAudience();
    // Write the file now (the snapshot just landed), but defer its toast
    // until the ending animations finish; see saveReplayToFile.
    if (g.isOver && config.autoSaveReplays && !replaySaved && replaySnaps.size() > 1) saveReplayToFile(false);
    config.lastMode = roomMode;
    config.lastRoomId = roomId;
    config.lastGameUpdatedAt = nowMs;
  } else {
    if (battle) battle.reset();
    roomHasGame = false;
    refreshChatAudience();
    if (screen == Screen::Battle) {
      const ModeInfo* mi = data.mode(roomMode);
      if (mi && mi->isQueue()) {
        // Duel/cup battle finished: leave the warmup room back to its start page.
        std::string mode = roomMode;
        leaveRoom();
        duelMode = mode;
        screen = Screen::Duel;
      } else if (mi && mi->index == 1) {
        screen = Screen::Lobby;
      } else {
        screen = Screen::Training;
      }
    }
    if (screen == Screen::Training && autoStartPending && !autoTrainingStarted && opts.startTraining) {
      autoTrainingStarted = true;
      autoStartPending = false;
      if (opts.trainingPlayers > 0) {
        config.trainingPlayerCount = opts.trainingPlayers;
        saveConfig();
      }
      startTraining();
    }
  }
}

// ---------------------------------------------------------------- dialogs

void App::drawDialogTrainingCount() {
  const Rules& r = data.rules();
  float w = 480, h = 380;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::lavender, 20);
  p.text(data.text("training", "players"), x, y + 25, 50, true, theme::brandBlue, 60, Align::Center, w);
  int minP = r.minPlayers, maxP = std::min(r.maxPlayers, 16);
  int cols = 3;
  float cellW = 140, cellH = 70, gapX = 10, gapY = 20;
  float gridW = cols * cellW + (cols - 1) * gapX;
  float gx = x + (w - gridW) / 2;
  float gy = y + 25 + 60 + 15;
  // CSS grid auto-placement: the first number is pinned to column (count - 1) % 3, and
  // the rest fill the remaining cells in row-major order.
  const int maxRows = 6;
  bool occupied[maxRows][3] = {};
  int pinnedCol = (minP - 1) % 3;
  occupied[0][pinnedCol] = true;
  int ar = 0, ac = 0;
  for (int count = minP; count <= maxP; count++) {
    int row, col;
    if (count == minP) {
      row = 0; col = pinnedCol;
    } else {
      while (ar < maxRows && occupied[ar][ac]) { ac++; if (ac >= 3) { ac = 0; ar++; } }
      if (ar >= maxRows) break;
      row = ar; col = ac;
      occupied[ar][ac] = true;
      ac++;
      if (ac >= 3) { ac = 0; ar++; }
    }
    Rect br{gx + col * (cellW + gapX), gy + row * (cellH + gapY), cellW, cellH};
    p.rect(br.x, br.y, br.w, br.h, theme::brandBlue, 10);
    p.text(std::to_string(count), br.x, br.y, 50, true, theme::lavender, 70, Align::Center, br.w, true);
    drawPressOverlay(*this, br, 10);
    if (clicked(br)) {
      play("click");
      config.trainingPlayerCount = (count == minP) ? 0 : count;
      saveConfig();
      closeDialog();
      return;
    }
  }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogTiebreak() {
  const Rules& r = data.rules();
  // Options: each Apocalypse value, then "None". The first option spans both columns when
  // the count is even, and the last ("None") always spans both, like the browser client.
  std::vector<int> values = r.tiebreakValues;
  values.push_back(-1);
  int n = (int)values.size();
  struct Item { int value; int col; int span; int row; };
  std::vector<Item> layout;
  int col = 0, row = 0;
  for (int i = 0; i < n; i++) {
    int span = ((i == 0 && n % 2 == 0) || i == n - 1) ? 2 : 1;
    if (span == 2) {
      if (col > 0) { col = 0; row++; }
      layout.push_back({values[i], 0, 2, row});
      row++;
    } else {
      layout.push_back({values[i], col, 1, row});
      col++;
      if (col == 2) { col = 0; row++; }
    }
  }

  float w = 480, h = 380;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::brand, 20, 2, theme::mint);
  p.text(data.text("private", "tiebreak"), x, y + 23, 40, true, theme::mint, 50, Align::Center, w);
  float gw = 2 * 200 + 20;
  float gx = x + (w - gw) / 2;
  float gy = y + 23 + 50 + 15;
  for (auto& item : layout) {
    float bx = gx + item.col * 220;
    float by = gy + item.row * 70;
    float bw = item.span == 2 ? 420 : 200;
    Rect br{bx, by, bw, 50};
    bool none = item.value < 0;
    if (none) {
      p.rect(br.x, br.y, br.w, br.h, theme::brand, 25, 2, theme::mint);
      p.text(data.text("private", "tiebreakNone"), br.x, br.y, 35, false, theme::mint, 50, Align::Center, br.w, true);
    } else {
      p.rect(br.x, br.y, br.w, br.h, theme::mint, 25);
      std::string val = std::to_string(item.value);
      float gfW = p.measure("G.F.", 35, true) + p.measure(val, 35, true);
      float gx0 = br.x + (br.w - gfW) / 2;
      p.text("G.F.", gx0, br.y, 35, true, theme::orangeDark, 50);
      p.text(val, gx0 + p.measure("G.F.", 35, true), br.y, 35, true, theme::pinkLight, 50);
    }
    drawPressOverlay(*this, br, 25);
    if (clicked(br)) {
      play("click");
      if (tiebreakForLobby) {
        ojson pl = ojson::object();
        pl["gf"] = item.value;
        sendRoomAction("set-tiebreak", pl, true);
      } else {
        config.trainingTiebreakGF = item.value;
        saveConfig();
      }
      closeDialog();
      return;
    }
  }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogAbandon() {
  float w = 480, h = 300;
  float x = (1080 - w) / 2, y = 30 + (660 - 300) / 2;
  p.rect(x, y, w, h, theme::roseWhisper, 20);
  Rect br{x + 20, y + 100, 440, 100};
  p.rect(br.x, br.y, br.w, br.h, theme::red, 20, 2, theme::cream);
  p.text(data.game("abandon"), br.x, br.y, 60, true, theme::roseWhisper, 100, Align::Center, br.w, true);
  drawPressOverlay(*this, br, 20);
  if (clicked(br)) {
    closeDialog();
    leaveRoom();
  }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogDeleteAccount() {
  float w = 560, h = 250;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::roseWhisper, 24);
  p.text(data.text("settings", "deleteAccount"), x + 20, y + 24, 40, true, theme::red, 60, Align::Center, w - 40, true);
  Rect br{x + 30, y + 110, w - 60, 104};
  p.rect(br.x, br.y, br.w, br.h, theme::red, 20);
  p.rect(br.x + 4, br.y + 4, br.w - 8, br.h - 8, Color(0, 0, 0, 0), 16, 2, theme::roseWhisper);
  p.text(data.text("settings", "delete"), br.x, br.y, 44, true, theme::roseWhisper, br.h, Align::Center, br.w, true);
  drawPressOverlay(*this, br, 20);
  if (clicked(br)) {
    closeDialog();
    api.deleteAccount([this](bool ok, const std::string& err) {
      if (!ok) {
        showToast(data.nativeText("app.signInFailed") + err, 4.0);
        return;
      }
      // Mint a fresh anonymous account so the client stays signed in.
      authReady = false;
      api.ensureAuth([this](bool aok, const std::string& e) { onAuth(aok, e); });
    });
  }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogImportAccount() {
  float w = 720, h = 320;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::mint, 20, 2, theme::brand);
  p.text(data.nativeText("settings.importAccount"), x, y + 16, 40, true, theme::brand, 54, Align::Center, w);
  Rect field{x + 30, y + 90, w - 60, 40};
  textField(*this, "account.import", field, accountImportInput, 8192, 20, theme::input, theme::olive, false, false,
            data.nativeText("settings.pasteAccountPh"));
  if (activeFieldId == "account.import") {
    activeSubmit = [this]() {
      if (applyAccountJson(accountImportInput)) {
        accountImportInput.clear();
        closeDialog();
      }
    };
  }
  Rect imp{x + 30, y + 150, 200, 48};
  p.rect(imp.x, imp.y, imp.w, imp.h, theme::brandBlue, 8);
  p.text(data.nativeText("settings.importAccount"), imp.x, imp.y, 24, true, theme::mint, imp.h, Align::Center, imp.w, true);
  drawPressOverlay(*this, imp, 8);
  if (clicked(imp)) {
    if (applyAccountJson(accountImportInput)) {
      accountImportInput.clear();
      closeDialog();
      return;
    }
  }
  Rect file{x + 250, y + 150, 260, 48};
  p.rect(file.x, file.y, file.w, file.h, theme::brandBlue, 8);
  p.text(data.nativeText("settings.importFromFile"), file.x, file.y, 24, true, theme::mint, file.h, Align::Center, file.w, true);
  drawPressOverlay(*this, file, 8);
  if (clicked(file)) pickAccountFileForImport();
  Rect close{x + w / 2 - 70, y + h - 46, 140, 32};
  p.rect(close.x, close.y, close.w, close.h, theme::brand, 8);
  p.text(data.nativeText("server.close"), close.x, close.y, 22, true, theme::mint, 32, Align::Center, close.w);
  drawPressOverlay(*this, close, 8);
  if (clicked(close)) { play("click"); closeDialog(); return; }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogCopyAccount() {
  float w = 720, h = 280;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::mint, 20, 2, theme::brand);
  p.text(data.nativeText("settings.copyAccount"), x, y + 16, 40, true, theme::brand, 54, Align::Center, w);
  // The account string itself, in a selectable field: double-click
  // selects it all, Ctrl+C copies the selection. The button below
  // copies everything in one go.
  Rect field{x + 30, y + 86, w - 60, 44};
  textField(*this, "account.copy", field, accountCopyText, 8192, 20, theme::input, theme::olive, false, false, "",
            true);
  p.text(data.nativeText("settings.copyAccountHint"), x + 30, y + 138, 20, false, theme::text, 28, Align::Left,
         w - 60, false, true);
  Rect copy{x + 30, y + 190, 200, 48};
  p.rect(copy.x, copy.y, copy.w, copy.h, theme::brandBlue, 8);
  p.text(data.nativeText("settings.copyAccount"), copy.x, copy.y, 24, true, theme::mint, copy.h, Align::Center, copy.w, true);
  drawPressOverlay(*this, copy, 8);
  if (clicked(copy)) {
    if (SDL_SetClipboardText(accountCopyText.c_str())) showToast(data.nativeText("settings.accountCopied"), 2.5);
  }
  Rect close{x + w - 230, y + 190, 200, 48};
  p.rect(close.x, close.y, close.w, close.h, theme::brand, 8);
  p.text(data.nativeText("server.close"), close.x, close.y, 24, true, theme::mint, close.h, Align::Center, close.w, true);
  drawPressOverlay(*this, close, 8);
  if (clicked(close)) { play("click"); closeDialog(); return; }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogReplayHand() {
  int rows = 1 + (int)replayPlayers.size(); // "No hand" plus every player
  float w = 480, h = 104 + rows * 46.0f;
  float x = (1080 - w) / 2, y = 30 + std::max(0.0f, (660 - h) / 2);
  p.rect(x, y, w, h, theme::mint, 20, 2, theme::brand);
  p.text(data.nativeText("replays.whoseHand"), x, y + 14, 36, true, theme::brand, 48, Align::Center, w);
  int rowIdx = 0;
  auto row = [&](int fighterId, const std::string& label) {
    Rect r{x + 24, y + 72 + rowIdx * 46.0f, w - 48, 40};
    bool on = replayViewerId == fighterId;
    p.rect(r.x, r.y, r.w, r.h, on ? theme::mint : theme::neutral, 8, 1, theme::olive);
    p.text(label, r.x + 12, r.y, 24, true, theme::brand, r.h, Align::Left, r.w - 24, true);
    drawPressOverlay(*this, r, 8);
    if (clicked(r)) {
      play("click");
      replayViewerId = fighterId;
      closeDialog();
      // Rebuild at the current moment (web watchAs), one step back
      // while an update is mid-animation.
      int pos = replayFeedPos - (battle && battle->isPlaying() ? 1 : 0);
      seekReplay(pos);
      return true;
    }
    rowIdx++;
    return false;
  };
  if (row(0, data.nativeText("replays.noHand"))) return;
  for (auto& e : replayPlayers)
    if (row(e.first, e.second)) return;
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogKickUser() {
  float w = 480, h = 300;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::roseWhisper, 20);
  p.text(kickUserName, x + 20, y + 24, 40, true, theme::brand, 60, Align::Center, w - 40, true);
  Rect br{x + 20, y + 110, w - 40, 104};
  p.rect(br.x, br.y, br.w, br.h, theme::red, 20);
  p.rect(br.x + 4, br.y + 4, br.w - 8, br.h - 8, Color(0, 0, 0, 0), 16, 2, theme::roseWhisper);
  p.text(data.text("private", "kick"), br.x, br.y, 44, true, theme::roseWhisper, br.h, Align::Center, br.w, true);
  drawPressOverlay(*this, br, 20);
  if (clicked(br)) {
    play("click");
    closeDialog();
    ojson pl = ojson::object();
    pl["userId"] = kickUserId;
    sendRoomAction("kick-user", pl, true);
    return;
  }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogPrivateRoom() {
  // The web client's password form for Hidden Melee: one password field
  // and a submit button. The password is required (an empty one does
  // nothing), remembered in the config, and creating with a password
  // that already has a room re-enters that room - that is how friends
  // join a hidden (unlisted) room.
  float w = 480, h = 300;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::mint, 20);
  p.text(data.text("menu", "roomPassword"), x + 30, y + 34, 24, true, theme::olive, 30);
  Rect passF{x + 30, y + 74, w - 60, 40};
  textField(*this, "priv.pass", passF, privatePasswordInput, 20, 22, theme::input, theme::olive, false, false,
            data.text("menu", "roomPassword"));
  std::string mode = pendingPrivateMode;
  auto doSubmit = [this, mode]() {
    std::string pw = trim(privatePasswordInput);
    config.roomPassword = pw;
    saveConfig();
    if (pw.empty()) return; // the web form refuses an empty password
    closeDialog();
    ojson payload = ojson::object();
    payload["mode"] = mode;
    payload["userName"] = config.userName;
    payload["password"] = pw;
    api.callFunction("create-room", payload, [this, mode](bool ok, const ojson& res, const std::string& err) {
      if (!ok) { showToast(data.nativeText("app.createRoomFailed") + err, 4.0); return; }
      std::string rid = res.is_object() && res.contains("roomId") && res["roomId"].is_string() ? res["roomId"].get<std::string>() : "";
      if (rid.empty()) { showToast(data.nativeText("app.noRoomId"), 3.0); return; }
      enterRoom(mode, rid);
    });
  };
  if (activeFieldId == "priv.pass") activeSubmit = [doSubmit]() { doSubmit(); };
  Rect submit{x + 20, y + 170, w - 40, 76};
  p.rect(submit.x, submit.y, submit.w, submit.h, theme::brandBlue, 10, 2, theme::brand);
  p.text(data.text("menu", "setRoomPassword"), submit.x, submit.y, 30, true, theme::mint, submit.h, Align::Center, submit.w, true);
  drawPressOverlay(*this, submit, 10);
  if (clicked(submit)) { play("click"); doSubmit(); return; }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogOpenRoom() {
  // The open-melee mod's new-room form: a room name (defaulting to
  // "<name>'s room", 20 characters max). The name doubles as the room's
  // password on the server, de-duplicated against the listed rooms so
  // every open room stays findable by its name.
  auto modText = [this](const char* key, const char* fallback) {
    std::string t = data.text("mod:open-melee", key);
    return t.empty() ? std::string(fallback) : t;
  };
  float w = 480, h = 300;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::mint, 20);
  p.text(modText("roomName", "Room Name"), x + 30, y + 34, 24, true, theme::olive, 30);
  Rect nameF{x + 30, y + 74, w - 60, 40};
  textField(*this, "openroom.name", nameF, openRoomNameInput, 20, 22, theme::input, theme::olive, false, false,
            modText("roomName", "Room Name"));
  auto doSubmit = [this]() {
    std::string name = trim(openRoomNameInput);
    if (name.empty()) return;
    for (int suffix = 2;; suffix++) {
      bool taken = false;
      for (auto& r : openRooms) if (r.name == name) { taken = true; break; }
      if (!taken) break;
      name = trim(openRoomNameInput) + " " + std::to_string(suffix);
    }
    closeDialog();
    ojson payload = ojson::object();
    payload["mode"] = "open-melee";
    payload["userName"] = config.userName;
    payload["password"] = name;
    api.callFunction("create-room", payload, [this](bool ok, const ojson& res, const std::string& err) {
      if (!ok) { showToast(data.nativeText("app.createRoomFailed") + err, 4.0); return; }
      std::string rid = res.is_object() && res.contains("roomId") && res["roomId"].is_string() ? res["roomId"].get<std::string>() : "";
      if (rid.empty()) { showToast(data.nativeText("app.noRoomId"), 3.0); return; }
      enterRoom("open-melee", rid);
    });
  };
  if (activeFieldId == "openroom.name") activeSubmit = [doSubmit]() { doSubmit(); };
  Rect submit{x + 20, y + 170, w - 40, 76};
  p.rect(submit.x, submit.y, submit.w, submit.h, theme::brandBlue, 10, 2, theme::brand);
  p.text(modText("create", "Create"), submit.x, submit.y, 30, true, theme::mint, submit.h, Align::Center, submit.w, true);
  drawPressOverlay(*this, submit, 10);
  if (clicked(submit)) { play("click"); doSubmit(); return; }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

void App::drawDialogServers() {
  auto entries = servers();
  float w = 760;
  float listH = 52 * (float)entries.size();
  float h = 84 + listH + 136 + (addServerError.empty() ? 0.0f : 28.0f);
  float x = (1080 - w) / 2, y = 30 + std::max(20.0f, (660 - h) * 0.5f);
  p.rect(x, y, w, h, theme::mint, 20, 2, theme::brand);
  p.text(data.nativeText("server.title"), x, y + 16, 44, true, theme::brand, 58, Align::Center, w);
  float cy = y + 84;
  for (auto& e : entries) {
    Rect row{x + 30, cy, w - 60, 48};
    bool current = e.id == server.id || (e.url == server.url && !server.official && e.official == server.official);
    p.rect(row.x, row.y, row.w, row.h, current ? theme::brandBlue : theme::brand, 10);
    p.text(e.name + (e.official ? "" : "  -  " + e.url), row.x + 14, row.y, 26, true, current ? theme::cream : theme::mint, 48, Align::Left, row.w - 120, true);
    if (!e.official) {
      Rect del{row.x + row.w - 96, row.y + 8, 84, 32};
      p.rect(del.x, del.y, del.w, del.h, theme::red, 8);
      p.text(data.nativeText("server.remove"), del.x, del.y, 20, true, theme::mint, 32, Align::Center, del.w, true);
      drawPressOverlay(*this, del, 8);
      if (clicked(del)) {
        play("click");
        std::string id = e.id;
        removeServer(id);
        return;
      }
    } else {
      Rect tag{row.x + row.w - 90, row.y + 8, 76, 32};
      p.rect(tag.x, tag.y, tag.w, tag.h, theme::lavender, 8);
      p.text(data.nativeText("server.builtin"), tag.x, tag.y, 18, false, theme::brandBlue, 32, Align::Center, tag.w, true);
    }
    Rect clickRow{row.x, row.y, row.w - (e.official ? 100 : 106), row.h};
    drawPressOverlay(*this, clickRow, 10);
    if (clicked(clickRow)) {
      play("click");
      switchServer(e);
      return;
    }
    cy += 52;
  }
  // Add-server form.
  float fy = cy + 10;
  p.text(data.nativeText("server.addTitle"), x + 30, fy, 26, true, theme::brand, 34);
  Rect nf{x + 30, fy + 38, 220, 34};
  Rect uf{x + 260, fy + 38, w - 290 - 130, 34};
  textField(*this, "srv.name", nf, serverNameInput, 32, 22, theme::input, theme::olive, false, false, data.nativeText("server.namePh"));
  textField(*this, "srv.url", uf, serverUrlInput, 256, 22, theme::input, theme::olive, false, false, data.nativeText("server.urlPh"));
  if (activeFieldId == "srv.name" || activeFieldId == "srv.url") {
    activeSubmit = [this]() {
      addServer(serverNameInput, serverUrlInput);
      activeFieldId.clear();
      activeBuffer = nullptr;
    };
  }
  Rect add{uf.x + uf.w + 10, uf.y, 120, 34};
  p.rect(add.x, add.y, add.w, add.h, theme::brandBlue, 8);
  p.text(data.nativeText("server.addButton"), add.x, add.y, 24, true, theme::mint, 34, Align::Center, add.w);
  drawPressOverlay(*this, add, 8);
  if (clicked(add)) {
    addServer(serverNameInput, serverUrlInput);
    return;
  }
  if (!addServerError.empty()) p.text(addServerError, x + 30, fy + 78, 20, false, theme::red, 26);
  Rect close{x + w / 2 - 70, y + h - 46, 140, 32};
  p.rect(close.x, close.y, close.w, close.h, theme::brand, 8);
  p.text(data.nativeText("server.close"), close.x, close.y, 22, true, theme::mint, 32, Align::Center, close.w);
  drawPressOverlay(*this, close, 8);
  if (clicked(close)) { play("click"); closeDialog(); return; }
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(Rect{x, y, w, h}, mx, my)) closeDialog();
}

void App::drawDialogLanguage() {
  float w = 560, h = 430;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::mint, 20, 2, theme::brand);
  p.text(data.text("settings", "language"), x, y + 16, 40, true, theme::brand, 54, Align::Center, w);
  auto keys = GameData::allLanguageKeys();
  float cellW = 250, cellH = 48;
  for (size_t i = 0; i < keys.size(); i++) {
    int col = (int)i % 2, row = (int)i / 2;
    Rect br{x + 20 + col * (cellW + 20), y + 78 + row * (cellH + 8), cellW, cellH};
    bool cur = keys[i] == data.language();
    p.rect(br.x, br.y, br.w, br.h, cur ? theme::brandBlue : theme::brand, 10);
    std::string label = data.text("langNames", keys[i]);
    if (label.empty()) label = keys[i];
    p.text(label, br.x, br.y, 26, true, theme::mint, cellH, Align::Center, br.w, true);
    drawPressOverlay(*this, br, 10);
    if (clicked(br)) { play("click"); setLanguage(keys[i]); return; }
  }
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(Rect{x, y, w, h}, mx, my)) closeDialog();
}

void App::drawDialogs() {
  p.rect(0, 30, 1080, 660, Color(0, 0, 0, 0.75f));
  switch (dialog) {
    case Dialog::TrainingCount: drawDialogTrainingCount(); break;
    case Dialog::Tiebreak: drawDialogTiebreak(); break;
    case Dialog::Abandon: drawDialogAbandon(); break;
    case Dialog::DeleteAccount: drawDialogDeleteAccount(); break;
    case Dialog::ImportAccount: drawDialogImportAccount(); break;
    case Dialog::CopyAccount: drawDialogCopyAccount(); break;
    case Dialog::ReplayHand: drawDialogReplayHand(); break;
    case Dialog::PrivateRoom: drawDialogPrivateRoom(); break;
    case Dialog::OpenRoomName: drawDialogOpenRoom(); break;
    case Dialog::RoomMods: drawDialogRoomMods(); break;
    case Dialog::ModContent: drawDialogModContent(); break;
    case Dialog::KickUser: drawDialogKickUser(); break;
    case Dialog::Servers: drawDialogServers(); break;
    case Dialog::Language: drawDialogLanguage(); break;
    default: break;
  }
  // Streamed mods' additions after the dialog host (flash-look's cancel
  // button under the dialog).
  if (modRuntime && dialog != Dialog::None) {
    ModVNode added = modRuntime->renderAdded("DialogHost", "{}", "after");
    if (!added.type.empty()) drawModVNode(*this, added, 440, 648, 200, 24);
  }
}

// ---------------------------------------------------------------- bars

void App::drawTopBar() {
  p.rect(0, 0, 1080, 30, theme::bar);
  auto face = [&](const Rect& r, const char* svg, const std::string& label, bool backStyle) {
    // Bar button face: button rect has 3px top/bottom, 10px left/right padding.
    Rect fr{r.x + 10, r.y + 3, r.w - 20, 24};
    p.rect(fr.x, fr.y, fr.w, fr.h, theme::barFace, 5);
    if (backStyle) {
      Texture t = images.svg(svg, 96, 96);
      p.icon(t, fr.x + fr.w / 2 - 12, fr.y + fr.h / 2 - 12, 24, 24, theme::barText);
    } else {
      // Center the icon+label group within the face.
      Texture t = images.svg(svg, 96, 96);
      float labelSize = p.fitSize(label, 20, false, fr.w - 50);
      float tw = p.measure(label, labelSize, false);
      float ix = fr.x + std::max(2.0f, (fr.w - (24 + 6 + tw)) * 0.5f);
      p.icon(t, ix, fr.y, 24, 24, theme::barText);
      p.text(label, ix + 30, fr.y, labelSize, false, theme::barText, 24, Align::Left, fr.w - (ix - fr.x) - 34);
    }
    drawPressOverlay(*this, r, 5);
  };
  bool settingsOrHome = screen == Screen::Home || screen == Screen::Settings;
  float titleX = 130;
  if (screen == Screen::Home && !bibleOpen && !privacyOpen && !creditsOpen && !replayOpen) {
    // Server selector button (not part of the original page, kept small).
    Rect sb{10, 0, 190, 30};
    Rect fr{sb.x + 10, sb.y + 3, sb.w - 20, 24};
    p.rect(fr.x, fr.y, fr.w, fr.h, theme::barFace, 5);
    p.text(data.nativeText("server.toast") + server.name, fr.x + 6, fr.y, 18, false, theme::barText, 24, Align::Center, fr.w - 12, true);
    drawPressOverlay(*this, sb, 5);
    if (clicked(sb)) { play("click"); openDialog(Dialog::Servers); }
  } else if (canGoBack()) {
    Rect br{0, 0, 120, 30};
    face(br, icons::BACK_ICON, "", true);
    if (clicked(br)) { goBack(); }
  }
  // Title.
  std::string title;
  if (replayOpen) title = data.nativeText("replays.title");
  else if (creditsOpen) title = data.nativeText("settings.credits");
  else if (privacyOpen) title = data.text("settings", "privacyPolicy");
  else if (bibleOpen) title = data.text("reference", "reference");
  else if (screen == Screen::Settings) title = data.text("settings", "settings");
  else if (screen == Screen::Duel) title = data.modeName(duelMode);
  else if (screen == Screen::OpenRooms) title = data.modeName("open-melee");
  else if (screen == Screen::ModScreen) {
    title = data.modText(pendingModScreenId, pendingModScreen);
    if (title.empty()) title = data.modeName(pendingModScreen);
    if (title.empty()) title = pendingModScreen;
  }
  else if (!roomMode.empty() && (screen == Screen::Training || screen == Screen::Battle || screen == Screen::Lobby || screen == Screen::Queue)) title = data.modeName(roomMode);
  if (!title.empty()) p.text(title, titleX, 4, 22, true, theme::mint, 24, Align::Left, 330, true);
  // Streamed mods' additions after the private (room) bar: flash-look's
  // user-list toggle sits beside the title in room screens.
  if (modRuntime && !roomId.empty() &&
      (screen == Screen::Lobby || screen == Screen::Training || screen == Screen::Battle || screen == Screen::Queue)) {
    ojson props = ojson::object();
    props["room"] = liteRoomJson();
    ModVNode added = modRuntime->renderAdded("PrivateBar", props.dump(), "after");
    if (!added.type.empty()) drawModVNode(*this, added, 630, 2, 120, 20);
  }
  // Doom counter (G.F.) shown during a battle.
  if (screen == Screen::Battle && battle && battle->hasStarted) {
    bool limited = battle->doomLimit >= 0;
    bool dark = limited && battle->doomCount >= battle->doomLimit;
    float w = limited ? 160 : 120, x = limited ? 460 : 480;
    p.rect(x, 1, w, 28, dark ? theme::ink : theme::mint, 14, 2, theme::brand);
    std::string head = "G.F.";
    std::string rest = std::to_string(battle->doomCount) + (limited ? "/" + std::to_string(battle->doomLimit) : "");
    float tw = p.measure(head, 20, true) + p.measure(rest, 20, true);
    float tx = x + (w - tw) * 0.5f;
    p.text(head, tx, 1, 20, true, theme::orangeDark, 24, Align::Left, 0);
    p.text(rest, tx + p.measure(head, 20, true), 1, 20, true, theme::pinkLight, 24, Align::Left, 0);
  }
  // Streamed mods' bar buttons, left of the Reference button.
  if (modRuntime && !bibleOpen) {
    auto buttons = modRuntime->renderButtons("barButtons");
    float bx = 880 - 118.0f * (float)buttons.size();
    for (auto& node : buttons) {
      if (bx < 460) break;
      drawModVNode(*this, node, bx, 0, 110, 20);
      bx += 118;
    }
  }
  // Reference button on the right.
  Rect rb{880, 0, 200, 30};
  face(rb, icons::REFERENCE_ICON, data.text("reference", "reference"), false);
  if (clicked(rb)) { toggleBible(); }
  (void)settingsOrHome;
}

// The replays mod's footer controls (web ReplayControls): step back,
// play/pause, step forward, seekbar with position, speed cycler
// (1x/2x/4x), and the whose-hand dropdown. Drawn in place of the
// bottom bar's middle content while a replay plays; volume stays.
void App::drawReplayControls() {
  int count = (int)replayFrames.size();
  int end = std::max(0, count - 1);
  auto iconBtn = [&](const Rect& r, const char* svg, bool enabled, const std::function<void()>& fn) {
    Rect fr{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
    p.rect(fr.x, fr.y, fr.w, fr.h, theme::barFace, 5);
    Texture t = images.svg(svg, 96, 96);
    p.icon(t, fr.x + fr.w / 2 - 10, fr.y + fr.h / 2 - 10, 20, 20,
           theme::barText.withAlpha(enabled ? 1.0f : 0.35f));
    if (enabled) drawPressOverlay(*this, r, 5);
    if (enabled && clicked(r)) { play("click"); fn(); }
  };
  bool playingNow = battle && battle->isPlaying();
  iconBtn(Rect{210, 692, 36, 26}, icons::PREV_ICON, replayFeedPos > 0, [this] { seekReplay(replayFeedPos - 1); });
  iconBtn(Rect{250, 692, 36, 26}, replayPlaying ? icons::PAUSE_ICON : icons::PLAY_ICON, true, [this, end] {
    if (replayPlaying) {
      replayPlaying = false;
    } else {
      if (replayFeedPos >= end && battle && !battle->isPlaying()) seekReplay(0); // restart from the top
      replayPlaying = true;
    }
  });
  iconBtn(Rect{290, 692, 36, 26}, icons::NEXT_ICON, replayFeedPos < end || playingNow, [this] {
    seekReplay(replayFeedPos + (battle && battle->isPlaying() ? 0 : 1));
  });
  // Seekbar: press and drag (or click) to jump; playback resumes from
  // the new frame on release.
  Rect seek{334, 702, 340, 6};
  auto posFromX = [&](float x) {
    float f = std::clamp((x - seek.x) / seek.w, 0.0f, 1.0f);
    return (int)std::lround(f * (float)end);
  };
  if (hover(seek)) hoverPointer = true;
  if (mouseDown && !prevMouseDown && hover(seek)) replaySeekDragging = true;
  int shownPos = replaySeekDragging ? posFromX(mx) : replayFeedPos;
  float frac = count > 0 ? (float)(shownPos + 1) / (float)count : 0.0f;
  p.rect(seek.x, seek.y, seek.w, seek.h, theme::mint.withAlpha(0.35f), 3);
  p.rect(seek.x, seek.y, seek.w * frac, seek.h, theme::mint, 3);
  p.rect(seek.x + seek.w * frac - 6, 698, 12, 14, theme::mint, 6);
  if (replaySeekDragging && !mouseDown) {
    replaySeekDragging = false;
    bool wasPlaying = replayPlaying;
    seekReplay(posFromX(mx));
    replayPlaying = wasPlaying && shownPos < end;
  }
  std::string posText = std::to_string(std::max(0, shownPos) + 1) + "/" + std::to_string(count);
  p.text(posText, 682, 690, 18, false, theme::mint, 30, Align::Left, 56, true);
  // Speed cycler: 1x -> 2x -> 4x -> 1x.
  Rect spd{742, 692, 52, 26};
  p.rect(spd.x, spd.y, spd.w, spd.h, theme::barFace, 5);
  static const char* speedLabels[3] = {"1x", "2x", "4x"};
  p.text(speedLabels[std::clamp(replaySpeedIdx, 0, 2)], spd.x, spd.y, 19, true, theme::barText, spd.h,
         Align::Center, spd.w, true);
  drawPressOverlay(*this, spd, 5);
  if (clicked(spd)) { play("click"); replaySpeedIdx = (replaySpeedIdx + 1) % 3; }
  // Whose-hand dropdown button: opens the player list dialog. Sized to end
  // before the volume controls at the right (mute icon starts at x=920).
  Rect hand{798, 692, 110, 26};
  p.rect(hand.x, hand.y, hand.w, hand.h, theme::barFace, 5);
  std::string handLabel = data.nativeText("replays.noHand");
  if (replayViewerId > 0) {
    for (auto& e : replayPlayers)
      if (e.first == replayViewerId) { handLabel = e.second; break; }
  }
  p.text(handLabel, hand.x + 8, hand.y, 18, false, theme::barText, hand.h, Align::Left, hand.w - 36, true);
  Texture chev = images.svg(icons::CHEVRON_DOWN_ICON, 96, 96);
  p.icon(chev, hand.x + hand.w - 26, hand.y + 3, 20, 20, theme::barText);
  drawPressOverlay(*this, hand, 5);
  if (clicked(hand)) { play("click"); openDialog(Dialog::ReplayHand); }
  (void)playingNow;
}

void App::drawBottomBar() {
  p.rect(0, 690, 1080, 30, theme::bar);
  bool inReplay = replayActive && battle != nullptr;
  if (!inReplay && !config.userName.empty()) p.text(config.userName, 10, 690, 20, false, theme::barInk, 30, Align::Center, 200, true);
  auto face = [&](const Rect& r, const char* svg, const std::string& label) {
    Rect fr{r.x + 10, r.y + 3, r.w - 20, 24};
    p.rect(fr.x, fr.y, fr.w, fr.h, theme::barFace, 5);
    Texture t = images.svg(svg, 96, 96);
    float labelSize = p.fitSize(label, 20, false, fr.w - 50);
    float tw = p.measure(label, labelSize, false);
    float ix = fr.x + std::max(2.0f, (fr.w - (24 + 6 + tw)) * 0.5f);
    p.icon(t, ix, fr.y, 24, 24, theme::barText);
    p.text(label, ix + 30, fr.y, labelSize, false, theme::barText, 24, Align::Left, fr.w - (ix - fr.x) - 34);
    drawPressOverlay(*this, r, 5);
  };
  const ModeInfo* roomMi = data.mode(roomMode);
  bool privateChat = roomMi && roomMi->index == 1 && !roomId.empty() && (screen == Screen::Lobby || screen == Screen::Battle);
  if (inReplay) {
    drawReplayControls();
  } else if (privateChat) {
    if (!chatHidden) {
      std::string audience = data.text("private", chatToTeam ? "chatToTeam" : "chatToAll");
      textField(*this, "chat.draft", Rect{215, 693, 380, 24}, chatDraft, (size_t)std::max(1, data.rules().maxChatLength), 18,
                theme::input, theme::olive, false, false, audience);
      if (activeFieldId == "chat.draft") {
        activeSubmit = [this]() { sendChat(); };
      }
      Rect aud{605, 692, 150, 26};
      p.rect(aud.x, aud.y, aud.w, aud.h, theme::barFace, 5);
      Texture at = images.svg(chatToTeam ? icons::TEAM_CHAT_ICON : icons::ALL_CHAT_ICON, 96, 96);
      bool audOn = chatTeamKey > 0;
      p.icon(at, aud.x + 6, aud.y + 1, 24, 24, theme::barText.withAlpha(audOn ? 1.0f : 0.45f));
      p.text(audience, aud.x + 34, aud.y + 1, 18, false, theme::barText.withAlpha(audOn ? 1.0f : 0.45f), 24, Align::Left, aud.w - 40, true);
      drawPressOverlay(*this, aud, 5);
      if (audOn && clicked(aud)) { play("click"); chatToTeam = !chatToTeam; }
      Rect hist{765, 692, 110, 26};
      p.rect(hist.x, hist.y, hist.w, hist.h, theme::barFace, 5);
      Texture ht = images.svg(icons::HISTORY_ICON, 96, 96);
      p.icon(ht, hist.x + 6, hist.y + 1, 24, 24, theme::barText);
      p.text(data.text("private", "chatLog"), hist.x + 34, hist.y + 1, 18, false, theme::barText, 24, Align::Left, hist.w - 40, true);
      drawPressOverlay(*this, hist, 5);
      if (clicked(hist)) { play("click"); chatLogOpen = !chatLogOpen; }
    }
    Rect hideBtn{885, 692, 30, 26};
    p.rect(hideBtn.x, hideBtn.y, hideBtn.w, hideBtn.h, theme::barFace, 5);
    Texture he = images.svg(icons::HIDDEN_CHAT_ICON, 96, 96);
    p.icon(he, hideBtn.x + 3, hideBtn.y + 1, 24, 24, theme::barText.withAlpha(chatHidden ? 1.0f : 0.65f));
    drawPressOverlay(*this, hideBtn, 5);
    if (clicked(hideBtn)) { play("click"); chatHidden = !chatHidden; }
  } else if (screen == Screen::Home || screen == Screen::Settings) {
    Rect sb{440, 690, 200, 30};
    face(sb, icons::SETTINGS_ICON, data.text("settings", "settings"));
    if (clicked(sb)) toggleSettings();
  } else if (screen == Screen::Menu && data.isModOn("replays")) {
    // The replays mod's bottom-bar button (web shows it centered on the menu).
    Rect sb{440, 690, 200, 30};
    face(sb, icons::HISTORY_ICON, data.nativeText("replays.title"));
    if (clicked(sb)) { play("click"); replayOpen = true; wheelDelta = 0; }
  }
  // Volume controls at the right.
  int level = config.volume;
  float vx = 1080 - 10 - 150;
  Rect mute{vx, 690, 30, 30};
  const char* vic = level == 0 ? icons::MUTED_ICON : level <= 50 ? icons::LOW_VOLUME_ICON : icons::HIGH_VOLUME_ICON;
  Texture vt = images.svg(vic, 96, 96);
  p.icon(vt, vx, 690, 30, 30, level == 0 ? theme::barInk.withAlpha(0.25f) : theme::barInk);
  if (clicked(mute)) {
    if (config.volume == 0) config.volume = lastVolume > 0 ? lastVolume : 50;
    else { lastVolume = config.volume; config.volume = 0; }
    audio.setVolume(config.volume, config.muted);
    saveConfig();
  }
  // Volume bars: click a bar, or press and drag across them for a
  // continuous level. The config is written once when the drag ends.
  Rect volTrack{vx + 30, 690, 120, 30};
  auto setVolumeFromX = [&](float x) {
    int v = (int)std::clamp(std::round((x - volTrack.x) / volTrack.w * 100.0), 0.0, 100.0);
    if (v == config.volume) return;
    config.volume = v;
    if (v > 0) lastVolume = v;
    audio.setVolume(config.volume, config.muted);
  };
  if (hover(volTrack)) hoverPointer = true;
  if (mouseDown && !prevMouseDown && hover(volTrack)) volumeDragging = true;
  if (volumeDragging) {
    if (!mouseDown) {
      volumeDragging = false;
      saveConfig();
    } else {
      setVolumeFromX(mx);
    }
  } else if (hover(volTrack) && clicked(volTrack)) {
    setVolumeFromX(mx);
    saveConfig();
  }
  for (int i = 0; i < 10; i++) {
    Rect br{vx + 30 + i * 12, 690, 12, 30};
    bool on = config.volume >= (i + 1) * 10;
    p.rect(br.x + 1, 695, 10, 20, theme::barInk.withAlpha(on ? 1.0f : 0.25f));
  }
}

// ---------------------------------------------------------------- frame

// The 1080x720 design frame centered in the window, in physical pixels.
// Shared by drawing and mouse mapping so they can never disagree. The CSS
// scale is clamped to a small positive range: minimized/zero-size windows
// must not produce a zero or negative transform.
static void computeFrameTransform(SDL_Window* window, int& pxW, int& pxH, float& scale, float& ox, float& oy, float* dprOut = nullptr, bool topAlign = false) {
  int wpt = 1, hpt = 1;
  SDL_GetWindowSize(window, &wpt, &hpt);
  SDL_GetWindowSizeInPixels(window, &pxW, &pxH);
  float dpr = pxW > 0 && wpt > 0 ? (float)pxW / (float)wpt : 1.0f;
  if (dprOut) *dprOut = dpr;
  float cssScale = std::min({1.0f, std::max(0.05f, (float)(wpt - 16) / 1080.0f), std::max(0.05f, (float)(hpt - 16) / 720.0f)});
  scale = cssScale * dpr;
  ox = (pxW - 1080.0f * scale) * 0.5f;
  // Centered by default; optionally anchored to the top like the web
  // client's stage (horizontally centered, with the same small padding
  // the web page leaves above the stage).
  oy = topAlign ? 12.0f * scale : (pxH - 720.0f * scale) * 0.5f;
}

void App::draw() {
  images.frameTick();
  if (modRuntime) {
    std::vector<int> due;
    for (size_t i = 0; i < modTimers.size();) {
      if (modTimers[i].first <= frameNow) {
        due.push_back(modTimers[i].second);
        modTimers.erase(modTimers.begin() + (long)i);
      } else {
        i++;
      }
    }
    for (int id : due) modRuntime->fireTimer(id);
  }
  if (!vk.beginFrame(theme::page)) {
    // A failed frame must still consume this frame's transient input, or a
    // held Backspace/Enter/click would replay against later frames.
    prevMouseDown = mouseDown;
    mouseClickCount = 0;
    mouseUpThisFrame = false;
    rightUpThisFrame = false;
    dialogJustOpened = false;
    keyBackspace = keyEnter = keyEscape = keyDelete = false;
    keyPaste = keyCopy = keyCut = keySelectAll = false;
    keyLeft = keyRight = keyHome = keyEnd = false;
  keyUp = keyDown = false;
    textInput.clear();
    sleepMs(16); // avoid a busy spin while the swapchain is unavailable
    return;
  }

  computeFrameTransform(window, winPxW, winPxH, frameScale, frameOriginX, frameOriginY, nullptr, config.windowAtTop);

  if (getenv("GODFIELD_DEBUG_TEXT")) {
    // Print whenever any of the sizing inputs changes: window size in points
    // vs pixels (the display scale), the swapchain extent the glyphs are
    // rasterized against, and the stage scale text is sized by.
    static int lastPtsW = -1, lastPtsH = -1, lastPxW = -1, lastPxH = -1;
    static float lastScale = -1.0f;
    int ptsW = 0, ptsH = 0;
    SDL_GetWindowSize(window, &ptsW, &ptsH);
    const VkExtent2D ext = vk.extent();
    if (ptsW != lastPtsW || ptsH != lastPtsH || winPxW != lastPxW || winPxH != lastPxH ||
        frameScale != lastScale) {
      float dpr = winPxW > 0 && ptsW > 0 ? (float)winPxW / (float)ptsW : 1.0f;
      fprintf(stderr,
              "text-debug: window %dx%d pts, %dx%d px (dpr %.3f), swapchain %ux%u, stage scale %.4f\n",
              ptsW, ptsH, winPxW, winPxH, dpr, ext.width, ext.height, frameScale);
      lastPtsW = ptsW; lastPtsH = ptsH; lastPxW = winPxW; lastPxH = winPxH; lastScale = frameScale;
    }
  }

  if (bibleOpen && dialog != Dialog::None) closeDialog();
  hoverPointer = false;
  hoverTextCursor = false;
  p.beginFrame();
  p.setTransform(frameScale, frameOriginX, frameOriginY);
  if (data.themeVersion() != appliedThemeVersion) {
    appliedThemeVersion = data.themeVersion();
    theme::applyModTheme(data);
  }
  auto drawShellNative = [&]() {
  // The shell.
  p.rect(0, 0, 1080, 720, theme::bar);

  // Body content clipped to the body region.
  p.pushClip(0, 30, 1080, 660);
  uiLayer = 0;
  if (replayOpen) {
    drawReplaysPage(*this);
  } else if (privacyOpen) {
    drawPrivacyPage(*this);
  } else if (creditsOpen) {
    drawCreditsPage(*this);
  } else if (bibleOpen) {
    drawBible(*this);
  } else {
    switch (screen) {
      case Screen::Home: drawHome(*this); break;
      case Screen::Menu: drawMenu(*this); break;
      case Screen::Training: drawTraining(*this); break;
      case Screen::Battle: drawBattleScreen(*this); break;
      case Screen::Settings: drawSettings(*this); break;
      case Screen::Lobby: drawLobby(*this); break;
      case Screen::Duel: drawDuel(*this); break;
      case Screen::Queue: drawQueue(*this); break;
      case Screen::OpenRooms: drawOpenRooms(*this); break;
      case Screen::ModScreen: drawModScreen(*this); break;
    }
  }
  p.popClip();

  if ((screen == Screen::Lobby || screen == Screen::Battle) && !roomId.empty()) drawChatOverlays();
  drawTopBar();
  drawBottomBar();

  if (dialog != Dialog::None && !bibleOpen && !privacyOpen && !creditsOpen && !replayOpen) {
    uiLayer = 1;
    drawDialogs();
    uiLayer = 0;
  }

  // Toast message.
  if (!toast.empty() && nowMs < toastUntil) {
    float tw = std::min(900.0f, p.measure(toast, 26, true) + 40);
    p.rect((1080 - tw) / 2, 690 - 70, tw, 48, Color(0.07f, 0.07f, 0.07f, 0.9f), 12);
    p.text(toast, (1080 - tw) / 2 + 20, 690 - 70, 26, true, theme::cream, 48, Align::Center, tw - 40, true);
  }

  prevMouseDown = mouseDown;
  mouseClickCount = 0;
  mouseUpThisFrame = false;
  rightUpThisFrame = false;
  dialogJustOpened = false;
  keyBackspace = keyEnter = keyEscape = keyDelete = false;
  keyPaste = keyCopy = keyCut = keySelectAll = false;
  keyLeft = keyRight = keyHome = keyEnd = false;
  keyUp = keyDown = false;
  textInput.clear();
  {
    int wantCursor = hoverTextCursor ? 2 : hoverPointer ? 1 : 0;
    if (wantCursor != cursorShown) {
      cursorShown = wantCursor;
      SDL_Cursor* c = wantCursor == 2 ? cursorText : wantCursor == 1 ? cursorPointer : cursorArrow;
      if (c) SDL_SetCursor(c);
    }
  }
  vk.endFrame();
  };
  if (modRuntime && modRuntime->hasWrap("Shell")) {
    // Streamed mods may wrap the whole shell (replays swaps in a
    // replay-battle view); the native shell draws as Original.
    ojson props = ojson::object();
    props["view"] = screen == Screen::Home     ? "home"
                    : screen == Screen::Menu   ? "menu"
                    : screen == Screen::Settings ? "settings"
                    : screen == Screen::Battle ? "battle"
                    : screen == Screen::Lobby || screen == Screen::Training || screen == Screen::Queue
                        ? "room"
                        : screen == Screen::Duel
                            ? "duel"
                            : "menu";
    ModVNode node = modRuntime->renderWrap("Shell", props.dump());
    if (!node.type.empty()) {
      auto prev = nativeViewDrawer;
      nativeViewDrawer = [&drawShellNative](float, float, float) {
        drawShellNative();
        return 720.0f;
      };
      drawModVNode(*this, node, 0, 0, 1080, 24);
      nativeViewDrawer = prev;
      return;
    }
  }
  drawShellNative();
}

int App::run() {
  if (!opts.replayPath.empty()) playReplayFile(opts.replayPath);
  bool shotRequested = false;
  int targetFrames = opts.frames > 0 ? opts.frames : (!opts.screenshot.empty() ? 3 : 0);
  while (running) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
      switch (ev.type) {
        case SDL_EVENT_QUIT:
          running = false;
          break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED:
          vk.notifyResize();
          break;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
          running = false;
          break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
          if (ev.button.button == SDL_BUTTON_LEFT) mouseClickCount = (int)ev.button.clicks;
          break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
          if (ev.button.button == SDL_BUTTON_LEFT) mouseUpThisFrame = true;
          if (ev.button.button == SDL_BUTTON_RIGHT) rightUpThisFrame = true;
          break;
        case SDL_EVENT_MOUSE_WHEEL:
          wheelDelta += ev.wheel.y;
          break;
        case SDL_EVENT_TEXT_INPUT:
          // Accumulate only; insertion at the caret happens in the editing
          // block below so typing, paste and selection share one path.
          if (activeBuffer) textInput += ev.text.text;
          break;
        case SDL_EVENT_KEY_DOWN: {
          // Holding a key down must not walk back several screens or resubmit:
          // ignore auto-repeat for everything except Backspace and caret keys.
          bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;
          if (ev.key.key == SDLK_BACKSPACE) keyBackspace = true;
          else if (ev.key.key == SDLK_LEFT) keyLeft = true;
          else if (ev.key.key == SDLK_RIGHT) keyRight = true;
          else if (ev.key.key == SDLK_UP) keyUp = true;
          else if (ev.key.key == SDLK_DOWN) keyDown = true;
          else if (ev.key.key == SDLK_HOME) keyHome = true;
          else if (ev.key.key == SDLK_END) keyEnd = true;
          else if (!ev.key.repeat && ctrl && ev.key.key == SDLK_V) keyPaste = true;
          else if (!ev.key.repeat && ctrl && ev.key.key == SDLK_C) keyCopy = true;
          else if (!ev.key.repeat && ctrl && ev.key.key == SDLK_X) keyCut = true;
          else if (!ev.key.repeat && ctrl && ev.key.key == SDLK_A) keySelectAll = true;
          else if (!ev.key.repeat && (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER)) keyEnter = true;
          else if (!ev.key.repeat && ev.key.key == SDLK_ESCAPE) keyEscape = true;
          else if (!ev.key.repeat && ev.key.key == SDLK_DELETE) keyDelete = true;
          break;
        }
        default:
          break;
      }
    }
    // File-dialog results (account export/import).
    if (!pendingExportPath.empty()) {
      std::string path = pendingExportPath;
      pendingExportPath.clear();
      if (writeFile(path, pendingExportJson))
        showToast(data.nativeText("settings.accountDownloaded"), 2.5);
      else
        showToast(data.nativeText("settings.accountImportFailed"), 3.0);
      pendingExportJson.clear();
    }
    if (!pendingReplayPath.empty()) {
      std::string path = pendingReplayPath;
      pendingReplayPath.clear();
      playReplayFile(path);
    }
    if (!pendingReplayExportPath.empty()) {
      std::string path = pendingReplayExportPath;
      pendingReplayExportPath.clear();
      if (writeFile(path, buildReplayDoc().dump(2))) {
        replaySaved = true;
        replaySavedPath = path;
        replaySavedToastPending = false;
        showToast(data.nativeText("replays.saved"), 2.5);
      } else {
        showToast(data.nativeText("replays.loadError"), 3.0);
      }
    }
    if (!pendingImportPath.empty()) {
      std::string path = pendingImportPath;
      pendingImportPath.clear();
      if (applyAccountJson(readFile(path)) && dialog == Dialog::ImportAccount) closeDialog();
    }

    // Keyboard editing for the active text field, with a caret and selection
    // measured in codepoints. Mouse placement happens in textField().
    if (activeBuffer) {
      std::string& buf = *activeBuffer;
      auto chars = splitUtf8(buf);
      int n = (int)chars.size();
      if (caretPos < 0) caretPos = n;
      caretPos = std::clamp(caretPos, 0, n);
      if (selAnchorPos > n) selAnchorPos = n;
      bool ctrlHeld = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
      bool shiftHeld = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
      auto rebuild = [&]() {
        buf.clear();
        for (auto& c : chars) buf += c;
      };
      auto selRange = [&]() -> std::pair<int, int> {
        if (selAnchorPos < 0 || selAnchorPos == caretPos) return {caretPos, caretPos};
        return {std::min(selAnchorPos, caretPos), std::max(selAnchorPos, caretPos)};
      };
      auto joined = [&](int lo, int hi) {
        std::string s;
        for (int i = lo; i < hi && i < (int)chars.size(); i++) s += chars[i];
        return s;
      };
      auto eraseSelection = [&]() -> bool {
        auto [lo, hi] = selRange();
        if (lo == hi) return false;
        chars.erase(chars.begin() + lo, chars.begin() + hi);
        caretPos = lo;
        selAnchorPos = -1;
        rebuild();
        return true;
      };
      auto insertText = [&](const std::string& text) {
        // Replace the selection, then insert sanitized codepoints at the caret.
        eraseSelection();
        int at = caretPos;
        int inserted = 0;
        for (auto& ch : splitUtf8(text)) {
          if (ch.size() == 1 && (unsigned char)ch[0] < 0x20) continue;
          if (!ch.empty() && (unsigned char)ch[0] == 0x7F) continue;
          if ((int)chars.size() >= (int)activeMaxLen) break;
          chars.insert(chars.begin() + at, ch);
          at++;
          inserted++;
        }
        (void)inserted;
        caretPos = at;
        selAnchorPos = -1;
        rebuild();
      };
      if (keySelectAll) {
        selAnchorPos = 0;
        caretPos = (int)chars.size();
      }
      if (keyCopy || keyCut) {
        auto [lo, hi] = selRange();
        std::string sel = (lo != hi) ? joined(lo, hi) : buf;
        if (!sel.empty()) SDL_SetClipboardText(sel.c_str());
        if (keyCut) eraseSelection();
      }
      if (keyPaste) {
        if (char* clip = SDL_GetClipboardText()) {
          std::string text = clip;
          SDL_free(clip);
          insertText(text);
        }
      }
      if (!textInput.empty()) {
        insertText(textInput);
        textInput.clear();
      }
      if (keyBackspace) {
        if (!eraseSelection() && caretPos > 0) {
          chars.erase(chars.begin() + caretPos - 1);
          caretPos--;
          rebuild();
        }
      }
      if (keyDelete) {
        if (!eraseSelection() && caretPos < (int)chars.size()) {
          chars.erase(chars.begin() + caretPos);
          rebuild();
        }
      }
      auto extendAnchor = [&]() {
        if (shiftHeld && selAnchorPos < 0) selAnchorPos = caretPos;
      };
      auto wordLeft = [&]() {
        int i = caretPos;
        while (i > 0 && chars[i - 1] == " ") i--;
        while (i > 0 && chars[i - 1] != " ") i--;
        return i;
      };
      auto wordRight = [&]() {
        int i = caretPos;
        int sz = (int)chars.size();
        while (i < sz && chars[i] != " ") i++;
        while (i < sz && chars[i] == " ") i++;
        return i;
      };
      if (keyLeft && !shiftHeld && selAnchorPos >= 0) {
        caretPos = selRange().first;
        selAnchorPos = -1;
      } else if (keyLeft) {
        extendAnchor();
        caretPos = ctrlHeld ? wordLeft() : std::max(0, caretPos - 1);
      }
      if (keyRight && !shiftHeld && selAnchorPos >= 0) {
        caretPos = selRange().second;
        selAnchorPos = -1;
      } else if (keyRight) {
        extendAnchor();
        caretPos = ctrlHeld ? wordRight() : std::min((int)chars.size(), caretPos + 1);
      }
      if (activeFieldId == "chat.draft") {
        if (keyUp && chatTeamKey > 0) {
          chatToTeam = !chatToTeam;
        }
        if (keyDown) {
          chatLogOpen = !chatLogOpen;
        }
      }
      if (keyHome || (keyUp && activeFieldId != "chat.draft")) {
        extendAnchor();
        caretPos = 0;
      }
      if (keyEnd || (keyDown && activeFieldId != "chat.draft")) {
        extendAnchor();
        caretPos = (int)chars.size();
      }
      if (selAnchorPos == caretPos) selAnchorPos = -1;
      caretPos = std::clamp(caretPos, 0, (int)chars.size());
      if (keyEnter && activeSubmit) {
        auto fn = activeSubmit;
        fn();
      }
      if (keyEscape) {
        activeFieldId.clear();
        activeBuffer = nullptr;
        activeSubmit = nullptr;
        caretPos = -1;
        selAnchorPos = -1;
        fieldDragging = false;
        SDL_StopTextInput(window);
        SDL_StartTextInput(window);
      }
    } else {
      caretPos = -1;
      selAnchorPos = -1;
      fieldDragging = false;
      if (keyEscape) {
        if (dialog != Dialog::None) goBack();
      }
    }

    // Mouse in design coordinates (shell space, matching this frame's transform).
    float mwx = 0, mwy = 0;
    SDL_MouseButtonFlags buttons = SDL_GetMouseState(&mwx, &mwy);
    mouseDown = (buttons & SDL_BUTTON_LMASK) != 0;
    {
      float dpr = 1.0f;
      computeFrameTransform(window, winPxW, winPxH, frameScale, frameOriginX, frameOriginY, &dpr, config.windowAtTop);
      float mpx = mwx * dpr, mpy = mwy * dpr;
      mx = (mpx - frameOriginX) / std::max(0.0001f, frameScale);
      my = (mpy - frameOriginY) / std::max(0.0001f, frameScale);
    }

    network.drain();
    frameNow = monotonicMs();
    api.poll(gf::nowMs());
    nowMs = (double)(frameNow - startMs);
    if (battle) battle->tick(frameNow);
    // The auto-saved replay toast waits until the ending animations have
    // played out: playback idle with the victory banner showing.
    if (replaySavedToastPending && !replayActive && battle && battle->isOver && battle->board.ending &&
        !battle->isPlaying()) {
      replaySavedToastPending = false;
      showToast(data.nativeText("replays.saved"), 2.5);
    }
    // Replay playback: hand the battle the next update only once the
    // current one finished animating, like the web player's run loop.
    if (replayActive && battle && replayPlaying && !battle->isPlaying() &&
        replayFeedPos + 1 < (int)replayFrames.size()) {
      replayFeedPos++;
      battle->receive(decodeGameState(replayFrames[(size_t)replayFeedPos]));
      if (replayFeedPos >= (int)replayFrames.size() - 1) replayPlaying = false;
    }
    if (!roomId.empty() && (screen == Screen::Lobby || screen == Screen::Battle)) {
      const ModeInfo* mi = data.mode(roomMode);
      if (mi && mi->index == 1 && nowMs - lastRoomActivityMs > 200000)
        sendRoomAction("keep-alive", ojson::object(), true);
    }
    if (screen == Screen::Queue && !roomId.empty()) {
      const ModeInfo* mi = data.mode(roomMode);
      double timeoutMs = (mi && mi->waitSeconds) ? (double)*mi->waitSeconds * 1000.0 : 10000.0;
      if (nowMs - queueStartMs > timeoutMs) {
        std::string mode = roomMode;
        leaveRoom();
        duelMode = mode;
        screen = Screen::Duel;
      }
    }
    if (opts.autoPlay && !replayActive && battle && !battle->isPlaying() && nowMs - lastAutoMs > 320.0) {
      auto& b = *battle;
      auto cardOf = [&](int key) -> const HandCardState* { return b.findCardByKey(key); };
      auto modelOf = [&](const HandCardState* c) -> const ItemDef* {
        if (!c || !c->modelId) return nullptr;
        return data.cardOrNull(c->fakeModelId ? c->fakeModelId : c->modelId);
      };
      auto deselectAll = [&]() {
        auto keys = b.chosenKeys;
        for (auto it = keys.rbegin(); it != keys.rend(); ++it) b.toggleCard(*it);
      };
      if (b.phase == BattlePhase::Attack) {
        if (b.chosenKeys.empty()) {
          bool picked = false;
          // Prefer a normal hand card. Skip costly miracles we cannot pay for.
          for (auto& c : b.hand) {
            if (!b.canChoose(c)) continue;
            const ItemDef* m = modelOf(&c);
            if (!m) continue;
            if (m->isMiracle() && m->cost > (b.self() ? b.self()->mp : 0)) continue;
            if (m->ability == "discard" || m->ability == "sacrifice" || m->ability == "sell") continue;
            b.toggleCard(c.key);
            picked = true;
            break;
          }
          if (!picked) {
            // Discard / sell / sacrifice: use the trade card first, then a second card.
            if (b.hasTrade && b.canChoose(b.tradeCard)) {
              const ItemDef* tm = modelOf(&b.tradeCard);
              bool isSell = tm && tm->ability == "sell";
              if (!isSell) { b.toggleCard(b.tradeCard.key); picked = true; }
              else {
                // sell: hand card first, then a customer
                for (auto& c : b.hand) if (b.canChoose(c)) { b.toggleCard(c.key); picked = true; break; }
              }
            }
          }
          if (picked) lastAutoMs = nowMs;
          else if (b.hasTrade) { b.toggleCard(b.tradeCard.key); lastAutoMs = nowMs; }
        } else {
          const HandCardState* first = cardOf(b.chosenKeys[0]);
          const ItemDef* m = modelOf(first);
          std::string ability = m ? m->ability : "";
          int need = (ability == "discard" || ability == "sacrifice" || ability == "sell") ? 2 : 1;
          if ((int)b.chosenKeys.size() < need) {
            bool picked = false;
            for (auto& c : b.hand) {
              if (std::find(b.chosenKeys.begin(), b.chosenKeys.end(), c.key) != b.chosenKeys.end()) continue;
              if (!b.canChoose(c)) continue;
              b.toggleCard(c.key);
              picked = true;
              break;
            }
            if (!picked) deselectAll();
          } else {
            auto selected = b.chosenModels();
            bool hasWeapon = false;
            for (auto& c : b.hand) { const ItemDef* cm = modelOf(&c); if (cm && !c.used && cm->isWeapon()) { hasWeapon = true; break; } }
            std::string alert = validateItemAction(selected, b.self() ? b.self()->mp : 0, false, selected.empty() && hasWeapon);
            if (!alert.empty()) deselectAll();
            else b.submit();
          }
          lastAutoMs = nowMs;
        }
      } else if (b.phase == BattlePhase::Defense) {
        if (b.chosenKeys.empty()) {
          bool picked = false;
          for (auto& c : b.hand) {
            if (c.used || !b.canChoose(c)) continue;
            const ItemDef* m = modelOf(&c);
            if (!m) continue;
            if (m->isMiracle() && m->cost > (b.self() ? b.self()->mp : 0)) continue;
            b.toggleCard(c.key);
            picked = true;
            break;
          }
          if (!picked) b.submit();
        } else {
          b.submit();
        }
        lastAutoMs = nowMs;
      } else if (b.phase == BattlePhase::Purchase) {
        b.answerOffer(false);
        lastAutoMs = nowMs;
      }
    }

    if (!opts.screenshot.empty() && !shotRequested && frameCount >= std::max(0, targetFrames - 1)) {
      vk.requestScreenshot(opts.screenshot);
      shotRequested = true;
    }
    draw();
    frameCount++;
    if (targetFrames > 0 && frameCount >= targetFrames) {
      running = false;
      if (!opts.screenshot.empty() && opts.exitAfterMs == 0) {
        // Test capture mode: skip driver teardown (a software Vulkan driver crashes while
        // destroying the readback buffer after a screenshot copy).
        std::fflush(nullptr);
        _exit(0);
      }
    }
    if (opts.exitAfterMs > 0 && nowMs >= opts.exitAfterMs) running = false;
  }
  close();
  return 0;
}

} // namespace gf

// ---------------------------------------------------------------- main

int main(int argc, char** argv) {
  gf::App app;
  if (!app.init(argc, argv)) return 1;
  return app.run();
}
