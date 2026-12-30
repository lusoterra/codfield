#pragma once
#include "game/modruntime.h"

namespace gf {

class App;

// Draws every on-mod's roomButtons stacked at (x, y) with the given width.
// Returns the height consumed (0 when no mod adds room buttons).
float drawModRoomButtons(App& app, float x, float y, float w);

// Draws a streamed mod's rendered vnode tree with the native painter:
// containers stack vertically, text uses the theme, Button-like nodes are
// clickable (invoking their JS action), images stream from the server.
// Returns the height consumed.
float drawModVNode(App& app, const ModVNode& node, float x, float y, float w, float fontSize = 24);

} // namespace gf
