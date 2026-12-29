#include "ui/theme.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "ui/icons.h"

namespace gf::theme {

void applyDarkMode(bool dark) {
  darkMode = dark;
  auto H = [](uint32_t v) { return Color::hex(v); };
  if (!dark) {
    page = H(0x55bb99); brand = H(0x008f6f); brandBlue = H(0x006f8f); mint = H(0xeeffee);
    cream = H(0xffffee); input = H(0xeeffaa); olive = H(0x889955); leaf = H(0x77bb33);
    lavender = H(0xeeeeff); roseWhisper = H(0xffeeee); pink = H(0xdd6699); red = H(0xdd4444);
    text = H(0x4f4f4f); yellowWhisper = H(0xffffdd); blue = H(0x1177bb); creamYellow = H(0xffeebb);
    tan = H(0xccbb88); orangeDark = H(0xcc6644); pinkLight = H(0xdd7799); gray = H(0xaaaaaa);
    periwinkle = H(0x7777ff); blueLight = H(0x88aaff); mintPale = H(0xddffcc); yellowPale = H(0xffffaa);
    khaki = H(0xdddd88); slate = H(0x668888); neutral = H(0xeeeeee); violet = H(0x6666ff);
    indigo = H(0x4444dd); ink = H(0x111111); hotPink = H(0xff6699); purpleBright = H(0x9966ff);
    rose = H(0xee99bb); peach = H(0xffddaa); orange = H(0xff9900); oliveBright = H(0xccbb44);
    amberPale = H(0xffeeaa); green = H(0x00aa00); greenBright = H(0x00cc77); redDark = H(0xaa0000);
    redBright = H(0xff0000); steel = H(0x6688aa); cyan = H(0x00aaee); purple = H(0xaa55cc);
    coral = H(0xff6666); gold = H(0xeebb00); magenta = H(0xff3399); yellow = H(0xc5c500);
    mintLight = H(0xeeffee); magentaPale = H(0xffeeff); roseTint = H(0xeeaaaa); goldBorder = H(0xbbbb77);
    chatGreen = H(0xeeffbf); noteGreen = H(0xf4ffdd); dim = Color(0, 0, 0, 0.75f);
    bar = brand; barFace = mint; barText = brand; barInk = mint;
    return;
  }
  // The dark-mode mod's CSS custom properties (its style.css), mapped onto
  // the native palette names. Context-specific flips in the stylesheet are
  // approximated with the bar* variables below.
  page = H(0x0c0f14); brand = H(0x4fd1a1); brandBlue = H(0x72b7f5); mint = H(0x1a1f29);
  cream = H(0x1a1f29); input = H(0x10141b); olive = H(0x7c899c); leaf = H(0x4fd1a1);
  lavender = H(0x1a1f29); roseWhisper = H(0x1a1f29); pink = H(0xf58ab5); red = H(0xff8585);
  text = H(0xe6e9ef); yellowWhisper = H(0x302a14); blue = H(0x72b7f5); creamYellow = H(0x28303e);
  tan = H(0xedb94f); orangeDark = H(0xf7a35c); pinkLight = H(0xff9dbd); gray = H(0x8590a2);
  periwinkle = H(0xa3a8ff); blueLight = H(0x72b7f5); mintPale = H(0x1a1f29); yellowPale = H(0x3d3414);
  khaki = H(0x8f7a2e); slate = H(0x9ca7b8); neutral = H(0x28303e); violet = H(0x4a4c96);
  indigo = H(0xa9a5ff); ink = H(0x111111); hotPink = H(0xff6fa3); purpleBright = H(0x9966ff);
  rose = H(0xb03a6c); peach = H(0xffddaa); orange = H(0xf59a23); oliveBright = H(0x8a7420);
  amberPale = H(0xfff1cc); green = H(0x4cc24c); greenBright = H(0x1c7a5b); redDark = H(0xff8585);
  redBright = H(0xff0000); steel = H(0x8fb3d9); cyan = H(0x00aaee); purple = H(0xcf8aec);
  coral = H(0xff6666); gold = H(0xedb94f); magenta = H(0xff3399); yellow = H(0xc5c500);
  mintLight = H(0x1a1f29); magentaPale = H(0xffeeff); roseTint = H(0xeeaaaa); goldBorder = H(0xffdc8f);
  chatGreen = H(0x12161d); noteGreen = H(0x1a1f29); dim = Color(4 / 255.f, 6 / 255.f, 10 / 255.f, 0.72f);
  bar = H(0x141922); barFace = H(0x28303e); barText = H(0xe6e9ef); barInk = H(0xe6e9ef);
}

Color teamGround(int team) {
  static const uint32_t light[] = {0xeeeeee, 0xccffcc, 0xffcccc, 0xffffcc, 0xccccff, 0xffddbb, 0xbbeeee, 0xffccee, 0xdddddd};
  static const uint32_t dark[] = {0x2a313e, 0x173b2a, 0x48202a, 0x3d3614, 0x262e63, 0x4a2c13, 0x113e47, 0x43214d, 0x20242c};
  return Color::hex(darkMode ? dark[std::clamp(team, 0, 8)] : light[std::clamp(team, 0, 8)]);
}
Color teamLine(int team) {
  static const uint32_t light[] = {0xaaaaaa, 0x88bb88, 0xbb8888, 0xaaaa88, 0x8888bb, 0xbb8855, 0x559999, 0xbb66aa, 0x777777};
  static const uint32_t dark[] = {0x98a4b8, 0x55cf8b, 0xf57f8d, 0xe5c751, 0x93a2ff, 0xf5a355, 0x52cbdc, 0xde88ec, 0x7b8698};
  return Color::hex(darkMode ? dark[std::clamp(team, 0, 8)] : light[std::clamp(team, 0, 8)]);
}

Color elementColor(const GameData& data, const std::string& element) {
  if (element.empty()) return text;
  if (auto* e = data.element(element)) {
    if (!e->color.empty()) if (auto c = Color::parse(e->color)) return *c;
    static const uint32_t colors[] = {0xff6666, 0x6666ff, 0xff9900, 0x6688aa, 0xc5c500, 0xaa55cc, 0x00aaee, 0x008800, 0xeeaaaa, 0xbbbb77, 0x9966ff};
    int idx = e->index;
    if (idx >= 0 && idx < 11) return Color::hex(colors[idx]);
  }
  return text;
}

Color guardianColor(const GameData& data, const std::string& guardian) {
  if (auto* g = data.guardian(guardian)) {
    if (!g->color.empty()) if (auto c = Color::parse(g->color)) return *c;
    static const uint32_t colors[] = {0xff6666, 0x6666ff, 0xff9900, 0x6688aa, 0xc5c500, 0xaa55cc, 0x00aaee, 0x008800, 0xeeaaaa, 0xbbbb77};
    if (g->index >= 0 && g->index < 10) return Color::hex(colors[g->index]);
  }
  return text;
}

Color curseColor(const GameData& data, const std::string& curse) {
  if (auto* c = data.curse(curse)) {
    if (!c->color.empty()) if (auto col = Color::parse(c->color)) return *col;
    static const uint32_t colors[] = {0x6688aa, 0xff6666, 0x4f4f4f, 0x4f4f4f, 0x6666ff, 0xc5c500, 0xff9900, 0xaa55cc};
    if (c->index >= 0 && c->index < 8) return Color::hex(colors[c->index]);
  }
  return text;
}

Color itemColor(const GameData& data, const ItemDef& item) {
  if (!item.guardian.empty()) return guardianColor(data, item.guardian);
  return elementColor(data, item.element);
}

Color curseTextColor(const GameData& data, const std::string& curse) {
  if (curse == "hell") return ink;
  if (curse == "heaven") return neutral;
  return curseColor(data, curse);
}

Color responseTextColor(const std::string& command) {
  if (command == "bounce") return gold;
  if (command == "reflect") return magenta;
  if (command == "block") return green;
  return text;
}

Color responseBackgroundColor(const std::string& command) {
  if (command == "bounce") return cream;
  if (command == "reflect") return magentaPale;
  if (command == "block") return mintLight;
  return cream;
}

std::string rotateSvg(const char* svg, float degrees) {
  std::string s(svg);
  size_t open = s.find('>');
  size_t close = s.rfind("</svg>");
  if (open == std::string::npos || close == std::string::npos) return s;
  std::string body = s.substr(open + 1, close - open - 1);
  char buf[128];
  snprintf(buf, sizeof(buf), "<g transform=\"rotate(%.1f 12 12)\">", (double)degrees);
  return s.substr(0, open + 1) + buf + body + "</g>" + s.substr(close);
}

void drawTeamIcon(Painter& p, ImageCache& img, int team, float x, float y, float size) {
  const char* svg = icons::CIRCLE_ICON;
  float turn = 0;
  bool small = false;
  if (team > 0) {
    switch ((team - 1) % 8) {
      case 0: svg = icons::TRIANGLE_ICON; turn = 0; break;
      case 1: svg = icons::TRIANGLE_ICON; turn = 180; break;
      case 2: svg = icons::SQUARE_ICON; turn = 45; small = true; break;
      case 3: svg = icons::SQUARE_ICON; turn = 0; break;
      case 4: svg = icons::PENTAGON_ICON; turn = 0; break;
      case 5: svg = icons::HEXAGON_ICON; turn = 0; break;
      case 6: svg = icons::STAR_ICON; turn = 0; break;
      case 7: svg = icons::CROSS_ICON; turn = 0; break;
    }
  }
  std::string svgStr = turn != 0 ? rotateSvg(svg, turn) : std::string(svg);
  int px = (int)std::max(48.0f, size * 4);
  Texture t = img.svg(svgStr, px, px);
  float drawSize = small ? size * 0.9f : size;
  float inset = (size - drawSize) * 0.5f;
  p.icon(t, x + inset, y + inset, drawSize, drawSize, teamLine(team));
}

} // namespace gf::theme
