#include "app/app.h"
#include "ui/modview.h"
#include "ui/theme.h"

namespace gf {

void drawHome(App& app) {
  auto& p = app.p;
  drawBackdropImage(app, "/images/screens/home.webp");
  const float BY = 30;
  // Logo: width 590, height 190.
  Texture logo = app.images.asset("/images/logo.webp");
  p.image(logo, 240, BY + 90, 590, 190);

  // Text form at (300, 330), width 480, height 190.
  const float formX = 300, formY = BY + 300;
  // Caption "Prophet Name" above the field, with the web client's pale halo.
  p.text(app.data.text("home", "userName"), formX + 50, formY, 25, true, theme::brand, 30, Align::Left, 360, true, false, theme::yellowWhisper);
  // Input field.
  Rect field{formX + 50, formY + 30, 360, 34};
  textField(app, "home.name", field, app.nameInput, 18, 25, theme::input, theme::olive);
  if (app.activeFieldId == "home.name") {
    app.activeSubmit = [&app]() {
      app.play("click");
      app.submitName(app.nameInput);
    };
  }
  // Submit button: framed inner border and outlined label, like the web client.
  Rect submit{formX, formY + 90, 480, 90};
  p.rect(submit.x, submit.y, submit.w, submit.h, theme::brand, 20);
  p.rect(submit.x + 4, submit.y + 4, submit.w - 8, submit.h - 8, Color(0, 0, 0, 0), 16, 2, theme::mint);
  p.text(app.data.text("home", "setUserName"), submit.x + 10, submit.y, 60, true, theme::mint, 90, Align::Center, submit.w - 20, true, false, theme::ink, 1.5f);
  drawPressOverlay(app, submit, 20);
  if (app.clicked(submit)) {
    app.play("click");
    app.submitName(app.nameInput);
  }
  // Saved replays library.
  Rect replays{formX + 120, submit.y + submit.h + 24, 240, 48};
  p.rect(replays.x, replays.y, replays.w, replays.h, theme::brandBlue, 12);
  p.text(app.data.nativeText("replays.title"), replays.x, replays.y, 24, true, theme::mint, replays.h, Align::Center, replays.w);
  drawPressOverlay(app, replays, 12);
  if (app.clicked(replays)) {
    app.play("click");
    app.refreshReplayList();
    app.replayOpen = true;
    app.pageScroll = 0;
  }
  // Streamed mods' additions after the home page (flash-look's credits).
  if (app.modRuntime) {
    ModVNode added = app.modRuntime->renderAdded("Home", "{}", "after");
    if (!added.type.empty()) drawModVNode(app, added, 300, replays.y + replays.h + 16, 480, 20);
  }

  // Connection feedback at the bottom of the page (not shown while offline
  // on first launch, before any server was selected).
  if (!app.authReady && app.serverChosen) {
    std::string msg;
    if (app.authFailed) msg = app.data.nativeText("app.serverSignInFailed") + app.authError;
    else msg = app.data.nativeText("app.connecting");
    if (!msg.empty()) p.text(msg, 0, 630, 22, true, theme::cream, 28, Align::Center, 1080, true);
  }
}

} // namespace gf
