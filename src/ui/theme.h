#pragma once
#include <string>

#include "game/catalog.h"
#include "gfx/image.h"
#include "gfx/painter.h"
#include "util.h"

namespace gf::theme {

inline Color page = Color::hex(0x55bb99);
inline Color brand = Color::hex(0x008f6f);
inline Color brandBlue = Color::hex(0x006f8f);
inline Color mint = Color::hex(0xeeffee);
inline Color cream = Color::hex(0xffffee);
inline Color input = Color::hex(0xeeffaa);
inline Color olive = Color::hex(0x889955);
inline Color leaf = Color::hex(0x77bb33);
inline Color lavender = Color::hex(0xeeeeff);
inline Color roseWhisper = Color::hex(0xffeeee);
inline Color pink = Color::hex(0xdd6699);
inline Color red = Color::hex(0xdd4444);
inline Color text = Color::hex(0x4f4f4f);
inline Color yellowWhisper = Color::hex(0xffffdd);
inline Color blue = Color::hex(0x1177bb);
inline Color creamYellow = Color::hex(0xffeebb);
inline Color tan = Color::hex(0xccbb88);
inline Color orangeDark = Color::hex(0xcc6644);
inline Color pinkLight = Color::hex(0xdd7799);
inline Color gray = Color::hex(0xaaaaaa);
inline Color periwinkle = Color::hex(0x7777ff);
inline Color blueLight = Color::hex(0x88aaff);
inline Color mintPale = Color::hex(0xddffcc);
inline Color yellowPale = Color::hex(0xffffaa);
inline Color khaki = Color::hex(0xdddd88);
inline Color slate = Color::hex(0x668888);
inline Color neutral = Color::hex(0xeeeeee);
inline Color violet = Color::hex(0x6666ff);
inline Color indigo = Color::hex(0x4444dd);
inline Color ink = Color::hex(0x111111);
inline Color hotPink = Color::hex(0xff6699);
inline Color purpleBright = Color::hex(0x9966ff);
inline Color rose = Color::hex(0xee99bb);
inline Color peach = Color::hex(0xffddaa);
inline Color orange = Color::hex(0xff9900);
inline Color oliveBright = Color::hex(0xccbb44);
inline Color amberPale = Color::hex(0xffeeaa);
inline Color green = Color::hex(0x00aa00);
inline Color greenBright = Color::hex(0x00cc77);
inline Color redDark = Color::hex(0xaa0000);
inline Color redBright = Color::hex(0xff0000);
inline Color steel = Color::hex(0x6688aa);
inline Color cyan = Color::hex(0x00aaee);
inline Color purple = Color::hex(0xaa55cc);
inline Color coral = Color::hex(0xff6666);
inline Color gold = Color::hex(0xeebb00);
inline Color magenta = Color::hex(0xff3399);
inline Color yellow = Color::hex(0xc5c500);
inline Color mintLight = Color::hex(0xeeffee);
inline Color magentaPale = Color::hex(0xffeeff);
inline Color roseTint = Color::hex(0xeeaaaa);
inline Color goldBorder = Color::hex(0xbbbb77);
inline Color chatGreen = Color::hex(0xeeffbf);
inline Color noteGreen = Color::hex(0xf4ffdd);
inline Color dim(0, 0, 0, 0.75f);

// Dark-mode mod support: the palette above is reassigned between the light
// values (as declared) and the dark-mode mod's CSS values by applyDarkMode(),
// so toggling the mod recolors the whole UI on the next frame.
inline bool darkMode = false;
inline Color bar = Color::hex(0x008f6f);     // top/bottom bar background
inline Color barFace = Color::hex(0xeeffee); // bar button face background
inline Color barText = Color::hex(0x008f6f); // bar button icon/label color
inline Color barInk = Color::hex(0xeeffee);  // light text/icons directly on the bar
void applyDarkMode(bool dark);
// Rebuilds the palette from the base colors plus the :root custom properties
// of every streamed mod style that is on (in server load order). This is the
// generic path dark-mode also goes through; applyDarkMode's special case
// remains the base layer underneath it.
void applyModTheme(const GameData& data);

Color teamGround(int team);
Color teamLine(int team);
Color elementColor(const GameData& data, const std::string& element);
Color guardianColor(const GameData& data, const std::string& guardian);
Color curseColor(const GameData& data, const std::string& curse);
Color itemColor(const GameData& data, const ItemDef& item);
Color curseTextColor(const GameData& data, const std::string& curse);
Color responseTextColor(const std::string& command);
Color responseBackgroundColor(const std::string& command);

std::string rotateSvg(const char* svg, float degrees);
void drawTeamIcon(Painter& p, ImageCache& img, int team, float x, float y, float size);

} // namespace gf::theme
