#include "ui/theme.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "ui/icons.h"

namespace gf::theme {

Color teamGround(int team) {
  static const uint32_t colors[] = {0xeeeeee, 0xccffcc, 0xffcccc, 0xffffcc, 0xccccff, 0xffddbb, 0xbbeeee, 0xffccee, 0xdddddd};
  return Color::hex(colors[std::clamp(team, 0, 8)]);
}
Color teamLine(int team) {
  static const uint32_t colors[] = {0xaaaaaa, 0x88bb88, 0xbb8888, 0xaaaa88, 0x8888bb, 0xbb8855, 0x559999, 0xbb66aa, 0x777777};
  return Color::hex(colors[std::clamp(team, 0, 8)]);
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
