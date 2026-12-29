#pragma once
#include <string>

#include "game/catalog.h"
#include "gfx/image.h"
#include "gfx/painter.h"
#include "util.h"

namespace gf::theme {

inline const Color page = Color::hex(0x55bb99);
inline const Color brand = Color::hex(0x008f6f);
inline const Color brandBlue = Color::hex(0x006f8f);
inline const Color mint = Color::hex(0xeeffee);
inline const Color cream = Color::hex(0xffffee);
inline const Color input = Color::hex(0xeeffaa);
inline const Color olive = Color::hex(0x889955);
inline const Color leaf = Color::hex(0x77bb33);
inline const Color lavender = Color::hex(0xeeeeff);
inline const Color roseWhisper = Color::hex(0xffeeee);
inline const Color pink = Color::hex(0xdd6699);
inline const Color red = Color::hex(0xdd4444);
inline const Color text = Color::hex(0x4f4f4f);
inline const Color yellowWhisper = Color::hex(0xffffdd);
inline const Color blue = Color::hex(0x1177bb);
inline const Color creamYellow = Color::hex(0xffeebb);
inline const Color tan = Color::hex(0xccbb88);
inline const Color orangeDark = Color::hex(0xcc6644);
inline const Color pinkLight = Color::hex(0xdd7799);
inline const Color gray = Color::hex(0xaaaaaa);
inline const Color periwinkle = Color::hex(0x7777ff);
inline const Color blueLight = Color::hex(0x88aaff);
inline const Color mintPale = Color::hex(0xddffcc);
inline const Color yellowPale = Color::hex(0xffffaa);
inline const Color khaki = Color::hex(0xdddd88);
inline const Color slate = Color::hex(0x668888);
inline const Color neutral = Color::hex(0xeeeeee);
inline const Color violet = Color::hex(0x6666ff);
inline const Color indigo = Color::hex(0x4444dd);
inline const Color ink = Color::hex(0x111111);
inline const Color hotPink = Color::hex(0xff6699);
inline const Color purpleBright = Color::hex(0x9966ff);
inline const Color rose = Color::hex(0xee99bb);
inline const Color peach = Color::hex(0xffddaa);
inline const Color orange = Color::hex(0xff9900);
inline const Color oliveBright = Color::hex(0xccbb44);
inline const Color amberPale = Color::hex(0xffeeaa);
inline const Color green = Color::hex(0x00aa00);
inline const Color greenBright = Color::hex(0x00cc77);
inline const Color redDark = Color::hex(0xaa0000);
inline const Color redBright = Color::hex(0xff0000);
inline const Color steel = Color::hex(0x6688aa);
inline const Color cyan = Color::hex(0x00aaee);
inline const Color purple = Color::hex(0xaa55cc);
inline const Color coral = Color::hex(0xff6666);
inline const Color gold = Color::hex(0xeebb00);
inline const Color magenta = Color::hex(0xff3399);
inline const Color yellow = Color::hex(0xc5c500);
inline const Color mintLight = Color::hex(0xeeffee);
inline const Color magentaPale = Color::hex(0xffeeff);
inline const Color roseTint = Color::hex(0xeeaaaa);
inline const Color goldBorder = Color::hex(0xbbbb77);
inline const Color chatGreen = Color::hex(0xeeffbf);
inline const Color noteGreen = Color::hex(0xf4ffdd);
inline const Color dim(0, 0, 0, 0.75f);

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
