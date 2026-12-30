#pragma once
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace gf {

// One mod's interface payload as the server bundles it into its web client
// (see Dogfield's server/client-bundle.ts): the mod folder's style.css as a
// string, and whether it has client.tsx code. Custom servers stream this in
// /main.js next to /mods.json; the native client reads the styles from there
// instead of hard-coding each known mod.
struct ModStyleSource {
    std::string id;
    std::string css;
    bool hasClient = false; // client.tsx present in the server's bundle
};

// Extracts the {id, client, style} entries the server's bundle build embeds
// for every mod with an interface. Tolerant of `void 0` for either field and
// of single/double-quoted or template string literals; entries that do not
// parse are skipped.
std::vector<ModStyleSource> parseModBundle(const std::string& js);

// Resolves an attribute name (e.g. "data-layout" or "data-dark-mode-x") to
// its value on the document root, or nullopt when the attribute is absent.
using ModAttrLookup = std::function<std::optional<std::string>(const std::string& attr)>;

// Collects --custom-property declarations from rules that apply at the root
// (selectors containing :root or #app, including nested rules below them),
// in document order. Attribute conditions on the :root compound such as
// [data-layout=desktop], [data-<mod>-<setting>=value] and
// :not([data-...]) are evaluated through `attrs`; @media/@keyframes subtrees
// are skipped. Values have !important stripped.
std::vector<std::pair<std::string, std::string>> collectRootCustomProperties(const std::string& css,
                                                                                                                                                          const ModAttrLookup& attrs);

} // namespace gf
