#include "app/app.h"
#include "ui/modview.h"
#include "ui/theme.h"

namespace gf {

void drawTraining(App& app) {
  auto& p = app.p;
  drawBackdropImage(app, "/images/screens/room.webp");
  const float BY = 30;
  const Rules& r = app.data.rules();

  int count = app.config.trainingPlayerCount ? app.config.trainingPlayerCount : r.minPlayers;
  count = std::clamp(count, r.minPlayers, r.maxPlayers);
  int tiebreak = app.config.trainingTiebreakGF;
  if (tiebreak >= 0 && std::find(r.tiebreakValues.begin(), r.tiebreakValues.end(), tiebreak) == r.tiebreakValues.end()) tiebreak = -1;

  // Column: padding-top 150, gap 50.
  float y = BY + 150;

  // Trainee count button: 600 x 100.
  Rect countBtn{(1080 - 600) / 2.0f, y, 600, 100};
  p.rect(countBtn.x, countBtn.y, countBtn.w, countBtn.h, theme::lavender, 20, 4, theme::brandBlue);
  std::string countText = app.fmt(app.data.text("training", "playerCount"), "count", std::to_string(count));
  p.text(countText, countBtn.x, countBtn.y, 65, true, theme::brandBlue, 100, Align::Center, countBtn.w, true);
  drawPressOverlay(app, countBtn, 20);
  if (app.clicked(countBtn)) { app.play("click"); app.openDialog(Dialog::TrainingCount); }
  y += 100 + 50;

  // Room buttons row: tiebreak (200 x 70) and Mods, like the web client.
    bool showMods = false;
    {
        const ModeInfo* tm = app.data.mode("training");
        std::string modeModId = tm ? tm->modId : "";
        for (auto& m : app.data.mods()) {
            if (!m.isListed) continue;
            if (m.chosenBy == "room" || (m.chosenBy == "mode" && m.id == modeModId && !m.settings.empty())) {
                showMods = true;
                break;
            }
        }
    }
    bool hasTiebreak = !r.tiebreakValues.empty();
    float rowY = y;
    float tbX = (1080 - 200) / 2.0f - (showMods && hasTiebreak ? 105.0f : 0.0f);
  if (hasTiebreak) {
    Rect tb{tbX, rowY, 200, 70};
    p.rect(tb.x, tb.y, tb.w, tb.h, theme::brand, 10);
    p.rect(tb.x + 2, tb.y + 2, tb.w - 4, tb.h - 4, Color(0, 0, 0, 0), 8, 1, theme::mint);
    p.text(app.data.text("private", "tiebreak"), tb.x + 10, tb.y + 6, 24, true, theme::mint, 30, Align::Center, 180, true);
    if (tiebreak >= 0) {
      Rect gf{tb.x + 40, tb.y + 34, 120, 28};
      p.rect(gf.x, gf.y, gf.w, gf.h, theme::mint, 14, 2, theme::brand);
      std::string val = std::to_string(tiebreak);
      float w1 = p.measure("G.F.", 20, true), w2 = p.measure(val, 20, true);
      float x0 = gf.x + (gf.w - (w1 + w2)) / 2.0f;
      p.text("G.F.", x0, gf.y, 20, true, theme::orangeDark, 24);
      p.text(val, x0 + w1, gf.y, 20, true, theme::pinkLight, 24);
    } else {
      p.rect(tb.x + 40, tb.y + 34, 120, 24, theme::brand, 12, 1, theme::mint);
      p.text(app.data.text("private", "tiebreakNone"), tb.x + 40, tb.y + 34, 18, false, theme::mint, 24, Align::Center, 120, true);
    }
    drawPressOverlay(app, tb, 10);
    if (app.clicked(tb)) { app.tiebreakForLobby = false; app.openDialog(Dialog::Tiebreak); }
  }
    if (showMods) {
        float mbx = hasTiebreak ? tbX + 210 : (1080 - 200) / 2.0f;
        Rect mb{mbx, rowY, 200, 70};
        p.rect(mb.x, mb.y, mb.w, mb.h, theme::brand, 10);
        p.rect(mb.x + 2, mb.y + 2, mb.w - 4, mb.h - 4, Color(0, 0, 0, 0), 8, 1, theme::mint);
        std::string modsLabel = app.data.nativeText("lobby.mods") + " (" + std::to_string(app.data.setup().mods.size()) + ")";
        p.text(modsLabel, mb.x, mb.y, 24, true, theme::mint, mb.h, Align::Center, mb.w, true);
        drawPressOverlay(app, mb, 10);
        if (app.clicked(mb)) {
            app.play("click");
            app.roomModsOn = app.data.setup().mods;
            app.roomModsSettings = app.data.setup().settings.is_object() ? app.data.setup().settings : ojson::object();
            app.pageScroll = 0;
            app.openDialog(Dialog::RoomMods);
        }
    }
    y = rowY + (hasTiebreak || showMods ? 70 : 0) + 50;
    // Streamed mods' room buttons (e.g. starting-cards' picker button).
    y += drawModRoomButtons(app, (1080 - 200) / 2.0f, y, 200);

  // Main action: 480 x 90.
  Rect start{(1080 - 480) / 2.0f, y, 480, 90};
  p.rect(start.x, start.y, start.w, start.h, theme::creamYellow, 20, 4, theme::tan);
  p.text(app.data.text("private", "startGame"), start.x + 6, start.y, 60, true, theme::text, 90, Align::Center, start.w - 12, true);
  drawPressOverlay(app, start, 20);
  if (app.clicked(start)) { app.startTraining(); }
}

} // namespace gf
