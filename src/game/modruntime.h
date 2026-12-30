#pragma once
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace gf {

// A rendered mod vnode tree, converted from the plain object the JS-side
// expander returns. `type` is an HTML tag, a host component name ("Button",
// "Fit", "Stage", ...), "#text", "#fragment", or "view:<Name>" /
// "component:<name>" for components the native side does not expand itself.
struct ModVNode {
    std::string type;
    std::string text; // for #text nodes
    std::map<std::string, std::string> props;
    std::vector<ModVNode> children;
    int actionId = -1; // JS callback id for Button-like nodes, -1 = none
};

// Host services the JS prelude calls into. All run on the main thread;
// tickets resolve later through ModRuntime::resolveTicket.
struct ModRuntimeHost {
    std::function<bool(const std::string& id)> isModOn;
    std::function<std::string(const std::string& id)> modSettingsJson;
    std::function<std::optional<std::string>(const std::string& id, const std::string& key)> modText;
    std::function<void(const std::string& id, const std::string& name, const std::string& dataJson, int ticket)> callAction;
    std::function<void(const std::string& id, const std::string& name, const std::string& dataJson, int ticket)> callQuery;
    std::function<void(const std::string& id, int ticket)> playerData;
    std::function<void(const std::string& soundName)> playSound;
    std::function<std::string()> stateJson; // {"rules": {...}, "language": "..."}
    std::function<std::string()> roomJson;  // {"id","mode","users","battle",...}
    std::function<std::string()> modeJson;  // {"key","index"}
    std::function<void(const std::string& id, const std::string& screen, const std::string& propsJson)> openScreen;
    std::function<void(int dialogId, const std::string& label)> openDialog;
    std::function<long long()> catalogVersion;
    std::function<std::string()> catalogJson;
    std::function<std::optional<std::string>(const std::string& group, const std::string& key)> gameText;
    std::function<void(int timerId, int ms)> scheduleTimer;
    std::function<void(int timerId)> cancelTimer;
    std::function<void(int subId, const std::string& path)> subscribe;
    std::function<void(int subId)> unsubscribe;
    std::function<void()> closeDialog;
    std::function<void(const std::string& mode, const std::string& password, int ticket)> createRoom;
    std::function<void(const std::string& mode, const std::string& roomId)> openMode;
};

struct ModClientInfo {
    std::vector<std::string> biblePages;
    std::vector<std::string> screens;
    std::vector<std::string> events;
    std::vector<std::string> viewNames; // native view names this mod changes
    std::map<std::string, std::string> sounds; // sound name -> server url
    bool hasViews = false;
    int roomButtons = 0;
    int barButtons = 0;
};

// Executes streamed mod client code (the compiled client.tsx segments of the
// server's /main.js bundle) in an embedded SpiderMonkey context, against a
// native implementation of the web client's mods/api surface: modTools,
// signals/hooks, the jsx runtime, host components, wrap/after/before.
// Components render to ModVNode trees the native painter draws. A mod whose
// segment fails to load is skipped (the web client's Guard behaviour).
class ModRuntime {
public:
    ModRuntime();
    ~ModRuntime();
    ModRuntime(const ModRuntime&) = delete;
    ModRuntime& operator=(const ModRuntime&) = delete;

    bool init(ModRuntimeHost host);
    bool available() const;

    // Extracts and executes each listed mod's client segment from the bundle.
    // Mods that fail are logged and skipped; the rest keep working.
    void loadBundle(const std::string& js, const std::vector<std::string>& modIds);

    bool hasClient(const std::string& id) const;
    const ModClientInfo* info(const std::string& id) const;
    std::vector<std::string> biblePages(const std::string& id) const;
    bool hasEvent(const std::string& action) const;

    // Rendered trees. Bible renders are cached until a ticket resolves.
    ModVNode renderBible(const std::string& id, const std::string& name);
    ModVNode renderScreen(const std::string& id, const std::string& screen, const std::string& propsJson);
    ModVNode renderDialog(int dialogId);
    // Room/bar buttons of every on-mod, in load order.
    std::vector<ModVNode> renderButtons(const std::string& kind);
    // The added component of an after/before view change for `viewName`
    // (first loaded on-mod wins), rendered with the given props JSON.
    // `kind` selects "before" or "after" additions (empty = either).
    ModVNode renderAdded(const std::string& viewName, const std::string& propsJson, const std::string& kind = "");
    // A wrap view change for `viewName` rendered with the native component
    // as Original (drawn by the native site as a view:<name> placeholder).
    ModVNode renderWrap(const std::string& viewName, const std::string& propsJson);
    bool hasWrap(const std::string& viewName) const;
    bool hasScreen(const std::string& id, const std::string& name) const;
    void fireTimer(int timerId);
    // Clears the JS-side dialog signal after a native dialog close.
    void syncDialogClosed();
    void deliverSubscription(int subId, const std::string& json);

    // Runs a battle event handler for `action` (last loaded on-mod wins,
    // like the web registry). Returns the mod id, the first picture vnode
    // it showed (if any), its duration in ms, and whether it called next().
    struct EventResult {
        std::string modId;
        ModVNode picture;
        bool hasPicture = false;
        int durationMs = 0;
        bool nextCalled = false;
    };
    std::optional<EventResult> callEvent(const std::string& action, const std::string& eventJson, int side);

    bool invokeAction(int actionId);
    // Invokes a recorded input handler with a fake input event carrying `value`.
    bool invokeInput(int actionId, const std::string& value);
    void resolveTicket(int ticket, const std::string& json);
    std::optional<std::string> soundOverride(const std::string& soundName) const;
    const std::string& lastError() const;

public:
    struct Impl; // defined in modruntime.cpp

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace gf
