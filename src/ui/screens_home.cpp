#include "app/app.h"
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
  // Caption "Prophet Name" above the field.
  p.text(app.data.text("home", "userName"), formX + 50, formY, 25, true, theme::brand, 30, Align::Left, 360, true);
  // Input field.
  Rect field{formX + 50, formY + 30, 360, 34};
  textField(app, "home.name", field, app.nameInput, 18, 25, theme::input, theme::olive);
  if (app.activeFieldId == "home.name") {
    app.activeSubmit = [&app]() {
      app.play("click");
      app.submitName(app.nameInput);
    };
  }
  // Submit button.
  Rect submit{formX, formY + 90, 480, 90};
  p.rect(submit.x, submit.y, submit.w, submit.h, theme::brand, 20, 2, theme::brand);
  p.text(app.data.text("home", "setUserName"), submit.x + 10, submit.y, 60, true, theme::mint, 90, Align::Center, submit.w - 20, true);
  drawPressOverlay(app, submit, 20);
  if (app.clicked(submit)) {
    app.play("click");
    app.submitName(app.nameInput);
  }

  // Connection feedback at the bottom of the page.
  if (!app.authReady) {
    std::string msg;
    if (app.authFailed) msg = app.authError == "official" ? "Official server is not ready yet. Use Server to add a custom server." : "Server sign-in failed: " + app.authError;
    else msg = "Connecting...";
    if (!msg.empty()) p.text(msg, 0, 630, 22, true, theme::cream, 28, Align::Center, 1080, true);
  }
}

} // namespace gf
