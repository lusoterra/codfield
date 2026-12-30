#include "ui/theme.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

#include "game/modstream.h"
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

namespace {
// Team colors overridden by streamed mod styles (--team-N-ground/line).
Color teamGroundOverride[9];
Color teamLineOverride[9];
bool hasTeamGround[9] = {};
bool hasTeamLine[9] = {};

std::string hexOf(Color c) {
  char buf[40];
  auto byte = [](float v) { return (int)std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f); };
  if (c.a < 0.999f) {
    snprintf(buf, sizeof(buf), "rgba(%d,%d,%d,%.3f)", byte(c.r), byte(c.g), byte(c.b), (double)c.a);
  } else {
    snprintf(buf, sizeof(buf), "#%02x%02x%02x", byte(c.r), byte(c.g), byte(c.b));
  }
  return buf;
}
} // namespace

void applyModTheme(const GameData& data) {
  // Base layer first (light palette, or the dark-mode special case), then
  // every on-mod's streamed :root variables in load order, later sheets win.
  applyDarkMode(data.isModOn("dark-mode"));
  for (int i = 0; i < 9; i++) hasTeamGround[i] = hasTeamLine[i] = false;

  auto stringify = [](const ojson& v) -> std::optional<std::string> {
    if (v.is_boolean()) return v.get<bool>() ? "true" : "false";
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number_integer()) return std::to_string(v.get<long long>());
    if (v.is_number_unsigned()) return std::to_string(v.get<unsigned long long>());
    if (v.is_number_float()) {
      double d = v.get<double>();
      if (std::floor(d) == d && std::abs(d) < 9.0e15) return std::to_string((long long)d);
      return v.dump();
    }
    return std::nullopt;
  };
  ModAttrLookup attrs = [&](const std::string& attr) -> std::optional<std::string> {
    if (attr == "data-layout") return std::string("desktop");
    // data-<mod>-<setting>: the registry sets these for every setting of
    // every active mod. Match the longest mod id prefix (ids contain '-').
    const ModInfo* best = nullptr;
    std::string bestSetting;
    for (auto& m : data.mods()) {
      std::string prefix = "data-" + m.id + "-";
      if (attr.rfind(prefix, 0) == 0 && (!best || m.id.size() > best->id.size())) {
        best = &m;
        bestSetting = attr.substr(prefix.size());
      }
    }
    if (!best) return std::nullopt;
    const ojson& vals = data.modSettings(best->id);
    if (vals.is_object() && vals.contains(bestSetting)) return stringify(vals[bestSetting]);
    for (auto& [name, def] : best->settings) {
      if (name != bestSetting) continue;
      if (def.type == ModSettingDef::Type::Bool) return def.boolean ? "true" : "false";
      if (def.type == ModSettingDef::Type::Number) return std::to_string((long long)def.number);
      return def.str;
    }
    return std::nullopt;
  };

  std::map<std::string, std::string> props; // --name -> raw value, load order
  for (auto& style : data.modStyles()) {
    if (!data.isModOn(style.id)) continue;
    for (auto& [name, value] : collectRootCustomProperties(style.css, attrs)) props[name] = value;
  }
  if (props.empty()) return;

  // var() resolution seeds from the base palette so sheet aliases to tokens
  // it does not redefine still resolve.
  struct Token {
    const char* name;
    Color* field;
  };
  const Token tokens[] = {
      {"--page", &page}, {"--brand", &brand},        {"--brand-blue", &brandBlue}, {"--mint", &mint},
      {"--cream", &cream}, {"--input", &input},       {"--olive", &olive},       {"--leaf", &leaf},
      {"--lavender", &lavender}, {"--rose-whisper", &roseWhisper}, {"--pink", &pink}, {"--red", &red},
      {"--text", &text}, {"--yellow-whisper", &yellowWhisper}, {"--blue", &blue}, {"--cream-yellow", &creamYellow},
      {"--tan", &tan},   {"--orange-dark", &orangeDark}, {"--pink-light", &pinkLight}, {"--gray", &gray},
      {"--chat-green", &chatGreen}, {"--periwinkle", &periwinkle}, {"--blue-light", &blueLight},
      {"--note-green", &noteGreen}, {"--mint-pale", &mintPale}, {"--yellow-pale", &yellowPale},
      {"--khaki", &khaki}, {"--slate", &slate},       {"--neutral", &neutral},   {"--violet", &violet},
      {"--indigo", &indigo}, {"--ink", &ink},         {"--hot-pink", &hotPink},  {"--purple-bright", &purpleBright},
      {"--rose", &rose}, {"--peach", &peach},         {"--orange", &orange},     {"--olive-bright", &oliveBright},
      {"--amber-pale", &amberPale}, {"--green", &green}, {"--green-bright", &greenBright},
      {"--red-dark", &redDark}, {"--red-bright", &redBright}, {"--steel", &steel}, {"--cyan", &cyan},
      {"--purple", &purple}, {"--coral", &coral},     {"--gold", &gold},         {"--magenta", &magenta},
      {"--yellow", &yellow}, {"--mint-light", &mintLight}, {"--magenta-pale", &magentaPale},
      {"--rose-tint", &roseTint}, {"--gold-border", &goldBorder}, {"--dim", &dim},
  };
  std::map<std::string, std::string> base;
  for (auto& t : tokens) base[t.name] = hexOf(*t.field);

  std::function<std::optional<std::string>(const std::string&, int)> resolve =
      [&](const std::string& value, int depth) -> std::optional<std::string> {
    if (depth > 16) return std::nullopt;
    std::string out;
    size_t i = 0;
    while (i < value.size()) {
      size_t at = value.find("var(", i);
      if (at == std::string::npos) {
        out += value.substr(i);
        break;
      }
      out += value.substr(i, at - i);
      int paren = 1;
      size_t j = at + 4;
      while (j < value.size() && paren > 0) {
        if (value[j] == '(') paren++;
        else if (value[j] == ')') paren--;
        j++;
      }
      if (paren != 0) return std::nullopt;
      std::string inner = value.substr(at + 4, j - at - 5);
      std::string name, fallback;
      int nested = 0;
      size_t comma = std::string::npos;
      for (size_t k = 0; k < inner.size(); k++) {
        if (inner[k] == '(') nested++;
        else if (inner[k] == ')') nested--;
        else if (inner[k] == ',' && nested == 0) {
          comma = k;
          break;
        }
      }
      if (comma != std::string::npos) {
        name = inner.substr(0, comma);
        fallback = inner.substr(comma + 1);
      } else {
        name = inner;
      }
      // Trim name.
      size_t b = name.find_first_not_of(" \t");
      size_t e = name.find_last_not_of(" \t");
      name = b == std::string::npos ? "" : name.substr(b, e - b + 1);
      std::optional<std::string> sub;
      auto pit = props.find(name);
      if (pit != props.end()) sub = resolve(pit->second, depth + 1);
      if (!sub) {
        auto bit = base.find(name);
        if (bit != base.end()) sub = resolve(bit->second, depth + 1);
      }
      if (!sub && !fallback.empty()) sub = resolve(fallback, depth + 1);
      if (!sub) return std::nullopt;
      out += *sub;
      i = j;
    }
    return out;
  };

  for (auto& [name, raw] : props) {
    auto resolved = resolve(raw, 0);
    if (!resolved) continue;
    std::string v = *resolved;
    size_t b = v.find_first_not_of(" \t\r\n");
    size_t e = v.find_last_not_of(" \t\r\n");
    if (b == std::string::npos) continue;
    v = v.substr(b, e - b + 1);
    // Multi-token values (fonts, radii lists) are not single colors.
    if (v.find_first_of(" ,\t") != std::string::npos && v.rfind("rgb(", 0) != 0 && v.rfind("rgba(", 0) != 0) continue;
    auto color = Color::parse(v);
    if (!color) continue;
    if (name.rfind("--team-", 0) == 0) {
      // --team-<n>-ground / --team-<n>-line
      std::string rest = name.substr(7);
      size_t dash = rest.find('-');
      if (dash != std::string::npos && dash > 0 && dash + 1 < rest.size()) {
        int n = 0;
        bool ok = true;
        for (size_t k = 0; k < dash; k++) {
          if (!std::isdigit((unsigned char)rest[k])) ok = false;
          else n = n * 10 + (rest[k] - '0');
        }
        std::string kind = rest.substr(dash + 1);
        if (ok && n >= 0 && n <= 8 && kind == "ground") {
          teamGroundOverride[n] = *color;
          hasTeamGround[n] = true;
          continue;
        }
        if (ok && n >= 0 && n <= 8 && kind == "line") {
          teamLineOverride[n] = *color;
          hasTeamLine[n] = true;
          continue;
        }
      }
      continue;
    }
    for (auto& t : tokens) {
      if (name == t.name) {
        *t.field = *color;
        break;
      }
    }
  }
}

Color teamGround(int team) {
  int t = std::clamp(team, 0, 8);
  if (hasTeamGround[t]) return teamGroundOverride[t];
  static const uint32_t light[] = {0xeeeeee, 0xccffcc, 0xffcccc, 0xffffcc, 0xccccff, 0xffddbb, 0xbbeeee, 0xffccee, 0xdddddd};
  static const uint32_t dark[] = {0x2a313e, 0x173b2a, 0x48202a, 0x3d3614, 0x262e63, 0x4a2c13, 0x113e47, 0x43214d, 0x20242c};
  return Color::hex(darkMode ? dark[t] : light[t]);
}
Color teamLine(int team) {
  int t = std::clamp(team, 0, 8);
  if (hasTeamLine[t]) return teamLineOverride[t];
  static const uint32_t light[] = {0xaaaaaa, 0x88bb88, 0xbb8888, 0xaaaa88, 0x8888bb, 0xbb8855, 0x559999, 0xbb66aa, 0x777777};
  static const uint32_t dark[] = {0x98a4b8, 0x55cf8b, 0xf57f8d, 0xe5c751, 0x93a2ff, 0xf5a355, 0x52cbdc, 0xde88ec, 0x7b8698};
  return Color::hex(darkMode ? dark[t] : light[t]);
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
