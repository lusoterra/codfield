#include "app/app.h"
#include "ui/icons.h"
#include "ui/modview.h"
#include "ui/theme.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace gf {

static bool isOwnerOf(App& app) {
  return !app.roomState.users.empty() && app.roomState.users[0].id == app.api.identity().uid;
}

static std::string nameOfUser(App& app, const std::string& userId) {
  for (auto& u : app.roomState.users)
    if (u.id == userId) return u.name;
  return "";
}

static bool isAway(App& app, const std::string& userId) {
  for (auto& u : app.roomState.users)
    if (u.id == userId) return u.away;
  return false;
}

static void mainActionButton(App& app, const Rect& r, const std::string& label, bool enabled, float fontSize = 54) {
  auto& p = app.p;
  Color bg = enabled ? theme::creamYellow : theme::neutral;
  Color fg = enabled ? theme::text : theme::gray;
  p.rect(r.x, r.y, r.w, r.h, bg, 20, 4, theme::tan);
  p.rect(r.x + 4, r.y + 4, r.w - 8, r.h - 8, Color(0, 0, 0, 0), 16, 2, fg);
  p.text(label, r.x + 6, r.y, fontSize, true, fg, r.h, Align::Center, r.w - 12, true);
  if (enabled) drawPressOverlay(app, r, 20);
}

static void drawLobbyNative(App& app) {
  auto& p = app.p;
  drawBackdropImage(app, "/images/screens/room.webp");
  const float BY = 30;
  // Streamed mods' additions after the room page (flash-look's ground text).
  if (app.modRuntime) {
    ModVNode added = app.modRuntime->renderAdded("RoomPage", "{}", "after");
    if (!added.type.empty()) drawModVNode(app, added, 20, BY + 500, 500, 20);
  }
  const Rules& rules = app.data.rules();
  const RoomState& lobby = app.roomState;
  std::string selfUid = app.api.identity().uid;
  bool owner = isOwnerOf(app);

  // lobbyChoices (web lobby-rules.ts): what the server would accept.
  const RoomPlayer* myEntry = nullptr;
  for (auto& e : lobby.entries)
    if (e.userId == selfUid) myEntry = &e;
  bool solo = !lobby.entries.empty() && lobby.entries[0].team == 0;
  int present = 0;
  std::set<int> presentTeams;
  for (auto& e : lobby.entries) {
    if (!isAway(app, e.userId)) {
      present++;
      presentTeams.insert(e.team);
    }
  }
  int selectedTeam = myEntry ? myEntry->team : -1;
  auto canSelect = [&](int team) {
    if (lobby.entries.empty()) return true;
    return (team == 0) == solo && (selectedTeam >= 0 || (int)lobby.entries.size() < rules.maxPlayers);
  };
  bool canShuffle = lobby.entries.size() >= 3;
  bool canStart = present >= rules.minPlayers && (solo || ((int)presentTeams.size() >= 2 && (int)presentTeams.size() < present));

  // Room code header (click copies it).
  {
    Rect codeRect{20, BY + 2, 360, 30};
    p.text(app.data.nativeText("lobby.room") + ": " + app.roomId, codeRect.x + 4, codeRect.y, 20, true, theme::mint, 28,
           Align::Left, 340, true, false, theme::ink);
    drawPressOverlay(app, codeRect, 8);
    if (app.clicked(codeRect)) {
      SDL_SetClipboardText(app.roomId.c_str());
      app.showToast(app.data.nativeText("lobby.copied"), 2.0);
    }
  }

  // Teams grid: Solo | entries | Teams (web lobby.css desktop geometry).
  float gy = BY + 30;
  auto heading = [&](float x, const std::string& label) {
    p.rect(x, gy, 200, 60, theme::brand, 10);
    p.text(label, x + 10, gy, 40, true, theme::mint, 60, Align::Center, 180, true);
  };
  auto teamButton = [&](int team, float x, float y, float w, float h) {
    bool on = selectedTeam == team;
    bool enabled = canSelect(team);
    Rect r{x, y, w, h};
    Color bg = theme::teamGround(team);
    if (!enabled) bg = bg.withAlpha(0.45f);
    p.rect(r.x, r.y, r.w, r.h, bg, 20, on ? 5.0f : 1.0f, on ? theme::mint : theme::teamLine(team));
    float iconSize = std::min(120.0f, std::min(w, h) * 0.8f);
    theme::drawTeamIcon(p, app.images, team, r.x + (r.w - iconSize) * 0.5f, r.y + (r.h - iconSize) * 0.5f, iconSize);
    if (enabled) {
      drawPressOverlay(app, r, 20);
      if (app.clicked(r)) {
        app.play("click");
        if (on) app.sendRoomAction("cancel-entry", ojson::object(), true);
        else {
          ojson pl = ojson::object();
          pl["team"] = team;
          app.sendRoomAction("make-entry", pl, true);
        }
      }
    }
  };
  heading(120, app.data.text("private", "solo"));
  teamButton(0, 120, gy + 70, 200, 70);
  if (rules.maxTeams >= 1) {
    heading(760, app.data.text("private", "teams"));
    for (int t = 1; t <= rules.maxTeams; t++) teamButton(t, 760, gy + 70 + (t - 1) * 80, 200, 70);
  }

  // Entries in the middle: nine rows per column.
  auto drawNativeEntries = [&]() {
    int places = std::max(rules.maxPlayers, (int)lobby.entries.size());
    int cols = std::max(1, (places + 8) / 9);
    float colW = 280.0f / cols;
    float ex = 400, ey = gy + 70;
    for (int i = 0; i < places; i++) {
      int col = i / 9, row = i % 9;
      float x = ex + col * colW, y = ey + row * 35;
      if (i < (int)lobby.entries.size()) {
        const RoomPlayer& e = lobby.entries[i];
        bool away = isAway(app, e.userId);
        float alpha = away ? 0.4f : 1.0f;
        p.rect(x, y, colW - 5, 30, theme::teamGround(e.team).withAlpha(alpha), 15, 1, theme::teamLine(e.team).withAlpha(alpha));
        theme::drawTeamIcon(p, app.images, e.team, x + 6, y + 5, 20);
        std::string nm = nameOfUser(app, e.userId);
        p.text(nm, x + 29, y, 20, true, theme::brand.withAlpha(alpha), 30, Align::Center, colW - 34, true);
        bool canKick = owner && e.userId != lobby.users[0].id;
        if (canKick) {
          Rect er{x, y, colW - 5, 30};
          drawPressOverlay(app, er, 15);
          if (app.clicked(er)) {
            app.play("click");
            app.kickUserId = e.userId;
            app.kickUserName = nm;
            app.openDialog(Dialog::KickUser);
          }
        }
      } else {
        p.rect(x, y, colW - 5, 30, Color(0, 0, 0, 0.12f), 15, 1, theme::brand);
      }
    }
  };
  {
    bool entriesDrawn = false;
    if (app.modRuntime && app.modRuntime->hasWrap("Entries")) {
      ojson props = ojson::object();
      props["room"] = app.liteRoomJson();
      ojson lobbyObj = ojson::object();
      ojson entriesArr = ojson::array();
      for (auto& e : lobby.entries) {
        ojson eo = ojson::object();
        eo["userId"] = e.userId;
        eo["team"] = e.team;
        entriesArr.push_back(eo);
      }
      lobbyObj["entries"] = entriesArr;
      props["lobby"] = lobbyObj;
      ModVNode node = app.modRuntime->renderWrap("Entries", props.dump());
      if (!node.type.empty()) {
        auto prevDrawer = app.nativeViewDrawer;
        app.nativeViewDrawer = [&drawNativeEntries](float, float, float) {
          drawNativeEntries();
          return 350.0f;
        };
        drawModVNode(app, node, 400, gy + 70, 280, 24);
        app.nativeViewDrawer = prevDrawer;
        entriesDrawn = true;
      }
    }
    if (!entriesDrawn) drawNativeEntries();
  }

  // Room buttons column (Apocalypse / Mods / Lock), left under the Solo button.
  {
    float bx = 120, bw = 200, bh = 56;
    float by = BY + 340;
    // Tiebreak (Apocalypse).
    Rect tb{bx, by, bw, bh};
    p.rect(tb.x, tb.y, tb.w, tb.h, theme::brand, 10);
    p.rect(tb.x + 2, tb.y + 2, tb.w - 4, tb.h - 4, Color(0, 0, 0, 0), 8, 1, theme::mint);
    p.text(app.data.text("private", "tiebreak"), tb.x + 10, tb.y + 4, 22, true, theme::mint, 28, Align::Left, 110, true);
    {
      Rect gf{tb.x + 104, tb.y + 22, 88, 26};
      bool has = lobby.tiebreakGF.has_value();
      p.rect(gf.x, gf.y, gf.w, gf.h, theme::mint, 13, 1, theme::brand);
      std::string val = has ? ("G.F. " + std::to_string(*lobby.tiebreakGF)) : app.data.text("private", "tiebreakNone");
      p.text(val, gf.x, gf.y, 18, true, theme::brand, gf.h, Align::Center, gf.w, true);
    }
    if (owner) {
      drawPressOverlay(app, tb, 10);
      if (app.clicked(tb)) {
        app.play("click");
        app.tiebreakForLobby = true;
        app.openDialog(Dialog::Tiebreak);
      }
    }
    by += bh + 9;
    // Mods.
    Rect mb{bx, by, bw, bh};
    p.rect(mb.x, mb.y, mb.w, mb.h, theme::brand, 10);
    p.rect(mb.x + 2, mb.y + 2, mb.w - 4, mb.h - 4, Color(0, 0, 0, 0), 8, 1, theme::mint);
    std::string modsLabel = app.data.nativeText("lobby.mods") + " (" + std::to_string(app.data.setup().mods.size()) + ")";
    p.text(modsLabel, mb.x, mb.y, 24, true, theme::mint, mb.h, Align::Center, mb.w, true);
    if (owner) {
      drawPressOverlay(app, mb, 10);
      if (app.clicked(mb)) {
        app.play("click");
        app.roomModsOn = app.data.setup().mods;
        app.roomModsSettings = app.data.setup().settings.is_object() ? app.data.setup().settings : ojson::object();
        app.pageScroll = 0;
        app.openDialog(Dialog::RoomMods);
      }
    }
    by += bh + 9;
    // Room lock toggle (owner only).
    Rect lb{bx, by, bw, bh};
    Texture lt = app.images.svg(icons::LOCK_ICON, 96, 96);
    p.rect(lb.x, lb.y, lb.w, lb.h, theme::brand, 10);
    p.rect(lb.x + 2, lb.y + 2, lb.w - 4, lb.h - 4, Color(0, 0, 0, 0), 8, 1, theme::mint);
    p.icon(lt, lb.x + 10, lb.y + 16, 24, 24, theme::mint);
    p.text(app.data.text("private", "roomLocked"), lb.x + 40, lb.y + 4, 20, true, theme::mint, 28, Align::Left, 110, true);
    {
      Rect st{lb.x + 104, lb.y + 22, 88, 26};
      p.rect(st.x, st.y, st.w, st.h, theme::mint, 13, 1, theme::brand);
      p.text(lobby.isLocked ? app.data.nativeText("settings.on") : app.data.nativeText("settings.off"), st.x, st.y, 18, true,
             theme::brand, st.h, Align::Center, st.w, true);
    }
    if (owner) {
      drawPressOverlay(app, lb, 10);
      if (app.clicked(lb)) {
        app.play("click");
        ojson pl = ojson::object();
        pl["isLocked"] = !lobby.isLocked;
        app.sendRoomAction("set-room-locked", pl, true);
      }
    }
    by += bh + 9;
    // Streamed mods' room buttons.
    by += drawModRoomButtons(app, bx, by, bw);
  }

  // Shuffle + Start.
  if (owner && canShuffle) {
    Rect sh{350, BY + 440, 380, 64};
    mainActionButton(app, sh, app.data.text("private", "shuffleTeams"), true, 34);
    if (app.clicked(sh)) {
      app.play("click");
      app.sendRoomAction("shuffle-teams", ojson::object(), true);
    }
  }
  {
    Rect st{300, BY + 550, 480, 90};
    mainActionButton(app, st, app.data.text("private", "startGame"), owner && canStart, 54);
    if (owner && canStart && app.clicked(st)) {
      app.play("click");
      ojson pl = ojson::object();
      pl["lang"] = app.data.language();
      app.sendRoomAction("start-game", pl, true);
    }
  }

  // People in the room, bottom-right (click a name to kick them, owner only).
  auto drawNativeUsers = [&]() {
    int perColumn = 6;
    int n = (int)lobby.users.size();
    for (int i = 0; i < n; i++) {
      int col = i / perColumn, row = i % perColumn;
      float x = 1070 - 120 - col * 125;
      float y = 690 - 22 - row * 22;
      const RoomUser& u = lobby.users[i];
      float alpha = u.away ? 0.4f : 1.0f;
      p.rect(x, y, 120, 20, theme::brand.withAlpha(alpha), 8);
      p.text(u.name, x + 4, y, 16, false, theme::mint.withAlpha(alpha), 20, Align::Center, 112, true);
      bool canKick = owner && u.id != lobby.users[0].id;
      if (canKick) {
        Rect ur{x, y, 120, 20};
        drawPressOverlay(app, ur, 8);
        if (app.clicked(ur)) {
          app.play("click");
          app.kickUserId = u.id;
          app.kickUserName = u.name;
          app.openDialog(Dialog::KickUser);
        }
      }
    }
  };
  {
    bool usersDrawn = false;
    if (app.modRuntime && app.modRuntime->hasWrap("UserList")) {
      ojson props = ojson::object();
      props["room"] = app.liteRoomJson();
      ModVNode node = app.modRuntime->renderWrap("UserList", props.dump());
      if (!node.type.empty()) {
        auto prevDrawer = app.nativeViewDrawer;
        app.nativeViewDrawer = [&drawNativeUsers](float, float, float) {
          drawNativeUsers();
          return 140.0f;
        };
        drawModVNode(app, node, 700, BY + 430, 360, 20);
        app.nativeViewDrawer = prevDrawer;
        usersDrawn = true;
      }
    }
    if (!usersDrawn) drawNativeUsers();
  }
}

void drawLobby(App& app) {
  // Streamed mods may wrap the lobby (e.g. tournament shows the cup
  // bracket instead when a cup exists); the native lobby draws as
  // Original inside the placeholder.
  if (app.modRuntime && app.modRuntime->hasWrap("Lobby")) {
    ojson props = ojson::object();
    props["room"] = app.liteRoomJson();
    ModVNode node = app.modRuntime->renderWrap("Lobby", props.dump());
    if (!node.type.empty()) {
      auto prev = app.nativeViewDrawer;
      app.nativeViewDrawer = [&app](float, float, float) {
        drawLobbyNative(app);
        return 660.0f;
      };
      drawModVNode(app, node, 0, 30, 1080, 24);
      app.nativeViewDrawer = prev;
      return;
    }
  }
  drawLobbyNative(app);
}

void drawDuel(App& app) {
  auto& p = app.p;
  drawBackdropImage(app, "/images/screens/menu.webp");
  const float BY = 30;
  const ModeInfo* mode = app.data.mode(app.duelMode);
  if (mode && mode->rated) {
    Rect box{340, BY + 70, 400, 150};
    p.rect(box.x, box.y, box.w, box.h, theme::neutral, 15, 2, theme::brand);
    p.text(app.data.text("duel", "rating"), box.x, box.y + 10, 28, true, theme::brandBlue, 40, Align::Center, box.w);
    if (app.duelRecordLoaded && app.duelRating >= 0) {
      p.text(std::to_string(app.duelRating), box.x, box.y + 50, 54, true, theme::brand, 60, Align::Center, box.w);
      p.text(app.data.fmt(app.data.text("duel", "gameCount"), "count", std::to_string(app.duelGames)), box.x, box.y + 112, 24, false,
             theme::text, 32, Align::Center, box.w, true);
    }
  }
  Rect start{300, BY + 260, 480, 90};
  mainActionButton(app, start, app.data.text("duel", "start"), true, 54);
  if (app.clicked(start)) {
    app.play("click");
    ojson payload = ojson::object();
    payload["mode"] = app.duelMode;
    payload["userName"] = app.config.userName;
    payload["lang"] = app.data.language();
    std::string modeKey = app.duelMode;
    app.api.callFunction("create-room", payload, [&app, modeKey](bool ok, const ojson& res, const std::string& err) {
      if (!ok) { app.showToast(app.data.nativeText("app.createRoomFailed") + err, 4.0); return; }
      std::string rid = res.is_object() && res.contains("roomId") && res["roomId"].is_string() ? res["roomId"].get<std::string>() : "";
      if (rid.empty()) { app.showToast(app.data.nativeText("app.noRoomId"), 3.0); return; }
      app.enterRoom(modeKey, rid);
    });
  }
  if (mode && mode->rated) {
    Rect rank{340, BY + 380, 400, 56};
    p.rect(rank.x, rank.y, rank.w, rank.h, theme::brandBlue, 12);
    p.text(app.data.text("duel", "ranking"), rank.x, rank.y, 28, true, theme::mint, rank.h, Align::Center, rank.w);
    drawPressOverlay(app, rank, 12);
    if (app.clicked(rank)) {
      app.play("click");
      app.showRanking = !app.showRanking;
      if (app.showRanking) {
        app.pageScroll = 0;
        app.loadRanking();
      }
    }
  }
  if (app.showRanking) {
    Rect panel{190, BY + 60, 700, 540};
    p.rect(panel.x, panel.y, panel.w, panel.h, theme::cream, 15, 2, theme::brand);
    p.text(app.data.text("duel", "ranking"), panel.x, panel.y + 8, 32, true, theme::brand, 44, Align::Center, panel.w);
    float rowH = 36;
    float totalH = 70 + (float)app.rankingRows.size() * rowH + 20;
    float wheel = app.wheelDelta;
    app.wheelDelta = 0;
    app.pageScroll = std::clamp(app.pageScroll - wheel * 60.0f, 0.0f, std::max(0.0f, totalH - panel.h));
    app.pageScrollMax = totalH;
    p.pushClip(panel.x + 6, panel.y + 60, panel.w - 12, panel.h - 70);
    float ry = panel.y + 70 - app.pageScroll;
    for (auto& [name, rankScore] : app.rankingRows) {
      p.text(std::to_string(rankScore.first), panel.x + 30, ry, 24, true, theme::brandBlue, rowH, Align::Left, 80);
      p.text(name, panel.x + 110, ry, 24, false, theme::text, rowH, Align::Left, 420, true);
      p.text(std::to_string(rankScore.second), panel.x + panel.w - 140, ry, 24, true, theme::brand, rowH, Align::Right, 110);
      ry += rowH;
    }
    p.popClip();
  }
}

static void drawQueueNative(App& app) {
  auto& p = app.p;
  drawBackdropImage(app, "/images/screens/menu.webp");
  const float BY = 30;
  std::string dots(1 + (int)(app.nowMs / 600) % 3, '.');
  p.text(app.data.nativeText("lobby.waiting"), 0, BY + 170, 32, false, theme::cream, 44, Align::Center, 1080, false, false, theme::ink);
  p.text(dots, 0, BY + 230, 80, true, theme::cream, 90, Align::Center, 1080, false, false, theme::ink);
  double elapsed = std::max(0.0, app.nowMs - app.queueStartMs) / 1000.0;
  p.text(std::to_string((long long)elapsed) + "s", 0, BY + 330, 28, false, theme::cream, 40, Align::Center, 1080, false, false, theme::ink);
  Rect cancel{390, BY + 450, 300, 64};
  p.rect(cancel.x, cancel.y, cancel.w, cancel.h, theme::brandBlue, 12);
  p.text(app.data.nativeText("lobby.cancel"), cancel.x, cancel.y, 30, true, theme::mint, cancel.h, Align::Center, cancel.w, true);
  drawPressOverlay(app, cancel, 12);
  if (app.clicked(cancel)) {
    app.play("click");
    std::string mode = app.roomMode;
    app.leaveRoom();
    app.duelMode = mode;
    app.screen = Screen::Duel;
  }
}

void drawQueue(App& app) {
  // Streamed mods may wrap the matching screen (e.g. storm's waiting
  // page for storm-royale); the native queue draws as Original inside.
  if (app.modRuntime && app.modRuntime->hasWrap("Matching")) {
    ojson props = ojson::object();
    ojson mode = ojson::object();
    mode["key"] = app.duelMode;
    const ModeInfo* mi = app.data.mode(app.duelMode);
    mode["index"] = mi ? mi->index : 0;
    props["mode"] = mode;
    ModVNode node = app.modRuntime->renderWrap("Matching", props.dump());
    if (!node.type.empty()) {
      auto prev = app.nativeViewDrawer;
      app.nativeViewDrawer = [&app](float, float, float) {
        drawQueueNative(app);
        return 660.0f;
      };
      drawModVNode(app, node, 0, 30, 1080, 24);
      app.nativeViewDrawer = prev;
      return;
    }
  }
  drawQueueNative(app);
}

void App::drawChatOverlays() {
  if (chatHidden || bibleOpen || replayOpen || creditsOpen || privacyOpen) return;
  const ModeInfo* mi = data.mode(roomMode);
  if (!mi || mi->index != 1 || roomId.empty()) return;
  auto& p = this->p;

  // Floating messages: one spawns every two seconds, crosses for twelve.
  if (!chatQueue.empty() && nowMs >= chatNextSpawnAt) {
    chatCrossing.push_back(ChatCrossing{chatQueue.front(), nowMs});
    chatQueue.erase(chatQueue.begin());
    chatNextSpawnAt = nowMs + 2000;
  }
  for (auto it = chatCrossing.begin(); it != chatCrossing.end();) {
    if (nowMs - it->at > 12000) it = chatCrossing.erase(it);
    else ++it;
  }
  for (auto& c : chatCrossing) {
    double age = nowMs - c.at;
    float y = 690.0f - (float)(age * (760.0 / 12000.0)) - 40.0f;
    if (y < 10) y = 10;
    std::string sender = c.entry.sender + ": ";
    float sw = p.measure(sender, 30, true);
    p.text(sender, 10, y, 30, true, theme::brand, 50, Align::Left, 0, false, false, theme::mint);
    p.text(c.entry.text, 10 + sw, y, 30, true, c.entry.team ? theme::periwinkle : theme::mint, 50, Align::Left, 1040 - sw, true, false,
           theme::text);
  }

  // Chat log panel on the right.
  if (chatLogOpen) {
    Rect panel{490, 30, 580, 660};
    p.rect(panel.x, panel.y, panel.w, panel.h, theme::chatGreen);
    p.rect(panel.x, panel.y, 10, panel.h, theme::brand);
    p.rect(panel.x + panel.w - 10, panel.y, 10, panel.h, theme::brand);
    float y = panel.y + panel.h - 12;
    for (int i = (int)chatLog.size() - 1; i >= 0; i--) {
      const ChatEntry& e = chatLog[i];
      float lineH = 26;
      y -= lineH;
      if (y < panel.y + 6) break;
      std::string sender = e.sender + ": ";
      float sw = p.measure(sender, 20, true);
      p.text(sender, panel.x + 16, y, 20, true, e.team ? theme::periwinkle : theme::brand, lineH, Align::Left, 0);
      p.text(e.text, panel.x + 16 + sw, y, 20, false, theme::text, lineH, Align::Left, panel.w - 32 - sw, true);
    }
  }
}

void App::drawDialogRoomMods() {
  const ModeInfo* roomModeInfo = data.mode(roomMode);
  std::string modeModId = roomModeInfo ? roomModeInfo->modId : "";
  std::set<std::string> required;
  if (!modeModId.empty()) {
    std::vector<std::string> stack{modeModId};
    while (!stack.empty()) {
      std::string id = stack.back();
      stack.pop_back();
      if (!required.insert(id).second) continue;
      if (const ModInfo* req = data.mod(id))
        for (auto& r : req->requiresMods) stack.push_back(r);
    }
  }
  auto listed = [&]() {
    std::vector<const ModInfo*> out;
    for (auto& m : data.mods()) {
      if (!m.isListed) continue;
      if (m.chosenBy == "room") out.push_back(&m);
      else if (m.chosenBy == "mode" && m.id == modeModId && !m.settings.empty()) out.push_back(&m);
    }
    return out;
  };

  float w = 760, h = 560;
  float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
  p.rect(x, y, w, h, theme::mint, 20, 2, theme::brand);
  p.text(data.nativeText("lobby.mods"), x, y + 12, 36, true, theme::brand, 48, Align::Center, w);

  float wheel = wheelDelta;
  wheelDelta = 0;
  auto mods = listed();
  auto isOn = [&](const std::string& id) { return std::find(roomModsOn.begin(), roomModsOn.end(), id) != roomModsOn.end(); };
  auto settingValue = [&](const std::string& modId, const std::string& key, const ModSettingDef& def) -> ojson {
    if (roomModsSettings.is_object() && roomModsSettings.contains(modId) && roomModsSettings[modId].is_object() &&
        roomModsSettings[modId].contains(key))
      return roomModsSettings[modId][key];
    if (def.type == ModSettingDef::Type::Bool) return def.boolean;
    if (def.type == ModSettingDef::Type::String) return def.str;
    return def.number;
  };
  auto setSetting = [&](const std::string& modId, const std::string& key, const ojson& v) {
    if (!roomModsSettings.is_object()) roomModsSettings = ojson::object();
    if (!roomModsSettings.contains(modId) || !roomModsSettings[modId].is_object()) roomModsSettings[modId] = ojson::object();
    roomModsSettings[modId][key] = v;
  };

  // Lay out rows once to learn the total height for scrolling.
  float totalH = 90;
  struct RowInfo { const ModInfo* mod; float y; float h; bool on; };
  std::vector<RowInfo> rows;
  for (auto* m : mods) {
    bool on = isOn(m->id);
    float rh = 46;
    if (on) rh += 40 * (float)m->settings.size();
    rows.push_back({m, totalH, rh, on});
    totalH += rh + 8;
  }
  totalH += 70;
  pageScroll = std::clamp(pageScroll - wheel * 60.0f, 0.0f, std::max(0.0f, totalH - (h - 160)));
  pageScrollMax = totalH;

  p.pushClip(x + 6, y + 70, w - 12, h - 150);
  for (auto& row : rows) {
    const ModInfo& m = *row.mod;
    float ry = y + row.y - pageScroll;
    std::string modName = data.modText(m.id, "name");
    if (modName.empty()) modName = m.name;
    p.text(modName, x + 24, ry, 24, true, theme::brand, 44, Align::Left, w - 220, true);
    bool req = required.count(m.id) > 0;
    Rect pill{x + w - 180, ry + 3, 140, 38};
    p.rect(pill.x, pill.y, pill.w, pill.h, theme::brandBlue, 19);
    p.text(row.on ? data.nativeText("settings.on") : data.nativeText("settings.off"), pill.x, pill.y, 22, true, theme::mint, pill.h,
           Align::Center, pill.w);
    if (!req) {
      drawPressOverlay(*this, pill, 19);
      if (clicked(pill)) {
        play("click");
        if (row.on) roomModsOn.erase(std::remove(roomModsOn.begin(), roomModsOn.end(), m.id), roomModsOn.end());
        else roomModsOn.push_back(m.id);
        return;
      }
    }
    if (row.on) {
      float sy = ry + 46;
      for (auto& [key, def] : m.settings) {
        std::string label = data.modText(m.id, "settings." + key);
        if (label.empty()) label = key;
        p.text(label, x + 44, sy, 22, false, theme::text, 40, Align::Left, 300, true);
        ojson val = settingValue(m.id, key, def);
        float cx = x + w - 340;
        if (def.type == ModSettingDef::Type::Bool) {
          bool cur = val.is_boolean() && val.get<bool>();
          Rect b{cx + 170, sy + 2, 110, 36};
          p.rect(b.x, b.y, b.w, b.h, theme::brandBlue, 18);
          p.text(cur ? data.nativeText("settings.on") : data.nativeText("settings.off"), b.x, b.y, 20, true, theme::mint, b.h,
                 Align::Center, b.w);
          drawPressOverlay(*this, b, 18);
          if (clicked(b)) { play("click"); setSetting(m.id, key, !cur); return; }
        } else if (def.type == ModSettingDef::Type::Number) {
          Rect minus{cx + 90, sy + 2, 40, 36}, plus{cx + 240, sy + 2, 40, 36};
          p.rect(minus.x, minus.y, minus.w, minus.h, theme::brandBlue, 8);
          p.text("-", minus.x, minus.y, 26, true, theme::mint, minus.h, Align::Center, minus.w);
          p.rect(plus.x, plus.y, plus.w, plus.h, theme::brandBlue, 8);
          p.text("+", plus.x, plus.y, 26, true, theme::mint, plus.h, Align::Center, plus.w);
          double cur = val.is_number() ? val.get<double>() : def.number;
          p.text(std::to_string((long long)cur), cx + 130, sy, 24, true, theme::brand, 40, Align::Center, 110);
          drawPressOverlay(*this, minus, 8);
          drawPressOverlay(*this, plus, 8);
          if (clicked(minus)) { play("click"); setSetting(m.id, key, std::max(def.min, cur - 1)); return; }
          if (clicked(plus)) { play("click"); setSetting(m.id, key, std::min(def.max, cur + 1)); return; }
        } else {
          std::string cur = val.is_string() ? val.get<std::string>() : def.str;
          std::string shown = data.modText(m.id, "settings." + key + "." + cur);
          if (shown.empty()) shown = cur;
          Rect b{cx + 90, sy + 2, 190, 36};
          p.rect(b.x, b.y, b.w, b.h, theme::brandBlue, 8);
          p.text(shown, b.x, b.y, 20, true, theme::mint, b.h, Align::Center, b.w, true);
          drawPressOverlay(*this, b, 8);
          if (clicked(b)) {
            play("click");
            int idx = 0;
            for (int i = 0; i < (int)def.options.size(); i++) if (def.options[i] == cur) idx = i;
            std::string next = def.options.empty() ? cur : def.options[(idx + 1) % (int)def.options.size()];
            setSetting(m.id, key, next);
            return;
          }
        }
        sy += 40;
      }
    }
  }
  p.popClip();

  Rect save{x + w / 2 - 110, y + h - 64, 220, 48};
  p.rect(save.x, save.y, save.w, save.h, theme::brandBlue, 12);
  p.text(data.text("home", "update"), save.x, save.y, 26, true, theme::mint, save.h, Align::Center, save.w, true);
  drawPressOverlay(*this, save, 12);
  if (clicked(save)) {
    play("click");
    ojson payload = ojson::object();
    payload["mods"] = roomModsOn;
    payload["settings"] = roomModsSettings;
    sendRoomAction("set-mods", payload, true);
    if (const ModeInfo* mi = data.mode(roomMode); mi && mi->base == "training") {
        // Training remembers the owner's mods choice for the next room,
        // like the web client's rememberMods.
        config.trainingMods = ojson::object();
        config.trainingMods["mods"] = roomModsOn;
        config.trainingMods["settings"] = roomModsSettings;
        config.hasTrainingMods = true;
        saveConfig();
    }
    closeDialog();
    return;
  }
  Rect panel{x, y, w, h};
  if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}


void drawOpenRooms(App& app) {
  // The open-melee mod's screen: a "New Room" button over the list of
  // open rooms, refreshed from the server every two seconds. Clicking a
  // room joins it directly - open rooms have no password to ask for.
  auto& p = app.p;
  drawBackdropImage(app, "/images/screens/menu.webp");
  const float BY = 30;
  if (app.nowMs - app.lastOpenListMs > 2000) app.fetchOpenRooms();
  auto modText = [&app](const char* key, const char* fallback) {
    std::string t = app.data.text("mod:open-melee", key);
    return t.empty() ? std::string(fallback) : t;
  };
  Rect newRoom{(1080 - 460) / 2.0f, BY + 10, 460, 70};
  p.rect(newRoom.x, newRoom.y, newRoom.w, newRoom.h, theme::mint, 20, 4, theme::brand);
  p.text(modText("newRoom", "New Room"), newRoom.x + 8, newRoom.y, 44, true, theme::brand, newRoom.h, Align::Center, newRoom.w - 16, true);
  drawPressOverlay(app, newRoom, 20);
  if (app.clicked(newRoom)) {
    app.play("click");
    std::string def = app.data.fmt(modText("room", "{{name}}'s room"), "name", app.config.userName);
    // The web form caps the name at 20 characters.
    auto chars = splitUtf8(def);
    if ((int)chars.size() > 20) chars.resize(20);
    def.clear();
    for (auto& c : chars) def += c;
    app.openRoomNameInput = def;
    app.openDialog(Dialog::OpenRoomName);
    return;
  }
  float listY = BY + 100, listH = 660 - 100;
  float wheel = app.wheelDelta;
  app.wheelDelta = 0;
  float contentH = (float)app.openRooms.size() * 80.0f + 16.0f; // + bottom padding
  app.openRoomsScroll = std::clamp(app.openRoomsScroll - wheel * 60.0f, 0.0f, std::max(0.0f, contentH - listH));
  p.pushClip(0, listY, 1080, listH);
  float rowX = (1080 - 560) / 2.0f;
  float y = listY + 10 - app.openRoomsScroll;
  for (auto& room : app.openRooms) {
    Rect row{rowX, y, 560, 70};
    bool closed = room.state == "closed";
    p.rect(row.x, row.y, row.w, row.h, theme::brand, 10);
    // Status badge (top-left), name plate spanning the rest of the top row.
    Color badgeBg = room.state == "waiting" ? theme::yellowWhisper : closed ? theme::neutral : theme::roseWhisper;
    Color badgeFg = room.state == "waiting" ? Color::hex(0xcc9944) : closed ? theme::gray : theme::pink;
    Rect badge{row.x + 5, row.y + 5, 156, 28};
    p.rect(badge.x, badge.y, badge.w, badge.h, badgeBg, 6, 1, badgeFg);
    p.text(modText(room.state.c_str(), room.state.c_str()), badge.x + 6, badge.y, 19, true, badgeFg, badge.h, Align::Center, badge.w - 12, true);
    Rect namePlate{row.x + 167, row.y + 4, row.w - 167 - 4, 30};
    p.rect(namePlate.x, namePlate.y, namePlate.w, namePlate.h, theme::mint, 6);
    p.text(room.name, namePlate.x + 8, namePlate.y, 23, true, theme::brand, namePlate.h, Align::Left, namePlate.w - 16, true);
    // Bottom row: player team squares on the left, G.F. pill in the middle,
    // prophet count on the right.
    float px2 = row.x + 8;
    for (auto& pl : room.players) {
      float alpha = pl.second ? 0.45f : 1.0f;
      p.rect(px2, row.y + 40, 28, 28, theme::teamGround(pl.first).withAlpha(alpha), 6, 1, theme::teamLine(pl.first).withAlpha(alpha));
      px2 += 32;
    }
    int empties = std::max(0, std::min(8, room.places - (int)room.players.size()));
    for (int i = 0; i < empties; i++) {
      p.rect(px2 + 11, row.y + 51, 6, 6, theme::mint.withAlpha(0.7f), 3);
      px2 += 14;
    }
    std::string gf = "G.F. " + std::to_string(room.gf) + (room.hasLimit ? "/" + std::to_string(room.limit) : "");
    float gfW = room.hasLimit ? 140.0f : 104.0f;
    Rect pill{row.x + 167 + (270 - gfW) / 2, row.y + 42, gfW, 24};
    p.rect(pill.x, pill.y, pill.w, pill.h, theme::mint, 12);
    p.text(gf, pill.x + 4, pill.y, 19, true, theme::orangeDark, pill.h, Align::Center, pill.w - 8, true);
    std::string users = app.fmt(app.data.text("menu", "userCount"), "count", std::to_string(room.users));
    p.text(users, row.x + row.w - 180, row.y + 40, 20, false, theme::mint, 28, Align::Right, 172, true);
    if (!closed) drawPressOverlay(app, row, 10);
    if (!closed && app.clicked(row)) {
      app.play("click");
      app.enterRoom("open-melee", room.id);
      return;
    }
    y += 80;
  }
  if (app.openRoomsLoaded && app.openRooms.empty()) {
    p.text(modText("none", "No rooms yet"), (1080 - 560) / 2.0f, listY + 120, 30, true, theme::brand, 40, Align::Center, 560, true);
  }
  p.popClip();
  app.openRoomsScroll = drawScrollbar(app, "open-rooms", Rect{1054, listY, 12, listH}, app.openRoomsScroll,
                                      std::max(0.0f, contentH - listH));
}

} // namespace gf

