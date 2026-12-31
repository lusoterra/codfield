#pragma once
#include <SDL3/SDL.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/battle.h"
#include "audio/audio.h"
#include "game/catalog.h"
#include "game/modruntime.h"
#include "gfx/image.h"
#include "gfx/painter.h"
#include "gfx/text.h"
#include "gfx/vk.h"
#include "net/client.h"
#include "net/http.h"
#include "platform.h"

namespace gf {

enum class Screen { Home, Menu, Training, Battle, Settings, Lobby, Duel, Queue, OpenRooms, ModScreen };

enum class Dialog {
  None,
  Servers,
  TrainingCount,
  Tiebreak,
  Abandon,
  AddServer,
  Language,
  DeleteAccount,
  ImportAccount,
  CopyAccount,
  PrivateRoom,
  RoomMods,
  KickUser,
  OpenRoomName,
  ModContent,
  ReplayHand,
};

struct LaunchOptions {
  std::string screenshot;
  std::string replayPath;
  int frames = 0;
  std::string serverOverride;
  std::string nameOverride;
  bool startTraining = false;
  bool autoEnter = false;
  bool autoPlay = false;
  int trainingPlayers = 0;
  int exitAfterMs = 0;
  std::string languageOverride;
};

class App {
 public:
  bool init(int argc, char** argv);
  int run();
  void close();

  // Subsystems.
  SDL_Window* window = nullptr;
  VkRenderer vk;
  TextEngine text;
  Painter p;
  ImageCache images;
  Audio audio;
  Network network;
  ApiClient api;
  GameData data;
  Config config;
  ServerEntry server;
  LaunchOptions opts;
  std::string assetsDir;

  // Frame/timing.
  uint64_t frameNow = 0;
  double nowMs = 0;
  int frameCount = 0;
  uint64_t startMs = 0;
  bool running = true;
  int winPxW = 1280, winPxH = 800;
  float frameScale = 1, frameOriginX = 0, frameOriginY = 0;

  // Input (design coordinates).
  float mx = 0, my = 0;
  bool mouseDown = false;
  int mouseClickCount = 0; // SDL click count of this frame's press (2 = double-click)
  bool mouseUpThisFrame = false;
  bool mouseClicked = false; // mouseUp over the same widget? checked via widgets
  bool rightUpThisFrame = false;
  bool keyBackspace = false, keyEnter = false, keyEscape = false, keyDelete = false;
  bool keyPaste = false, keyCopy = false, keyCut = false, keySelectAll = false;
  bool keyLeft = false, keyRight = false, keyHome = false, keyEnd = false;
  bool keyUp = false, keyDown = false;
  // Pointer cursor state, rebuilt every frame during drawing.
  bool hoverPointer = false;
  bool hoverTextCursor = false;
  int cursorShown = -1; // 0 arrow, 1 pointer, 2 text caret
  SDL_Cursor* cursorArrow = nullptr;
  SDL_Cursor* cursorPointer = nullptr;
  SDL_Cursor* cursorText = nullptr;
  std::string textInput;
  int uiLayer = 0; // 0 = screen, 1 = dialog; clicks only apply to the topmost layer

  // Text editing.
  std::string activeFieldId;
  std::string* activeBuffer = nullptr;
  int caretPos = -1;     // caret as codepoint index into activeBuffer (-1 = end)
  int selAnchorPos = -1; // selection anchor codepoint index (-1 = no selection)
  bool fieldDragging = false; // mouse held down in the active field (dragging caret/selection)
  bool fieldSelLocked = false; // double-click selection held until mouse release
  size_t activeMaxLen = 64;
  std::function<void()> activeSubmit;

  // UI state.
  Screen screen = Screen::Home;
  bool bibleOpen = false;
  int biblePage = 0;
  float bibleScroll = 0;
  float bibleIndexScroll = 0;
  bool privacyOpen = false;
  bool creditsOpen = false;
  float pageScroll = 0;
  float pageScrollMax = 0;
  std::string bibleSearch;
  std::string bibleSearchLast;
  std::string modsSearch;
  float wheelDelta = 0;
  Dialog dialog = Dialog::None;
  bool dialogJustOpened = false;
  std::string toast;
  double toastUntil = 0;
  std::string lastModsJson; // raw mods content currently applied
  bool modsLoaded = false;
  std::string modsEtag; // ETag of the applied /mods.json (web reloads when it changes)
  bool modsRefreshInFlight = false;
  bool bundleFetchInFlight = false;
  uint64_t appliedThemeVersion = UINT64_MAX; // GameData theme version last applied

  // Network state.
  bool authReady = false;
  bool serverChosen = false; // a server connection was started (manual pick, saved choice, or CLI)
  bool authFailed = false;
  std::string authError;
  ojson userCount = ojson::object();
  int userCountWatch = 0;
  int roomWatch = 0;
  ojson roomModsDoc = ojson::object(); // last room doc's "mods" state (for client mods)
  std::unique_ptr<ModRuntime> modRuntime; // streamed client mods (custom servers)
  // Draws the native component for a view:<name> placeholder inside a
  // wrapped vnode tree; set by the hook site for the duration of the draw.
  std::function<float(float x, float y, float w)> nativeViewDrawer;
  ojson liteBattleJson();
  // Per-frame cache: battle hooks rebuild this JSON many times a frame.
  uint64_t liteBattleCacheFrame = ~0ull;
  void* liteBattleCacheBattle = nullptr;
  ojson liteBattleCacheValue;
  ojson liteRoomJson();
  ojson liteFighterJson(const FighterState& f);
  std::string pendingModScreenId, pendingModScreen, pendingModScreenProps;
  Screen modScreenReturn = Screen::Menu;
  int modDialogId = -1;
  std::string modDialogLabel;
  std::string modFormBuffer, modFormSent, modFormProp; // TextForm two-way binding state
  std::vector<std::pair<uint64_t, int>> modTimers; // (fireAtMs, timer id) from client mods
  std::map<int, int> modSubWatches;                // subscription id -> api watch id
  uint64_t modCatalogCachedVersion = UINT64_MAX;
  std::string modCatalogJson;
  std::string roomMode;
  std::string roomId;
  bool roomMember = false;
  bool joiningRoom = false;
  // Private-room chat (messages doc per audience: "all" and "team<N>").
  struct ChatEntry {
    std::string userId, sender, text;
    bool team = false;
  };
  std::vector<ChatEntry> chatLog;
  std::vector<ChatEntry> chatQueue;
  struct ChatCrossing { ChatEntry entry; double at = 0; };
  std::vector<ChatCrossing> chatCrossing;
  double chatNextSpawnAt = 0;
  std::string chatDraft;
  bool chatToTeam = false;
  bool chatHidden = false;
  bool chatLogOpen = false;
  int chatWatchAll = 0, chatWatchTeam = 0;
  double chatAllStartedAt = 0, chatTeamStartedAt = 0;
  int chatTeamKey = -1;
  std::string chatLastKey;
  double lastRoomActivityMs = 0;
  // Duel/queue state.
  std::string duelMode;
  int duelRating = -1, duelGames = -1;
  bool duelRecordLoaded = false;
  bool showRanking = false;
  std::vector<std::pair<std::string, std::pair<int, int>>> rankingRows; // name -> (rank, score)
  bool rankingLoaded = false;
  double queueStartMs = 0;
  // Lobby dialog state.
  std::string pendingPrivateMode;
  std::string privatePasswordInput;
  // Open Melee room-list state (the mod's screen in the web client).
  struct OpenRoomInfo {
    std::string id, name, state;
    int users = 0, gf = 0;
    bool hasLimit = false;
    int limit = 0;
    std::vector<std::pair<int, bool>> players; // (team, dead)
    int places = 0;
  };
  std::vector<OpenRoomInfo> openRooms;
  bool openRoomsLoaded = false;
  double lastOpenListMs = -1e18;
  float openRoomsScroll = 0;
  std::string openRoomNameInput;
  bool tiebreakForLobby = false;
  std::string kickUserId, kickUserName;
  std::vector<std::string> roomModsOn;
  ojson roomModsSettings = ojson::object();
  bool trainingModsApplied = false; // persisted training mods sent once per room
  // Replay recording (live snapshots) and playback state.
  bool replayActive = false;
  bool replayOpen = false;
  std::vector<ojson> replaySnaps;
  ojson replaySetup;
  std::string replaySelfUid;
  std::string replayPrevModsJson;
  uint64_t replayLastCount = 0;
  bool replaySaved = false;
  std::string replaySavedPath;
  // Auto-save writes the replay file as soon as the final snapshot arrives,
  // but the "Replay saved." toast is deferred until the death/ending
  // animations have played out and the victory screen is showing.
  bool replaySavedToastPending = false;
  std::string pendingReplayExportPath;
  // Replay player (web replays mod ReplayControls): frames are fed to
  // the battle one update at a time so the position can step, seek and
  // pause between updates; speed multiplies the server's
  // animationPercent in Battle::paced.
  std::vector<ojson> replayFrames;
  std::vector<std::pair<int, std::string>> replayPlayers; // (fighter id, name), everyone seen
  int replayFeedPos = -1;   // index of the last frame handed to the battle
  bool replayPlaying = true;
  int replaySpeedIdx = 0;   // 0: 1x, 1: 2x, 2: 4x
  int replayViewerId = 0;   // fighter id whose hand is shown; 0 = nobody's
  bool replaySeekDragging = false;
  double replaySpeedFactor() const {
    if (!replayActive) return 1.0;
    static const double speeds[3] = {1.0, 2.0, 4.0};
    int i = replaySpeedIdx < 0 ? 0 : (replaySpeedIdx > 2 ? 2 : replaySpeedIdx);
    return speeds[i];
  }
  std::string pendingReplayPath;
  struct ReplayEntry { std::string path, title, mode, savedAt; };
  std::vector<ReplayEntry> replayFiles;
  // Replays listed by the server (replays:list): only games this account
  // played carry a seat (and may be exported locally); the public list is all.
  struct ServerReplayEntry {
    std::string id, mode, endedAt, playersText;
    int gf = 0;
    int seat = 0; // 0 = not our game
  };
  std::vector<ServerReplayEntry> serverReplays;
  bool serverReplaysHasMore = false;
  bool serverReplaysMine = false;
  bool serverReplaysLoading = false;
  bool serverReplaysLoaded = false;
  bool serverReplaysFailed = false;
  bool recoveringRoom = false; // re-auth + watch recreation after a server restart
  int roomRecoverAttempts = 0;
  bool recoveringUserCount = false;
  RoomState roomState;
  bool roomHasGame = false;
  std::unique_ptr<Battle> battle;

  // Persisted-ish page state.
  std::string nameInput;
  std::string serverNameInput;
  std::string serverUrlInput;
  std::string accountImportInput;
  std::string accountCopyText; // shown (selectable) in the Copy account dialog
  std::string addServerError;
  bool hasPendingRestore = false;
  bool pendingEnter = false;
  bool autoStartPending = false;
  bool autoTrainingStarted = false;
  bool hasUpdatedAccount = false;
  std::string lastSetupDump;
  int lastVolume = 50;
  bool volumeDragging = false; // bottom-bar volume slider held down
  bool prevMouseDown = false;  // mouseDown on the previous frame (press edges)
  // Scrollbar dragging state (see drawScrollbar in ui/widgets.cpp).
  std::string scrollDragId;
  float scrollDragGrab = 0;         // mouse offset inside the thumb at grab time
  float scrollDragMax = 0;          // maxScroll snapshot while dragging
  float scrollDragTravel = 0;       // thumb travel (px) snapshot while dragging
  float bibleContentMax = 0;        // content maxScroll measured last frame (Bible)
  double lastAutoMs = -10000.0;
  int autoAlertCount = 0;

  // Helper/query methods.
  bool interactive() const { return dialog == Dialog::None || uiLayer == 1; }
  bool hover(const Rect& r) const;
  bool pressed(const Rect& r) const;
  bool clicked(const Rect& r) const;
  bool takeClick(const Rect& r); // click consumed for the current layer
  void play(const std::string& sound) { playModSound(sound); }
  // Plays a sound by web name, honoring streamed mods' sound overrides.
  void playModSound(const std::string& name);
  void saveConfig();
  void showToast(const std::string& msg, double seconds = 3.0);
  // Account export/import (settings): JSON of {server, uid, token, refresh, expiresAt}.
  std::string exportAccountJson();
  bool applyAccountJson(const std::string& text);
  void pickAccountFileForExport();
  void pickAccountFileForImport();
  // Replay files (saved locally under the data dir, shareable JSON).
  std::string replaysDir();
  void refreshReplayList();
  ojson buildReplayDoc();
  // Saves the recorded live battle into the replays dir. With announce=false
  // the saved toast is deferred until the ending screen is shown.
  bool saveReplayToFile(bool announce = true);
  // Exports the recorded live battle to a user-chosen file (save dialog).
  void exportReplayToFile();
  // Ensures the live battle is saved, then plays it back.
  bool playSavedReplay();
  bool playReplayFile(const std::string& path);
  bool playReplayJson(const std::string& jsonText, int seatId);
  void fetchServerReplays(bool loadMore);
  void playServerReplay(const ServerReplayEntry& entry);
  void exportServerReplay(const ServerReplayEntry& entry);
  void exitReplay();
  void pickReplayFile();
  std::string pendingExportJson;
  std::string pendingExportPath;
  std::string pendingImportPath;
  std::string tr(const std::string& group, const std::string& key) const { return data.text(group, key); }
  std::string fmt(const std::string& tmpl, const std::string& name, const std::string& value) const { return data.fmt(tmpl, name, value); }
  std::string currentUserName() const;
  bool canGoBack() const;
  void goBack();

  // Navigation and flows.
  void submitName(const std::string& name);
  void chooseModeCard(const std::string& modeKey);
  void enterRoom(const std::string& mode, const std::string& id);
  void leaveRoom();
  void sendRoomAction(const std::string& action, const ojson& payload = ojson::object(), bool activity = false,
                      JsonCallback cb = nullptr);
  void startTraining();
  void resetGame();
  void toggleSettings();
  void toggleBible();
  void openDialog(Dialog d);
  void closeDialog();
  // Shows a streamed client mod's screen (modTools.open / mode screens).
  void openModScreen(const std::string& modId, const std::string& screen, const std::string& propsJson);

  // Servers.
  void connectToServer(const ServerEntry& entry, bool persist);
  void switchServer(const ServerEntry& entry);
  void addServer(const std::string& name, const std::string& url);
  void removeServer(const std::string& id);
  void setLanguage(const std::string& lang);
  std::vector<ServerEntry> servers() const { return allServers(config); }

  // Network callbacks.
  void onAuth(bool ok, const std::string& error);
  void onUserCount(const ojson& doc);
  void onUserCountStatus(long status);
  void startUserCountWatch();
  void onRoomSnapshot(const ojson& doc);
  void onRoomWatchStatus(long status);
  void startChatWatches();
  void stopChatWatches();
  void refreshChatAudience();
  void onChatDoc(const ojson& doc, bool teamChannel);
  bool sendChat();
  void fetchDuelRecord();
  void loadRanking();
  void fetchOpenRooms();
  // Server-streamed mods: /mods.json ETag refresh, /main.js style bundle,
  // and server-hosted mod images.
  void onModsFetched(int status, const std::string& body, const std::string& etag);
  void fetchModBundle();
  void checkModsChanged();
  void prefetchModImages();

  // Drawing.
  void draw();
  void drawTopBar();
  void drawBottomBar();
  void drawDialogs();
  void drawDialogServers();
  void drawDialogTrainingCount();
  void drawDialogTiebreak();
  void drawDialogAbandon();
  void drawDialogDeleteAccount();
  void drawDialogImportAccount();
  void drawDialogCopyAccount();
  void drawDialogPrivateRoom();
  void drawDialogOpenRoom();
  void drawDialogRoomMods();
  void drawDialogModContent();
  void drawDialogKickUser();
  void drawDialogReplayHand();
  void seekReplay(int pos);
  void drawReplayControls();
  void drawChatOverlays();
  void drawDialogLanguage();
};

// Screens (implemented in ui/screens_*.cpp).
void drawHome(App& app);
void drawMenu(App& app);
void drawTraining(App& app);
void drawBattleScreen(App& app);
void drawSettings(App& app);
void drawBible(App& app);
void drawPrivacyPage(App& app);
void drawCreditsPage(App& app);
void drawReplaysPage(App& app);
void drawLobby(App& app);
void drawDuel(App& app);
void drawQueue(App& app);
void drawOpenRooms(App& app);
void drawModScreen(App& app);

// Shared widgets (ui/widgets.cpp).
void drawPressOverlay(App& app, const Rect& r, float radius);
bool textField(App& app, const std::string& id, const Rect& r, std::string& value, size_t maxLen = 64,
               float fontSize = 25, const Color& bg = Color::hex(0xeeffaa), const Color& edge = Color::hex(0x889955),
               bool centered = false, bool shadowed = false, const std::string& placeholder = "",
               bool selectAllOnDoubleClick = false);
void drawPanel(App& app, const Rect& r, const Color& bg, float radius, float border, const Color& borderColor);
// Clamps scroll to 0..maxScroll, draws a draggable scrollbar in track
// (whose height is the viewport height; nothing is drawn when maxScroll
// is 0), and returns the possibly updated scroll. Dragging the thumb -
// or clicking the track to page - moves scroll; wheel input is the
// caller's job.
float drawScrollbar(App& app, const std::string& id, const Rect& track, float scroll, float maxScroll);
void drawBackdropImage(App& app, const std::string& imagePath);

} // namespace gf
