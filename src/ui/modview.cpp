#include "ui/modview.h"

#include "app/app.h"
#include "ui/theme.h"

namespace gf {
namespace {

std::string subtreeText(const ModVNode& node) {
    if (node.type == "#text") return node.text;
    std::string out;
    for (auto& c : node.children) {
        std::string t = subtreeText(c);
        if (!t.empty() && !out.empty() && out.back() != ' ' && t.front() != ' ') out += ' ';
        out += t;
    }
    return out;
}

float drawTextBlock(App& app, const std::string& text, float x, float y, float w, float size, bool bold, Color color) {
    if (text.empty()) return 0;
    float lh = size * 1.4f;
    return app.p.text(text, x, y, size, bold, color, lh, Align::Left, w, false, true);
}

float stackChildren(App& app, const ModVNode& node, float x, float y, float w, float fontSize) {
    float cy = y;
    for (auto& c : node.children) {
        cy += drawModVNode(app, c, x, cy, w, fontSize);
        cy += 6;
    }
    return cy - y;
}

bool isDisabled(const ModVNode& node) {
    auto it = node.props.find("disabled");
    return it != node.props.end() && it->second == "true";
}

float drawButton(App& app, const ModVNode& node, float x, float y, float w, float fontSize, bool barButton) {
    float h = barButton ? 40.0f : 54.0f;
    float size = barButton ? 20.0f : 24.0f;
    bool disabled = isDisabled(node);
    Rect r{x, y, w, h};
    if (barButton) {
        app.p.rect(r.x, r.y, r.w, r.h, theme::barFace, 5);
    } else if (node.type == "RoomButton") {
        app.p.rect(r.x, r.y, r.w, r.h, disabled ? theme::neutral : theme::mint, 10, 2, theme::brand);
    } else {
        app.p.rect(r.x, r.y, r.w, r.h, disabled ? theme::gray : theme::brandBlue, 10);
    }
    std::string label = subtreeText(node);
    if (!label.empty()) {
        Color fg = disabled ? theme::gray : (node.type == "RoomButton" ? theme::brand : theme::mint);
        if (barButton) fg = theme::barText;
        app.p.text(label, r.x + 8, r.y, size, true, fg, h, Align::Center, r.w - 16, true);
    } else {
        // Icon-only buttons: draw any image children centered.
        for (auto& c : node.children) {
            if (c.type == "img") {
                auto it = c.props.find("src");
                if (it != c.props.end()) {
                    Texture t = app.images.asset(it->second);
                    float s = h - 16;
                    app.p.image(t, r.x + (r.w - s) * 0.5f, r.y + (r.h - s) * 0.5f, s, s);
                }
            }
        }
    }
    if (!disabled && node.actionId >= 0 && app.modRuntime && app.clicked(r)) app.modRuntime->invokeAction(node.actionId);
    return h;
}

} // namespace

float drawModVNode(App& app, const ModVNode& node, float x, float y, float w, float fontSize) {
    const std::string& type = node.type;
    if (type.empty()) return 0;
    if (type == "#text") return drawTextBlock(app, node.text, x, y, w, fontSize, false, theme::text);
    if (type == "Button" || type == "RoomButton") return drawButton(app, node, x, y, w, fontSize, false);
    if (type == "BarButton") return drawButton(app, node, x, y, w, fontSize, true);
    if (type == "img") {
        auto it = node.props.find("src");
        float h = w * 0.75f;
        auto hit = node.props.find("height");
        if (hit != node.props.end()) {
            char* end = nullptr;
            float v = strtof(hit->second.c_str(), &end);
            if (end != hit->second.c_str() && v > 0) h = v;
        }
        if (it != node.props.end()) {
            Texture t = app.images.asset(it->second);
            if (t != kNoTexture) app.p.image(t, x, y, w, h);
            else app.p.rect(x, y, w, h, theme::neutral, 8);
        }
        return h;
    }
    if (type == "input" || type == "select" || type == "textarea") {
        float h = type == "textarea" ? 90.0f : 44.0f;
        app.p.rect(x, y, w, h, theme::input, 6, 2, theme::olive);
        auto it = node.props.find("value");
        std::string shown = it != node.props.end() ? it->second : "";
        if (shown.empty()) {
            auto pit = node.props.find("placeholder");
            shown = pit != node.props.end() ? pit->second : "";
        }
        if (!shown.empty()) app.p.text(shown, x + 10, y, 22, false, theme::brand, h, Align::Left, w - 20, true);
        return h;
    }
    if (type == "hr") {
        app.p.rect(x, y + 4, w, 3, theme::olive);
        return 14;
    }
    if (type == "br") return fontSize * 0.6f;
    if (type == "h1" || type == "h2" || type == "h3" || type == "h4" || type == "h5" || type == "h6") {
        float size = type == "h1" ? 44 : type == "h2" ? 36 : type == "h3" ? 30 : type == "h4" ? 26 : 24;
        Color color = (type == "h1" || type == "h2") ? theme::brand : theme::text;
        return drawTextBlock(app, subtreeText(node), x, y, w, size, true, color) + 6;
    }
    if (type == "p" || type == "b" || type == "strong") {
        return drawTextBlock(app, subtreeText(node), x, y, w, fontSize, type != "p", theme::text) + 4;
    }
    if (type == "small") {
        return drawTextBlock(app, subtreeText(node), x, y, w, fontSize * 0.8f, false, theme::gray) + 2;
    }
    if (type == "span" || type == "a" || type == "Fit" || type == "i" || type == "em" || type == "u") {
        return drawTextBlock(app, subtreeText(node), x, y, w, fontSize, false, theme::text);
    }
    if (type == "TextForm") {
        // A labelled text input in the web API; draw its descendants stacked.
        return stackChildren(app, node, x, y, w, fontSize);
    }
    // Containers and unknown components: stack the children.
    return stackChildren(app, node, x, y, w, fontSize);
}

} // namespace gf
