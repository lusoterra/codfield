#include "game/modstream.h"

#include <cctype>
#include <cstdint>
#include <set>

namespace gf {

namespace {

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Reads one JS string literal (single, double or template quotes) starting at
// s[pos]. Returns false on anything the small decoder cannot handle (raw
// newline in a quoted string, ${} interpolation in a template), so callers
// can skip the entry instead of misreading it.
bool readJsString(const std::string& s, size_t pos, std::string& out, size_t& end) {
    if (pos >= s.size()) return false;
    char q = s[pos];
    if (q != '\'' && q != '"' && q != '`') return false;
    out.clear();
    size_t i = pos + 1;
    while (i < s.size()) {
        char c = s[i];
        if (c == '\\') {
            if (i + 1 >= s.size()) return false;
            char n = s[i + 1];
            switch (n) {
                case 'n': out += '\n'; i += 2; break;
                case 'r': out += '\r'; i += 2; break;
                case 't': out += '\t'; i += 2; break;
                case 'b': out += '\b'; i += 2; break;
                case 'f': out += '\f'; i += 2; break;
                case 'v': out += '\v'; i += 2; break;
                case '\n': i += 2; break; // line continuation
                case 'x': {
                    if (i + 3 >= s.size() || hexVal(s[i + 2]) < 0 || hexVal(s[i + 3]) < 0) return false;
                    out += (char)(hexVal(s[i + 2]) * 16 + hexVal(s[i + 3]));
                    i += 4;
                    break;
                }
                case 'u': {
                    uint32_t cp = 0;
                    if (i + 2 < s.size() && s[i + 2] == '{') {
                        size_t j = i + 3;
                        bool any = false;
                        while (j < s.size() && s[j] != '}') {
                            int h = hexVal(s[j]);
                            if (h < 0) return false;
                            cp = cp * 16 + (uint32_t)h;
                            any = true;
                            j++;
                        }
                        if (!any || j >= s.size()) return false;
                        i = j + 1;
                    } else {
                        if (i + 5 >= s.size()) return false;
                        for (int k = 0; k < 4; k++) {
                            int h = hexVal(s[i + 2 + k]);
                            if (h < 0) return false;
                            cp = cp * 16 + (uint32_t)h;
                        }
                        i += 6;
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: out += n; i += 2; break; // \' \" \\ \` \/ etc.
            }
            continue;
        }
        if (c == q) {
            end = i + 1;
            return true;
        }
        if (q == '`' && c == '$' && i + 1 < s.size() && s[i + 1] == '{') return false;
        if (q != '`' && (c == '\n' || c == '\r')) return false;
        out += c;
        i++;
    }
    return false;
}

std::string trimStr(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n\f");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n\f");
    return s.substr(b, e - b + 1);
}

size_t skipWs(const std::string& s, size_t i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    return i;
}

bool startsWithAt(const std::string& s, size_t i, const char* lit) {
    size_t n = std::string(lit).size();
    return i + n <= s.size() && s.compare(i, n, lit) == 0;
}

} // namespace

std::vector<ModStyleSource> parseModBundle(const std::string& js) {
    std::vector<ModStyleSource> out;
    std::set<std::string> seen;
    size_t search = 0;
    while (true) {
        size_t at = js.find("id:", search);
        if (at == std::string::npos) break;
        search = at + 3;
        // Entries look like: { id: "<id>", client: <expr>, style: <string> }.
        // Require the client: key right after the id so unrelated {id: ...}
        // objects in the bundle are not mistaken for mod entries.
        size_t p = skipWs(js, at + 3);
        std::string id;
        size_t end = 0;
        if (!readJsString(js, p, id, end) || id.empty()) continue;
        p = skipWs(js, end);
        if (p >= js.size() || js[p] != ',') continue;
        p = skipWs(js, p + 1);
        if (!startsWithAt(js, p, "client:")) continue;
        p = skipWs(js, p + 7);
        // Client expression: identifier / void 0 / undefined, up to the comma.
        size_t exprStart = p;
        int depth = 0;
        while (p < js.size()) {
            char c = js[p];
            if (c == '\'' || c == '"' || c == '`') {
                std::string tmp;
                size_t e2 = 0;
                if (!readJsString(js, p, tmp, e2)) break;
                p = e2;
                continue;
            }
            if (c == '{' || c == '[' || c == '(') depth++;
            else if (c == '}' || c == ']' || c == ')') {
                if (depth == 0) break;
                depth--;
            } else if (c == ',' && depth == 0) break;
            p++;
        }
        std::string expr = trimStr(js.substr(exprStart, p - exprStart));
        ModStyleSource mod;
        mod.id = id;
        mod.hasClient = !expr.empty() && expr != "void 0" && expr != "undefined";
        p = skipWs(js, p);
        if (p < js.size() && js[p] == ',') {
            p = skipWs(js, p + 1);
            if (startsWithAt(js, p, "style:")) {
                p = skipWs(js, p + 6);
                if (startsWithAt(js, p, "void 0") || startsWithAt(js, p, "undefined")) {
                    mod.css.clear();
                } else {
                    std::string css;
                    size_t e2 = 0;
                    if (readJsString(js, p, css, e2)) mod.css = css;
                }
            }
        }
        if (seen.insert(id).second) out.push_back(mod);
    }
    return out;
}

namespace {

std::string stripCssComments(const std::string& css) {
    std::string out;
    out.reserve(css.size());
    size_t i = 0;
    char quote = 0;
    while (i < css.size()) {
        char c = css[i];
        if (quote) {
            out += c;
            if (c == '\\' && i + 1 < css.size()) {
                out += css[i + 1];
                i += 2;
                continue;
            }
            if (c == quote) quote = 0;
            i++;
            continue;
        }
        if (c == '\'' || c == '"') {
            quote = c;
            out += c;
            i++;
            continue;
        }
        if (c == '/' && i + 1 < css.size() && css[i + 1] == '*') {
            size_t e = css.find("*/", i + 2);
            i = e == std::string::npos ? css.size() : e + 2;
            out += ' ';
            continue;
        }
        out += c;
        i++;
    }
    return out;
}

struct CssItem {
    bool isRule = false;
    std::string prelude; // selector/at-rule for rules, raw declaration otherwise
    std::vector<CssItem> children;
};

// Parses a CSS block (the top level or one { ... } body) into items.
std::vector<CssItem> parseCssBlock(const std::string& s, size_t& pos) {
    std::vector<CssItem> items;
    while (true) {
        pos = skipWs(s, pos);
        if (pos >= s.size()) return items;
        if (s[pos] == '}') {
            pos++;
            return items;
        }
        size_t start = pos;
        int paren = 0, bracket = 0;
        char quote = 0;
        char terminator = 0;
        while (pos < s.size()) {
            char c = s[pos];
            if (quote) {
                if (c == '\\') pos++;
                else if (c == quote) quote = 0;
                pos++;
                continue;
            }
            if (c == '\'' || c == '"') {
                quote = c;
                pos++;
                continue;
            }
            if (c == '(') paren++;
            else if (c == ')') paren = std::max(0, paren - 1);
            else if (c == '[') bracket++;
            else if (c == ']') bracket = std::max(0, bracket - 1);
            else if (paren == 0 && bracket == 0 && (c == '{' || c == ';' || c == '}')) {
                terminator = c;
                break;
            }
            pos++;
        }
        std::string prelude = trimStr(s.substr(start, pos - start));
        if (terminator == '{') {
            pos++;
            CssItem item;
            item.isRule = true;
            item.prelude = prelude;
            item.children = parseCssBlock(s, pos);
            items.push_back(item);
        } else {
            if (!prelude.empty()) {
                CssItem item;
                item.isRule = false;
                item.prelude = prelude;
                items.push_back(item);
            }
            if (terminator == ';') pos++;
            else if (terminator == '}') {
                pos++;
                return items;
            } else {
                return items; // EOF
            }
        }
    }
}

std::vector<std::string> splitTopLevel(const std::string& s, char sep) {
    std::vector<std::string> out;
    int paren = 0, bracket = 0;
    char quote = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (quote) {
            if (c == '\\') i++;
            else if (c == quote) quote = 0;
            continue;
        }
        if (c == '\'' || c == '"') quote = c;
        else if (c == '(') paren++;
        else if (c == ')') paren = std::max(0, paren - 1);
        else if (c == '[') bracket++;
        else if (c == ']') bracket = std::max(0, bracket - 1);
        else if (c == sep && paren == 0 && bracket == 0) {
            out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    out.push_back(s.substr(start));
    return out;
}

struct AttrCond {
    std::string name;
    std::optional<std::string> value; // nullopt = presence only
    bool negated = false;
};

std::string stripQuotes(const std::string& v) {
    std::string t = trimStr(v);
    if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\'')))
        return t.substr(1, t.size() - 2);
    return t;
}

std::vector<AttrCond> attrCondsOf(const std::string& compound) {
    std::vector<AttrCond> out;
    auto parseBracket = [&](size_t open, bool negated) {
        size_t close = compound.find(']', open);
        if (close == std::string::npos) return;
        std::string inside = compound.substr(open + 1, close - open - 1);
        // Attribute selectors here are [name] or [name=value] (also ~=, |=...:
        // keep only plain '=' semantics; others are treated as presence).
        AttrCond cond;
        cond.negated = negated;
        size_t eq = inside.find('=');
        if (eq != std::string::npos) {
            cond.name = trimStr(inside.substr(0, eq));
            while (!cond.name.empty() && (cond.name.back() == '~' || cond.name.back() == '|' || cond.name.back() == '^' ||
                                                                        cond.name.back() == '$' || cond.name.back() == '*'))
                cond.name.pop_back();
            cond.name = trimStr(cond.name);
            cond.value = stripQuotes(inside.substr(eq + 1));
        } else {
            cond.name = trimStr(inside);
        }
        if (!cond.name.empty()) out.push_back(cond);
    };
    size_t i = 0;
    while (i < compound.size()) {
        if (compound.compare(i, 5, ":not(") == 0) {
            size_t open = compound.find('[', i + 5);
            if (open != std::string::npos) parseBracket(open, true);
            i += 5;
            continue;
        }
        if (compound[i] == '[') parseBracket(i, false);
        i++;
    }
    return out;
}

bool evalConds(const std::vector<AttrCond>& conds, const ModAttrLookup& attrs) {
    for (auto& c : conds) {
        std::optional<std::string> v = attrs(c.name);
        bool ok = c.value ? (v.has_value() && *v == *c.value) : v.has_value();
        if (c.negated) ok = !ok;
        if (!ok) return false;
    }
    return true;
}

// The :root (or leading #app) compound of one selector alternative, used for
// attribute conditions. Empty when the alternative is not root-anchored.
std::string rootCompoundOf(const std::string& altRaw) {
    std::string alt = trimStr(altRaw);
    size_t at = alt.find(":root");
    std::string anchor;
    if (at != std::string::npos) anchor = alt.substr(at);
    else if (alt.rfind("#app", 0) == 0) anchor = alt;
    else return "";
    size_t end = anchor.size();
    int paren = 0, bracket = 0;
    for (size_t i = 0; i < anchor.size(); i++) {
        char c = anchor[i];
        if (c == '(') paren++;
        else if (c == ')') paren = std::max(0, paren - 1);
        else if (c == '[') bracket++;
        else if (c == ']') bracket = std::max(0, bracket - 1);
        else if (paren == 0 && bracket == 0 && (c == ' ' || c == '\t' || c == '>' || c == '+' || c == '~' || c == ',')) {
            end = i;
            break;
        }
    }
    return anchor.substr(0, end);
}

void collectCss(const std::vector<CssItem>& items, bool rooted, bool condOk, const ModAttrLookup& attrs,
                                std::vector<std::pair<std::string, std::string>>& out) {
    for (auto& item : items) {
        if (!item.isRule) {
            if (!rooted || !condOk) continue;
            size_t colon = item.prelude.find(':');
            if (colon == std::string::npos) continue;
            std::string prop = trimStr(item.prelude.substr(0, colon));
            if (prop.size() < 2 || prop[0] != '-' || prop[1] != '-') continue;
            std::string value = trimStr(item.prelude.substr(colon + 1));
            const std::string imp = "!important";
            if (value.size() >= imp.size()) {
                std::string tail = value.substr(value.size() - imp.size());
                for (auto& c : tail) c = (char)std::tolower((unsigned char)c);
                if (tail == imp) value = trimStr(value.substr(0, value.size() - imp.size()));
            }
            out.emplace_back(prop, value);
            continue;
        }
        std::string sel = trimStr(item.prelude);
        if (!sel.empty() && sel[0] == '@') continue; // @media/@keyframes/@font-face: not evaluated
        // This rule's own root anchoring: a :root/#app alternative whose
        // attribute conditions pass. Nested & rules simply inherit their
        // parent's rootedness and conditions.
        bool localRooted = false;
        bool localOk = false;
        for (auto& alt : splitTopLevel(sel, ',')) {
            std::string compound = rootCompoundOf(alt);
            if (compound.empty()) continue;
            localRooted = true;
            if (evalConds(attrCondsOf(compound), attrs)) localOk = true;
        }
        bool childRooted = rooted || localRooted;
        bool childOk = rooted ? condOk : localOk;
        collectCss(item.children, childRooted, childOk, attrs, out);
    }
}

} // namespace

std::vector<std::pair<std::string, std::string>> collectRootCustomProperties(const std::string& css,
                                                                                                                                                          const ModAttrLookup& attrs) {
    std::vector<std::pair<std::string, std::string>> out;
    if (css.empty()) return out;
    std::string clean = stripCssComments(css);
    size_t pos = 0;
    auto items = parseCssBlock(clean, pos);
    collectCss(items, false, true, attrs, out);
    return out;
}

std::string extractClientSegment(const std::string& js, const std::string& modId) {
    // Module comments are exactly two-space indented `// <path>` lines.
    auto isModuleCommentAt = [&](size_t lineStart, std::string* pathOut) {
        if (lineStart + 4 > js.size() || js.compare(lineStart, 4, "  //") != 0) return false;
        size_t eol = js.find('\n', lineStart);
        std::string line = trimStr(js.substr(lineStart + 4, eol == std::string::npos ? std::string::npos : eol - lineStart - 4));
        if (line.find(' ') != std::string::npos) return false; // paths have no spaces
        if (line.find('/') == std::string::npos || line.find('.') == std::string::npos) return false;
        if (pathOut) *pathOut = line;
        return true;
    };
    size_t start = std::string::npos;
    for (const std::string& prefix : {std::string("// mods/"), std::string("// mods/_default/")}) {
        std::string needle = prefix + modId + "/client.";
        size_t at = js.find(needle);
        if (at == std::string::npos) continue;
        size_t lineStart = js.rfind('\n', at);
        lineStart = lineStart == std::string::npos ? 0 : lineStart + 1;
        if (start == std::string::npos || lineStart < start) start = lineStart;
    }
    if (start == std::string::npos) return "";
    size_t end = js.size();
    size_t pos = js.find('\n', start);
    while (pos != std::string::npos && pos + 1 < js.size()) {
        if (isModuleCommentAt(pos + 1, nullptr)) {
            end = pos + 1;
            break;
        }
        pos = js.find('\n', pos + 1);
    }
    return js.substr(start, end - start);
}

std::string extractModSegments(const std::string& js, const std::string& modId) {
    // Collect every module segment whose path is under mods/<id>/ or
    // mods/_default/<id>/, in bundle order, and concatenate them: the
    // bundle itself is one scope, so helpers from sibling files resolve
    // exactly as they did there.
    std::string out;
    size_t pos = 0;
    while (true) {
        size_t at = js.find("\n  // mods/", pos);
        if (at == std::string::npos) break;
        size_t lineStart = at + 1;
        size_t eol = js.find('\n', lineStart);
        std::string line = trimStr(js.substr(lineStart + 4, eol == std::string::npos ? std::string::npos : eol - lineStart - 4));
        std::string prefixA = "mods/" + modId + "/";
        std::string prefixB = "mods/_default/" + modId + "/";
        if (line.rfind(prefixA, 0) == 0 || line.rfind(prefixB, 0) == 0) {
            size_t end = js.size();
            size_t scan = eol == std::string::npos ? js.size() : eol + 1;
            while (scan < js.size()) {
                size_t nl = js.find('\n', scan);
                if (nl == std::string::npos || nl + 1 >= js.size()) break;
                // Next module comment: two-space indent, path-like line.
                if (js.compare(nl + 1, 4, "  //") == 0) {
                    size_t e2 = js.find('\n', nl + 1);
                    std::string l2 = trimStr(js.substr(nl + 5, e2 == std::string::npos ? std::string::npos : e2 - nl - 5));
                    if (l2.find(' ') == std::string::npos && l2.find('/') != std::string::npos && l2.find('.') != std::string::npos) {
                        end = nl + 1;
                        break;
                    }
                }
                scan = nl + 1;
            }
            out += js.substr(lineStart, end - lineStart);
            out += "\n";
            pos = end > 0 ? end - 1 : end; // keep the newline so the next comment matches
        } else {
            pos = lineStart + 4;
        }
    }
    return out;
}

std::string clientExportVar(const std::string& segment) {
    std::string found;
    size_t pos = 0;
    while (true) {
        size_t at = segment.find("var client_default", pos);
        if (at == std::string::npos) break;
        size_t i = at + 4;
        size_t nameStart = i;
        while (i < segment.size() && (std::isalnum((unsigned char)segment[i]) || segment[i] == '_' || segment[i] == '$')) i++;
        std::string name = segment.substr(nameStart, i - nameStart);
        size_t j = skipWs(segment, i);
        if (j < segment.size() && segment[j] == '=') {
            j = skipWs(segment, j + 1);
            // Skip a PURE annotation if present.
            if (segment.compare(j, 13, "/* @__PURE__ */") == 0) j = skipWs(segment, j + 13);
            if (j < segment.size() && segment[j] == '{') found = name;
        }
        pos = at + 4;
    }
    return found;
}

} // namespace gf
