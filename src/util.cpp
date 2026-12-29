#include "util.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>
#include <fcntl.h>
#include <unistd.h>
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
  auto clamp01 = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
  if (s[0] == '#') {
    std::string_view h = s.substr(1);
    // Expand #RGB / #RGBA to #RRGGBB / #RRGGBBAA; validate every nibble.
    std::string x;
    if (h.size() == 3 || h.size() == 4) {
      for (char c : h) { if (hexVal(c) < 0) return std::nullopt; x += c; x += c; }
    } else if (h.size() == 6 || h.size() == 8) {
      for (char c : h) if (hexVal(c) < 0) return std::nullopt;
      x = std::string(h);
    } else return std::nullopt;
    auto pair = [&](size_t i) { return (hexVal(x[i]) * 16 + hexVal(x[i + 1])) / 255.f; };
    float a = x.size() == 8 ? pair(6) : 1.0f;
    return Color(pair(0), pair(2), pair(4), a);
  }
  if (s == "white") return Color(1, 1, 1, 1);
  if (s == "black") return Color(0, 0, 0, 1);
  if (s == "transparent") return Color(0, 0, 0, 0);
  if (s.rfind("rgb(", 0) == 0 || s.rfind("rgba(", 0) == 0) {
    // CSS rgb()/rgba(): channels are numbers (0-255) or percentages, alpha is
    // a number (0-1) or percentage. Anything unparsable is rejected outright.
    std::vector<std::string> toks;
    std::string cur;
    for (size_t i = s.find('(') + 1; i < s.size(); i++) {
      char c = s[i];
      if (c == ',' || c == ')' || c == ' ' || c == '/' || c == '\t') {
        if (!cur.empty()) { toks.push_back(cur); cur.clear(); }
        if (c == ')') break;
      } else cur += c;
    }
    if (toks.size() < 3 || toks.size() > 4) return std::nullopt;
    auto num = [](const std::string& t0, bool& pct, float& v) -> bool {
      std::string t = t0;
      pct = !t.empty() && t.back() == '%';
      if (pct) t.pop_back();
      try {
        size_t used = 0;
        v = std::stof(t, &used);
        if (used != t.size()) return false;
      } catch (...) { return false; }
      return std::isfinite(v);
    };
    float out[4] = {0, 0, 0, 1};
    for (int i = 0; i < 3; i++) {
      bool pct; float v;
      if (!num(toks[i], pct, v)) return std::nullopt;
      out[i] = clamp01(pct ? v / 100.0f : v / 255.0f);
    }
    if (toks.size() == 4) {
      bool pct; float v;
      if (!num(toks[3], pct, v)) return std::nullopt;
      out[3] = clamp01(pct ? v / 100.0f : v);
    }
    return Color(out[0], out[1], out[2], out[3]);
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
  // Trim ASCII whitespace plus the multi-byte spaces U+00A0 (C2 A0) and
  // U+3000 (E3 80 80). Matching single bytes here would corrupt UTF-8:
  // 0xE3/E3-anything is the lead byte of whole CJK blocks.
  size_t a = 0, b = s.size();
  auto isAsciiSpace = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
  while (a < b) {
    if (isAsciiSpace((unsigned char)s[a])) { a++; continue; }
    if (b - a >= 3 && (unsigned char)s[a] == 0xE3 && (unsigned char)s[a + 1] == 0x80 && (unsigned char)s[a + 2] == 0x80) { a += 3; continue; }
    if (b - a >= 2 && (unsigned char)s[a] == 0xC2 && (unsigned char)s[a + 1] == 0xA0) { a += 2; continue; }
    break;
  }
  while (b > a) {
    if (isAsciiSpace((unsigned char)s[b - 1])) { b--; continue; }
    if (b - a >= 3 && (unsigned char)s[b - 3] == 0xE3 && (unsigned char)s[b - 2] == 0x80 && (unsigned char)s[b - 1] == 0x80) { b -= 3; continue; }
    if (b - a >= 2 && (unsigned char)s[b - 2] == 0xC2 && (unsigned char)s[b - 1] == 0xA0) { b -= 2; continue; }
    break;
  }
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
  // Matches dogfield getUserNameWidth: the limit counts UTF-16 code units,
  // each worth 2 columns unless ASCII. Astral characters are two units (4).
  int w = 0;
  for (size_t i = 0; i < s.size();) {
    uint32_t cp; i += decodeUtf8(s, i, cp);
    w += cp <= 0x7F ? 1 : (cp <= 0xFFFF ? 2 : 4);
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
bool writeFile(const std::string& path, std::string_view data, int mode) {
  // Write to a temp file in the same directory, then rename over the target.
  // A crash or kill mid-write can never leave a truncated config/identity
  // file behind, and `mode` applies before the file becomes visible.
  std::filesystem::path p(path);
  if (p.has_parent_path()) ensureDir(p.parent_path().string());
  std::string tmp = path + ".tmp";
  int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode >= 0 ? (mode_t)mode : 0666);
  if (fd < 0) return false;
  if (mode >= 0) ::fchmod(fd, (mode_t)mode);
  size_t off = 0;
  bool ok = true;
  while (off < data.size()) {
    ssize_t n = ::write(fd, data.data() + off, data.size() - off);
    if (n <= 0) { ok = false; break; }
    off += (size_t)n;
  }
  if (ok && ::fsync(fd) != 0) ok = false;
  if (::close(fd) != 0) ok = false;
  if (!ok) { ::unlink(tmp.c_str()); return false; }
  std::error_code ec;
  std::filesystem::rename(tmp, path, ec);
  if (ec) { ::unlink(tmp.c_str()); return false; }
  return true;
}
std::string pathJoin(const std::string& a, const std::string& b) {
  if (a.empty()) return b;
  if (b.empty()) return a;
  if (a.back() == '/') return a + b;
  return a + "/" + b;
}

} // namespace gf
