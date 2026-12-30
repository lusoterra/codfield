#include "ui/modview.h"

#include <algorithm>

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


struct LayoutInfo {
    bool row = false;
    bool wrap = false;
    int gridCols = 0;
    float gap = 6;
};

// Layout hints from the node's style prop (serialized by the expander) and
// class names, covering the flex/grid patterns streamed mods use.
LayoutInfo layoutOf(const ModVNode& node) {
    LayoutInfo info;
    auto sit = node.props.find("style__json");
    if (sit != node.props.end()) {
        try {
            ojson st = ojson::parse(sit->second);
            std::string display = st.value("display", std::string());
            if (display == "flex") info.row = st.value("flexDirection", std::string("row")) != "column";
            if (st.value("flexWrap", std::string()) == "wrap") info.wrap = true;
            if (display == "grid") {
                std::string cols = st.value("gridTemplateColumns", std::string());
                if (cols.rfind("repeat(", 0) == 0) {
                    int n = atoi(cols.substr(7).c_str());
                    info.gridCols = n > 0 ? n : 4;
                } else if (!cols.empty()) {
                    int n = 0;
                    bool inTok = false;
                    for (char c : cols) {
                        if (c == ' ' || c == '\t') inTok = false;
                        else if (!inTok) { n++; inTok = true; }
                    }
                    info.gridCols = std::max(1, n);
                } else {
                    info.gridCols = 4;
                }
            }
            if (st.contains("gap")) {
                if (st["gap"].is_number()) info.gap = (float)st["gap"].get<double>();
                else if (st["gap"].is_string()) info.gap = std::max(0.0f, strtof(st["gap"].get<std::string>().c_str(), nullptr));
            }
            if (info.row || info.gridCols > 0) return info;
        } catch (...) {
        }
    }
    auto cit = node.props.find("class");
    if (cit != node.props.end()) {
        std::string cls = cit->second;
        size_t i = 0;
        while (i <= cls.size()) {
            size_t j = cls.find(' ', i);
            std::string tok = cls.substr(i, j == std::string::npos ? std::string::npos : j - i);
            if (tok.find("grid") != std::string::npos) info.gridCols = 4;
            else if (tok.find("hand") != std::string::npos || tok.find("category") != std::string::npos) {
                info.row = true;
                info.wrap = true;
            } else if (tok.find("row") != std::string::npos || tok.find("round") != std::string::npos || tok == "picker-top" ||
                       tok.find("controls") != std::string::npos || tok.find("actions") != std::string::npos)
                info.row = true;
            if (j == std::string::npos) break;
            i = j + 1;
        }
    }
    return info;
}

float preferredWidth(App& app, const ModVNode& node, float fontSize);

float preferredWidth(App& app, const ModVNode& node, float fontSize) {
    const std::string& t = node.type;
    if (t == "#text") return app.p.measure(node.text, fontSize, false);
    if (t == "img") {
        auto it = node.props.find("width");
        if (it != node.props.end()) {
            float v = strtof(it->second.c_str(), nullptr);
            if (v > 0) return v;
        }
        return 72;
    }
    if (t == "Button" || t == "RoomButton" || t == "BarButton") {
        std::string label = subtreeText(node);
        if (label.empty()) {
            auto lit = node.props.find("label");
            if (lit != node.props.end()) label = lit->second;
        }
        float tw = label.empty() ? 0 : app.p.measure(label, fontSize, true);
        float imgW = 0;
        for (auto& c : node.children)
            if (c.type == "img") imgW += 76;
        return std::clamp(tw + 32 + imgW, 56.0f, 420.0f);
    }
    if (t == "h1" || t == "h2" || t == "h3" || t == "h4" || t == "h5" || t == "h6") {
        float size = t == "h1" ? 44 : t == "h2" ? 36 : t == "h3" ? 30 : t == "h4" ? 26 : 24;
        return app.p.measure(subtreeText(node), size, true);
    }
    if (t == "p" || t == "b" || t == "strong") return app.p.measure(subtreeText(node), fontSize, t != "p");
    if (t == "small") return app.p.measure(subtreeText(node), fontSize * 0.8f, false);
    if (t == "span" || t == "a" || t == "Fit" || t == "i" || t == "em" || t == "u")
        return app.p.measure(subtreeText(node), fontSize, false);
    if (t == "ItemBubble") return 260;
    if (t == "input" || t == "select") return 220;
    if (t == "TextForm") return 420;
    if (t.rfind("view:", 0) == 0) return 340;
    LayoutInfo lay = layoutOf(node);
    if (lay.row || lay.gridCols > 0) {
        float sum = 0;
        for (auto& c : node.children) sum += preferredWidth(app, c, fontSize) + lay.gap;
        return std::min(900.0f, sum);
    }
    float m = 0;
    for (auto& c : node.children) m = std::max(m, preferredWidth(app, c, fontSize));
    return m;
}

float layoutChildren(App& app, const ModVNode& node, float x, float y, float w, float fontSize) {
    LayoutInfo lay = layoutOf(node);
    if (lay.gridCols > 0 && !node.children.empty()) {
        float gap = lay.gap;
        float cellW = std::max(10.0f, (w - gap * (lay.gridCols - 1)) / lay.gridCols);
        float cy = y;
        size_t i = 0;
        while (i < node.children.size()) {
            float rowH = 0;
            float cx = x;
            for (int c = 0; c < lay.gridCols && i < node.children.size(); c++, i++) {
                rowH = std::max(rowH, drawModVNode(app, node.children[i], cx, cy, cellW, fontSize));
                cx += cellW + gap;
            }
            cy += rowH + gap;
        }
        return cy - y - gap;
    }
    if (lay.row && !node.children.empty()) {
        float gap = lay.gap;
        std::vector<float> widths;
        float sum = 0;
        for (auto& c : node.children) {
            float pw = preferredWidth(app, c, fontSize);
            widths.push_back(pw);
            sum += pw;
        }
        if (!lay.wrap) {
            float total = sum + gap * (float)(widths.size() - 1);
            if (total > w && sum > 0) {
                float avail = std::max(10.0f, w - gap * (float)(widths.size() - 1));
                for (auto& pw : widths) pw = std::max(28.0f, pw * avail / sum);
            }
            float cx = x;
            float mh = 0;
            for (size_t i = 0; i < widths.size(); i++) {
                mh = std::max(mh, drawModVNode(app, node.children[i], cx, y, widths[i], fontSize));
                cx += widths[i] + gap;
            }
            return mh;
        }
        float cy = y, cx = x, lineH = 0;
        for (size_t i = 0; i < widths.size(); i++) {
            float pw = std::min(widths[i], w);
            if (cx > x && cx + pw > x + w) {
                cy += lineH + gap;
                cx = x;
                lineH = 0;
            }
            lineH = std::max(lineH, drawModVNode(app, node.children[i], cx, cy, pw, fontSize));
            cx += pw + gap;
        }
        return (cy - y) + lineH;
    }
    float cy = y;
    for (auto& c : node.children) {
        cy += drawModVNode(app, c, x, cy, w, fontSize);
        cy += 6;
    }
    return cy - y;
}

float stackChildren(App& app, const ModVNode& node, float x, float y, float w, float fontSize) {
    return layoutChildren(app, node, x, y, w, fontSize);
}

bool isDisabled(const ModVNode& node) {
    auto it = node.props.find("disabled");
    return it != node.props.end() && it->second == "true";
}

float drawButton(App& app, const ModVNode& node, float x, float y, float w, float fontSize, bool barButton) {
    float h = barButton ? 30.0f : 54.0f;
    float size = barButton ? 18.0f : 24.0f;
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
    if (label.empty()) {
        auto lit = node.props.find("label");
        if (lit != node.props.end()) label = lit->second;
    }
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
    if (!disabled && !app.dialogJustOpened && node.actionId >= 0 && app.modRuntime && app.clicked(r)) app.modRuntime->invokeAction(node.actionId);
    return h;
}

} // namespace

float drawModVNode(App& app, const ModVNode& node, float x, float y, float w, float fontSize) {
    const std::string& type = node.type;
    if (type.empty()) return 0;
    if (type == "#text") return drawTextBlock(app, node.text, x, y, w, fontSize, false, theme::text);
    if (type == "Button" || type == "RoomButton") return drawButton(app, node, x, y, w, fontSize, false);
    if (type == "BarButton") return drawButton(app, node, x, y, w, fontSize, true);
    if (type == "ItemBubble") {
        float h = 110;
        app.p.rect(x, y, w, h, theme::cream, 10, 2, theme::brand);
        std::string name;
        std::string imgPath;
        auto it = node.props.find("item__json");
        if (it != node.props.end()) {
            try {
                ojson item = ojson::parse(it->second);
                if (item.contains("name") && item["name"].is_string()) name = item["name"].get<std::string>();
                if (item.contains("imagePath") && item["imagePath"].is_string())
                    imgPath = item["imagePath"].get<std::string>();
                else if (item.contains("modelId") && item["modelId"].is_number_integer()) {
                    int mid = (int)item["modelId"].get<long long>();
                    if (mid > 0) imgPath = app.data.itemImagePath(app.data.card(mid));
                } else if (item.contains("id") && item["id"].is_number_integer()) {
                    int mid = (int)item["id"].get<long long>();
                    if (mid > 0) imgPath = app.data.itemImagePath(app.data.card(mid));
                }
            } catch (...) {
            }
        }
        if (!imgPath.empty()) {
            Texture t = app.images.asset(imgPath);
            if (t != kNoTexture) app.p.image(t, x + 10, y + 10, 90, 90);
        }
        if (!name.empty()) app.p.text(name, x + 112, y + 30, 26, true, theme::brand, 40, Align::Left, w - 124, true);
        return h;
    }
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
        // The web TextForm component: caption + controlled input + submit
        // button from props. The buffer is two-way bound to the JS signal
        // through the onInput handler.
        float cy = y;
        auto captionIt = node.props.find("caption");
        if (captionIt != node.props.end() && !captionIt->second.empty())
            cy += drawTextBlock(app, captionIt->second, x, cy, w, 24, true, theme::brand) + 8;
        std::string propVal;
        auto vit = node.props.find("value");
        if (vit != node.props.end()) propVal = vit->second;
        if (propVal != app.modFormProp) {
            if (app.modFormBuffer == app.modFormSent) app.modFormBuffer = propVal;
            app.modFormProp = propVal;
        }
        size_t maxLen = 64;
        auto mit = node.props.find("maxLength");
        if (mit != node.props.end()) {
            int v = atoi(mit->second.c_str());
            if (v > 0) maxLen = (size_t)v;
        }
        Rect inputRect{x, cy, w, 48};
        textField(app, "mod.textform", inputRect, app.modFormBuffer, maxLen, 22, theme::input, theme::olive, false, false, "");
        cy += 48 + 10;
        auto onInputIt = node.props.find("onInput__action");
        if (onInputIt != node.props.end() && app.modFormBuffer != app.modFormSent) {
            if (app.modRuntime) app.modRuntime->invokeInput(atoi(onInputIt->second.c_str()), app.modFormBuffer);
            app.modFormSent = app.modFormBuffer;
        }
        auto submitIt = node.props.find("submit__action");
        int submitId = submitIt != node.props.end() ? atoi(submitIt->second.c_str()) : node.actionId;
        auto actionIt = node.props.find("action");
        std::string submitLabel = actionIt != node.props.end() ? actionIt->second : "";
        bool busy = node.props.count("busy") && node.props.at("busy") == "true";
        if (!submitLabel.empty()) {
            Rect btn{x, cy, w, 52};
            app.p.rect(btn.x, btn.y, btn.w, btn.h, busy ? theme::gray : theme::brandBlue, 10);
            app.p.text(submitLabel, btn.x + 8, btn.y, 24, true, theme::mint, btn.h, Align::Center, btn.w - 16, true);
            drawPressOverlay(app, btn, 10);
            if (!busy && !app.dialogJustOpened && submitId >= 0 && app.modRuntime && app.clicked(btn)) app.modRuntime->invokeAction(submitId);
            cy += 52;
        }
        return cy - y;
    }
    if (type.rfind("view:", 0) == 0) {
        // Placeholder for the native component inside a wrap replacement:
        // the hook site installed a drawer that draws it for real. Any
        // children the wrap passed to Original (e.g. Bubble's appended
        // cost row) draw below the native component.
        if (app.nativeViewDrawer) {
            float h = app.nativeViewDrawer(x, y, w);
            if (!node.children.empty()) h += stackChildren(app, node, x, y + h, w, fontSize);
            return h;
        }
        return stackChildren(app, node, x, y, w, fontSize);
    }
    // Containers and unknown components: stack the children. A node with
    // an action (e.g. a clickable row div) acts as one big button.
    float h = stackChildren(app, node, x, y, w, fontSize);
    if (!app.dialogJustOpened && node.actionId >= 0 && app.modRuntime && app.clicked(Rect{x, y, w, h})) app.modRuntime->invokeAction(node.actionId);
    return h;
}

float drawModRoomButtons(App& app, float x, float y, float w) {
    if (!app.modRuntime) return 0;
    float cy = y;
    for (auto& node : app.modRuntime->renderButtons("roomButtons")) {
        cy += drawModVNode(app, node, x, cy, w, 24) + 8;
    }
    return cy - y;
}

void drawModScreen(App& app) {
    auto& p = app.p;
    p.rect(0, 30, 1080, 660, theme::cream);
    if (!app.modRuntime) return;
    float wheel = app.wheelDelta;
    app.wheelDelta = 0;
    app.pageScroll = std::clamp(app.pageScroll - wheel * 60.0f, 0.0f, std::max(0.0f, app.pageScrollMax - 620.0f));
    ModVNode node = app.modRuntime->renderScreen(app.pendingModScreenId, app.pendingModScreen, app.pendingModScreenProps);
    if (!node.type.empty()) {
        float h = drawModVNode(app, node, 60, 30 + 16 - app.pageScroll, 960, 24);
        app.pageScrollMax = h + 32;
    }
}

void App::drawDialogModContent() {
    float w = 760, h = 560;
    float x = (1080 - w) / 2, y = 30 + (660 - h) / 2;
    p.rect(x, y, w, h, theme::mint, 20, 2, theme::brand);
    std::string title = modDialogLabel;
    if (title.empty()) title = pendingModScreen;
    p.text(title, x, y + 12, 32, true, theme::brand, 44, Align::Center, w, true);
    float wheel = wheelDelta;
    wheelDelta = 0;
    pageScroll = std::clamp(pageScroll - wheel * 60.0f, 0.0f, std::max(0.0f, pageScrollMax - (h - 160)));
    if (modRuntime) {
        ModVNode node = modRuntime->renderDialog(modDialogId);
        p.pushClip(x + 6, y + 70, w - 12, h - 150);
        if (!node.type.empty()) {
            float used = drawModVNode(*this, node, x + 20, y + 80 - pageScroll, w - 40, 24);
            pageScrollMax = used + 90;
        }
        p.popClip();
    }
    Rect panel{x, y, w, h};
    if (mouseUpThisFrame && !dialogJustOpened && uiLayer == 1 && !contains(panel, mx, my)) closeDialog();
}

} // namespace gf
