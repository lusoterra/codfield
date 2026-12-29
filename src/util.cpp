#include "util.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>
#include <sys/stat.h>

namespace gf {

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::optional<Color> Color::parse(std::string_view s) {
  if (s.empty()) return std::nullopt;
  if (s[0] == '#') {
    std::string h(s.substr(1));
    if (h.size() == 3) h = std::string{h[0], h[0], h[1], h[1], h[2], h[2]};
    if (h.size() == 6) {
      int r = hexVal(h[0]) * 16 + hexVal(h[1]);
      int g = hexVal(h[2]) * 16 + hexVal(h[3]);
      int b = hexVal(h[4]) * 16 + hexVal(h[5]);
      if (r < 0 || g < 0 || b < 0) return std::nullopt;
      return Color(r / 255.f, g / 255.f, b / 255.f, 1);
    }
    return std::nullopt;
  }
  if (s == "white") return Color(1, 1, 1, 1);
  if (s == "black") return Color(0, 0, 0, 1);
  if (s == "transparent") return Color(0, 0, 0, 0);
  if (s.rfind("rgb(", 0) == 0 || s.rfind("rgba(", 0) == 0) {
    int vals[4] = {0, 0, 0, 255};
    int n = 0;
    std::string cur;
    for (size_t i = s.find('(') + 1; i < s.size() && n < 4; i++) {
      char c = s[i];
      if (c == ',' || c == ')' || c == ' ' || c == '/') {
        if (!cur.empty()) { vals[n++] = std::atoi(cur.c_str()); cur.clear(); }
        if (c == ')') break;
      } else cur += c;
    }
    return Color(vals[0] / 255.f, vals[1] / 255.f, vals[2] / 255.f, vals[3] / 255.f);
  }
  return std::nullopt;
}

uint64_t monotonicMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
uint64_t nowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}
void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

std::string trim(std::string_view s) {
  size_t a = 0, b = s.size();
  auto isSpace = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v' || c == 0xE3; };
  while (a < b && isSpace((unsigned char)s[a])) a++;
  while (b > a && isSpace((unsigned char)s[b - 1])) b--;
  return std::string(s.substr(a, b - a));
}

// Decode one UTF-8 codepoint, returning bytes consumed.
static size_t decodeUtf8(std::string_view s, size_t i, uint32_t& cp) {
  unsigned char c = s[i];
  if (c < 0x80) { cp = c; return 1; }
  if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { cp = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F); return 2; }
  if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { cp = ((c & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F); return 3; }
  if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { cp = ((c & 0x07) << 18) | ((s[i + 1] & 0x3F) << 12) | ((s[i + 2] & 0x3F) << 6) | (s[i + 3] & 0x3F); return 4; }
  cp = 0xFFFD; return 1;
}

std::vector<std::string> splitUtf8(std::string_view s) {
  std::vector<std::string> out;
  for (size_t i = 0; i < s.size();) {
    uint32_t cp; size_t n = decodeUtf8(s, i, cp);
    out.emplace_back(s.substr(i, n));
    i += n;
  }
  return out;
}

bool isWideCodepoint(uint32_t cp) {
  return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF) || (cp >= 0xAC00 && cp <= 0xD7A3) ||
         (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE30 && cp <= 0xFE6F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
         (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x20000 && cp <= 0x3FFFD);
}

int textWidthUnits(std::string_view s) {
  int w = 0;
  for (size_t i = 0; i < s.size();) {
    uint32_t cp; i += decodeUtf8(s, i, cp);
    w += isWideCodepoint(cp) ? 2 : 1;
  }
  return w;
}

std::string toLower(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}

std::string urlEncode(std::string_view s) {
  static const char* hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
    else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
  }
  return out;
}

static std::string envOr(const char* name, const std::string& fallback) {
  const char* v = std::getenv(name);
  return (v && *v) ? std::string(v) : fallback;
}
std::string homeDir() { return envOr("HOME", "/tmp"); }
std::string configDir() { return envOr("XDG_CONFIG_HOME", homeDir() + "/.config") + "/godfield-native"; }
std::string dataDir() { return envOr("XDG_DATA_HOME", homeDir() + "/.local/share") + "/godfield-native"; }
std::string cacheDir() { return envOr("XDG_CACHE_HOME", homeDir() + "/.cache") + "/godfield-native"; }

bool ensureDir(const std::string& path) {
  std::error_code ec;
  std::filesystem::create_directories(path, ec);
  return !ec;
}

std::string readFile(const std::string& path, bool* ok) {
  std::ifstream f(path, std::ios::binary);
  if (!f) { if (ok) *ok = false; return {}; }
  std::ostringstream ss; ss << f.rdbuf();
  if (ok) *ok = true;
  return ss.str();
}
bool writeFile(const std::string& path, std::string_view data) {
  std::filesystem::path p(path);
  if (p.has_parent_path()) ensureDir(p.parent_path().string());
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f.write(data.data(), (std::streamsize)data.size());
  return (bool)f;
}
std::string pathJoin(const std::string& a, const std::string& b) {
  if (a.empty()) return b;
  if (b.empty()) return a;
  if (a.back() == '/') return a + b;
  return a + "/" + b;
}

} // namespace gf
