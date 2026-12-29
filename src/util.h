#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gf {

struct Color {
  float r = 1, g = 1, b = 1, a = 1;
  Color() = default;
  Color(float r_, float g_, float b_, float a_ = 1) : r(r_), g(g_), b(b_), a(a_) {}
  static Color hex(uint32_t rgb, float alpha = 1) {
    return Color(((rgb >> 16) & 0xff) / 255.0f, ((rgb >> 8) & 0xff) / 255.0f, (rgb & 0xff) / 255.0f, alpha);
  }
  static std::optional<Color> parse(std::string_view s);
  Color withAlpha(float alpha) const { return Color(r, g, b, alpha); }
  static Color mix(const Color& x, const Color& y, float t) {
    return Color(x.r + (y.r - x.r) * t, x.g + (y.g - x.g) * t, x.b + (y.b - x.b) * t, x.a + (y.a - x.a) * t);
  }
};

struct Vec2 { float x = 0, y = 0; };
struct Rect { float x = 0, y = 0, w = 0, h = 0; };
inline bool contains(const Rect& r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
inline Rect inset(const Rect& r, float d) { return {r.x + d, r.y + d, r.w - 2 * d, r.h - 2 * d}; }

uint64_t nowMs();
uint64_t monotonicMs();
void sleepMs(int ms);

std::string trim(std::string_view s);
std::vector<std::string> splitUtf8(std::string_view s);
bool isWideCodepoint(uint32_t cp);
int textWidthUnits(std::string_view s); // original getUserNameWidth: wide characters count as 2
std::string toLower(std::string s);
std::string urlEncode(std::string_view s);
std::string homeDir();
std::string configDir();
std::string dataDir();
std::string cacheDir();
bool ensureDir(const std::string& path);
std::string readFile(const std::string& path, bool* ok = nullptr);
// Atomically writes `data` to `path` (temp file + rename). When mode >= 0 the
// file is created with exactly those permissions before it becomes visible.
bool writeFile(const std::string& path, std::string_view data, int mode = -1);
std::string pathJoin(const std::string& a, const std::string& b);

} // namespace gf
