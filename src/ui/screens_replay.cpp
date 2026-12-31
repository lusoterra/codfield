#include "app/app.h"
#include "ui/theme.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace gf {

void drawReplaysPage(App& app) {
  auto& p = app.p;
  p.rect(0, 30, 1080, 660, theme::cream);

  float wheel = app.wheelDelta;
  app.wheelDelta = 0;
  app.pageScroll = std::clamp(app.pageScroll - wheel * 60.0f, 0.0f, std::max(0.0f, app.pageScrollMax - 660.0f));
  float scroll = app.pageScroll;

  float y = 30 + 16 - scroll;
  p.text(app.data.nativeText("replays.title"), 60, y, 36, true, theme::leaf, 48);
  Rect openBtn{820, y, 200, 44};
  p.rect(openBtn.x, openBtn.y, openBtn.w, openBtn.h, theme::brandBlue, 10);
  p.text(app.data.nativeText("replays.openFile"), openBtn.x, openBtn.y, 22, true, theme::mint, openBtn.h, Align::Center, openBtn.w, true);
  drawPressOverlay(app, openBtn, 10);
  if (app.clicked(openBtn)) app.pickReplayFile();
  y += 64;

  // Locally saved replay files first.
  p.text(app.data.nativeText("replays.localSection"), 60, y, 24, true, theme::olive, 32);
  y += 40;
  if (app.replayFiles.empty()) {
    p.text(app.data.nativeText("replays.empty"), 60, y, 24, false, theme::text, 36);
    y += 48;
  }
  for (auto& entry : app.replayFiles) {
    Rect row{60, y, 960, 64};
    bool visible = row.y + row.h > 30 && row.y < 690;
    p.rect(row.x, row.y, row.w, row.h, theme::mintPale, 10, 2, theme::olive);
    p.text(entry.title, row.x + 16, row.y, 24, true, theme::brand, row.h, Align::Left, row.w - 330, true);
    Rect play{row.x + row.w - 310, row.y + 10, 150, 44};
    p.rect(play.x, play.y, play.w, play.h, theme::brandBlue, 10);
    p.text(app.data.nativeText("replays.play"), play.x, play.y, 22, true, theme::mint, play.h, Align::Center, play.w);
    drawPressOverlay(app, play, 10);
    if (visible && app.clicked(play)) {
      app.play("click");
      app.playReplayFile(entry.path);
      return;
    }
    Rect del{row.x + row.w - 140, row.y + 10, 120, 44};
    p.rect(del.x, del.y, del.w, del.h, theme::red, 10);
    p.text(app.data.nativeText("replays.delete"), del.x, del.y, 22, true, theme::roseWhisper, del.h, Align::Center, del.w);
    drawPressOverlay(app, del, 10);
    if (visible && app.clicked(del)) {
      app.play("click");
      std::error_code ec;
      std::filesystem::remove(entry.path, ec);
      app.refreshReplayList();
      return;
    }
    y += 74;
  }

  // Replays recorded on the current server (all games, or only mine).
  if (!app.api.isOfficial()) {
    if (!app.serverReplaysLoaded && !app.serverReplaysLoading) app.fetchServerReplays(false);
    y += 10;
    p.text(app.data.nativeText("replays.serverSection"), 60, y, 24, true, theme::olive, 32);
    auto scopeBtn = [&](float sx, const std::string& label, bool mine) {
      Rect r{sx, y - 4, 140, 40};
      bool on = app.serverReplaysMine == mine;
      p.rect(r.x, r.y, r.w, r.h, on ? theme::mint : theme::neutral, 8, 1, theme::olive);
      p.text(label, r.x + 6, r.y, 21, true, on ? theme::brand : theme::gray, 40, Align::Center, r.w - 12, true);
      drawPressOverlay(app, r, 8);
      if (app.clicked(r) && !on) {
        app.play("click");
        app.serverReplaysMine = mine;
        app.serverReplays.clear();
        app.serverReplaysHasMore = false;
        app.serverReplaysLoaded = false;
        app.fetchServerReplays(false);
        return true;
      }
      return false;
    };
    if (scopeBtn(740, app.data.nativeText("replays.allGames"), false)) return;
    if (scopeBtn(880, app.data.nativeText("replays.myGames"), true)) return;
    y += 48;

    if (app.serverReplaysLoading && app.serverReplays.empty()) {
      p.text("...", 60, y, 24, false, theme::text, 36);
      y += 44;
    } else if (app.serverReplaysFailed && app.serverReplays.empty()) {
      p.text(app.data.nativeText("replays.loadError"), 60, y, 24, false, theme::text, 36);
      y += 48;
    }
    for (auto& entry : app.serverReplays) {
      Rect row{60, y, 960, 72};
      bool visible = row.y + row.h > 30 && row.y < 690;
      p.rect(row.x, row.y, row.w, row.h, theme::mintPale, 10, 2, theme::olive);
      std::string when = entry.endedAt;
      if (when.size() >= 16) when = when.substr(0, 16);
      for (auto& c : when) if (c == 'T') c = ' ';
      std::string title = entry.mode;
      if (!when.empty()) {
        if (!title.empty()) title += " · ";
        title += when;
      }
      title += " · GF " + std::to_string(entry.gf);
      float textW = entry.seat > 0 ? row.w - 330 : row.w - 190;
      p.text(title, row.x + 16, row.y + 4, 22, true, theme::brand, 30, Align::Left, textW, true);
      if (!entry.playersText.empty())
        p.text(entry.playersText, row.x + 16, row.y + 36, 20, false, theme::text, 28, Align::Left, textW, true);
      Rect play{row.x + row.w - 310, row.y + 14, 150, 44};
      if (entry.seat <= 0) play.x = row.x + row.w - 170;
      p.rect(play.x, play.y, play.w, play.h, theme::brandBlue, 10);
      p.text(app.data.nativeText("replays.play"), play.x, play.y, 22, true, theme::mint, play.h, Align::Center, play.w);
      drawPressOverlay(app, play, 10);
      if (visible && app.clicked(play)) {
        app.play("click");
        app.playServerReplay(entry);
        return;
      }
      if (entry.seat > 0) {
        Rect dl{row.x + row.w - 140, row.y + 14, 120, 44};
        p.rect(dl.x, dl.y, dl.w, dl.h, theme::leaf, 10);
        p.text(app.data.nativeText("replays.download"), dl.x, dl.y, 22, true, theme::mint, dl.h, Align::Center, dl.w);
        drawPressOverlay(app, dl, 10);
        if (visible && app.clicked(dl)) {
          app.play("click");
          app.downloadServerReplay(entry);
          return;
        }
      }
      y += 82;
    }
    if (app.serverReplaysHasMore) {
      Rect more{420, y, 240, 44};
      p.rect(more.x, more.y, more.w, more.h, theme::brandBlue, 10);
      p.text(app.data.nativeText("replays.loadMore"), more.x, more.y, 22, true, theme::mint, more.h, Align::Center, more.w);
      drawPressOverlay(app, more, 10);
      if (y < 690 && app.clicked(more)) {
        app.play("click");
        app.fetchServerReplays(true);
        return;
      }
      y += 54;
    }
  }

  float totalH = (y - 30) + 24.0f; // bottom padding so the last row clears the edge
  app.pageScrollMax = totalH;
  app.pageScroll = std::clamp(app.pageScroll, 0.0f, std::max(0.0f, totalH - 660.0f));
  app.pageScroll = drawScrollbar(app, "replays", Rect{1054, 38, 12, 644}, app.pageScroll,
                                 std::max(0.0f, totalH - 660.0f));
}

} // namespace gf
