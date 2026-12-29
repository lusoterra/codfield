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
  app.pageScroll = std::clamp(app.pageScroll - wheel * 60.0f, 0.0f, std::max(0.0f, app.pageScrollMax - 630.0f));
  float scroll = app.pageScroll;

  float y = 30 + 16 - scroll;
  p.text(app.data.nativeText("replays.title"), 60, y, 36, true, theme::leaf, 48);
  Rect openBtn{820, y, 200, 44};
  p.rect(openBtn.x, openBtn.y, openBtn.w, openBtn.h, theme::brandBlue, 10);
  p.text(app.data.nativeText("replays.openFile"), openBtn.x, openBtn.y, 22, true, theme::mint, openBtn.h, Align::Center, openBtn.w, true);
  drawPressOverlay(app, openBtn, 10);
  if (app.clicked(openBtn)) app.pickReplayFile();
  y += 64;

  if (app.replayFiles.empty()) {
    p.text(app.data.nativeText("replays.empty"), 60, y + 40, 24, false, theme::text, 36);
    y += 120;
  }
  for (auto& entry : app.replayFiles) {
    Rect row{60, y, 960, 64};
    p.rect(row.x, row.y, row.w, row.h, theme::mintPale, 10, 2, theme::olive);
    p.text(entry.title, row.x + 16, row.y, 24, true, theme::brand, row.h, Align::Left, row.w - 330, true);
    Rect play{row.x + row.w - 310, row.y + 10, 150, 44};
    p.rect(play.x, play.y, play.w, play.h, theme::brandBlue, 10);
    p.text(app.data.nativeText("replays.play"), play.x, play.y, 22, true, theme::mint, play.h, Align::Center, play.w);
    drawPressOverlay(app, play, 10);
    if (app.clicked(play)) {
      app.play("click");
      app.playReplayFile(entry.path);
      return;
    }
    Rect del{row.x + row.w - 140, row.y + 10, 120, 44};
    p.rect(del.x, del.y, del.w, del.h, theme::red, 10);
    p.text(app.data.nativeText("replays.delete"), del.x, del.y, 22, true, theme::roseWhisper, del.h, Align::Center, del.w);
    drawPressOverlay(app, del, 10);
    if (app.clicked(del)) {
      app.play("click");
      std::error_code ec;
      std::filesystem::remove(entry.path, ec);
      app.refreshReplayList();
      return;
    }
    y += 74;
  }
  app.pageScrollMax = y - 30;
}

} // namespace gf
