#include "game/modruntime.h"

#include <jsapi.h>
#include <jsfriendapi.h>
#include <js/CompilationAndEvaluation.h>
#include <js/Conversions.h>
#include <js/Exception.h>
#include <js/Initialization.h>
#include <js/Promise.h>
#include <js/Realm.h>
#include <js/RootingAPI.h>
#include <js/SourceText.h>
#include <js/Warnings.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <deque>
#include <map>
#include <regex>
#include <set>

#include "game/modstream.h"
#include "platform.h"

namespace gf {
namespace {

const char* kPrelude = R"MODJS(
function __signal(init) { return { value: init }; }
function __computed(fn) { return { get value() { return fn(); } }; }
function __effect(fn) { try { fn(); } catch (e) {} return { dispose() {} }; }
function __untracked(fn) { return fn(); }
const __hookStores = new Map();
const __callCounts = new Map();
let __curHooks = null;
let __pendingEffects = [];
function __enter(fn) {
    let idx = __callCounts.get(fn) || 0;
    __callCounts.set(fn, idx + 1);
    let stores = __hookStores.get(fn);
    if (!stores) { stores = []; __hookStores.set(fn, stores); }
    let slots = stores[idx] || (stores[idx] = []);
    const prev = __curHooks;
    __curHooks = { slots: slots, cursor: 0 };
    return prev;
}
function __exit(prev) { __curHooks = prev; }
function __runEffects() {
    const pending = __pendingEffects;
    __pendingEffects = [];
    for (const f of pending) { try { f(); } catch (e) {} }
}
function __hookSlot(make) {
    if (!__curHooks) return make();
    const i = __curHooks.cursor++;
    let s = __curHooks.slots[i];
    if (s === undefined) { s = make(); __curHooks.slots[i] = s; }
    return s;
}
function useSignal(init) { return __hookSlot(() => ({ value: init })); }
function useRef(init) { return __hookSlot(() => ({ current: init })); }
function useState(init) {
    const s = useSignal(typeof init === "function" ? init() : init);
    return [s.value, (v) => { s.value = typeof v === "function" ? v(s.value) : v; }];
}
function useEffect(fn, deps) {
    if (!__curHooks) { try { fn(); } catch (e) {} return; }
    const s = __hookSlot(() => ({ ran: false, key: null }));
    const key = deps === undefined ? null : JSON.stringify(deps);
    if (!s.ran || s.key !== key) { s.ran = true; s.key = key; __pendingEffects.push(fn); }
}
function useMemo(fn) { return fn(); }
function useCallback(fn) { return fn; }
function __h(type, props) {
    const p = {};
    if (props) { for (const k of Object.keys(props)) p[k] = props[k]; }
    if (p.children === undefined && arguments.length > 2) {
        const rest = Array.prototype.slice.call(arguments, 2);
        p.children = rest.length === 1 ? rest[0] : rest;
    }
    return { __vnode: true, type: type, props: p };
}
function __host(name) { const f = function () {}; f.__native = name; return f; }
var Button = __host("Button");
var Fit = __host("Fit");
var RoomButton = __host("RoomButton");
var BarButton = __host("BarButton");
var Stage = __host("Stage");
var TextForm = __host("TextForm");
var Icon = __host("Icon");
function __viewStub(name) { return { __nativeView: name }; }
function __autoStub(name) {
    const f = function () { return undefined; };
    f.__stubName = name;
    if (name && name[0] >= "A" && name[0] <= "Z") f.__nativeView = name;
    return f;
}
var console = {
    log(...a) { __nativeLog(a.join(" ")); },
    error(...a) { __nativeLog(a.join(" ")); },
    warn(...a) { __nativeLog(a.join(" ")); },
};
var window = globalThis;
var document = {
    head: { appendChild() {} },
    body: { appendChild() {} },
    documentElement: { setAttribute() {}, removeAttribute() {}, style: {} },
    createElement() { return { style: {}, setAttribute() {}, appendChild() {}, remove() {}, addEventListener() {} }; },
    getElementById() { return null; },
    querySelector() { return null; },
    querySelectorAll() { return []; },
    addEventListener() {},
};
var navigator = { userAgent: "godfield-native" };
var location = { search: "", href: "", pathname: "/" };
var localStorage = { getItem() { return null; }, setItem() {}, removeItem() {} };
function requestAnimationFrame(_cb) { return 0; }
const __actions = new Map();
let __nextAction = 1;
function __noteAction(fn) { const id = __nextAction++; __actions.set(id, fn); return id; }
function __invokeAction(id) {
    const fn = __actions.get(id);
    if (!fn) return false;
    try { const r = fn(); if (r && typeof r.then === "function") r.catch(() => {}); return true; }
    catch (e) { return false; }
}
const __tickets = new Map();
let __nextTicket = 1;
function __ticketPromise() {
    const id = __nextTicket++;
    let res = null;
    const p = new Promise((r) => { res = r; });
    __tickets.set(id, res);
    return { id: id, promise: p };
}
function __resolveTicketJson(id, json) {
    const res = __tickets.get(id);
    if (!res) return;
    __tickets.delete(id);
    try { res(JSON.parse(json)); } catch (e) { res({}); }
}
function modTools(id) {
    return {
        get isOn() { return __nativeIsModOn(id); },
        get settings() { try { return JSON.parse(__nativeModSettings(id)); } catch (e) { return {}; } },
        text(key, values) {
            const t = __nativeModText(id, key);
            const s = (t === null || t === undefined) ? key : t;
            return s.replace(/{{(\w+)}}/g, (m, n) => {
                const v = (values || {})[n];
                return v === undefined ? m : String(v);
            });
        },
        open(screen, props) { __nativeOpenScreen(id, screen, JSON.stringify(props || {})); },
        action(name, data) {
            const t = __ticketPromise();
            __nativeCallAction(id, name, JSON.stringify(data === undefined ? null : data), t.id);
            return t.promise;
        },
        query(name, data) {
            const t = __ticketPromise();
            __nativeCallQuery(id, name, JSON.stringify(data === undefined ? null : data), t.id);
            return t.promise;
        },
        playerData() {
            const t = __ticketPromise();
            __nativePlayerData(id, t.id);
            return t.promise;
        },
    };
}
const __clientMods = {};
function __registerClient(id, client) { __clientMods[id] = client || {}; }
function wrap(view, change) { return { __viewChange: true, kind: "wrap", view: view, change: change }; }
function before(view, added) { return { __viewChange: true, kind: "before", view: view, added: added }; }
function after(view, added) { return { __viewChange: true, kind: "after", view: view, added: added }; }
const ms = { fast: 250, normal: 500, slow: 750, long: 1000, display: 1500, message: 2000, death: 2500 };
const state = { rules: {}, language: "en" };
const room = { value: null };
const mode = { value: { key: "training", index: 0 } };
const page = { value: { name: "menu" } };
const userName = { value: "" };
const originalModes = { canHide: () => false };
function __mergeState() {
    try {
        const s = JSON.parse(__nativeStateJson());
        if (s.rules) state.rules = s.rules;
        if (s.language) state.language = s.language;
    } catch (e) {}
}
function __refreshNativeSignals() {
    try {
        const r = JSON.parse(__nativeRoomJson());
        room.value = r;
        if (r && r.page) page.value = { name: r.page };
        if (r && r.userName !== undefined) userName.value = r.userName;
    } catch (e) {}
}
function __beginRender() {
    __callCounts.clear();
    __pendingEffects = [];
    __mergeState();
    __refreshNativeSignals();
}
function paced(t) {
    const p = state.rules && state.rules.animationPercent ? state.rules.animationPercent : 100;
    return Math.round(t * p / 100);
}
function playSound(name) { __nativePlaySound(String(name)); }
function closeDialog() { __nativeCloseDialog(); }
function createRoom(modeKey, password) { __nativeCreateRoom(String(modeKey), password ? String(password) : ""); }
function openMode(modeKey, roomId) { __nativeOpenMode(String(modeKey), roomId ? String(roomId) : ""); }
function openDialog(_arg) {}
const sounds = {
    addCurse: "add-curse", addItem: "add-item", alert: "alert", atkBy2xMp: "atk-by-2x-mp",
    attackByGuardian: "attack-by-guardian", attackDyingly: "attack-dyingly", attractDanger: "attract-danger",
    block: "block", boostCp: "boost-cp", boostHp: "boost-hp", boostMp: "boost-mp", bounce: "bounce",
    buy: "buy", cancelEntry: "cancel-entry", cancelItem: "cancel-item", click: "click", command: "command",
    confusion: "confusion", counterAttack: "counter-attack", darkcloud: "darkcloud", dealDamage: "deal-damage",
    dealDarkDamage: "deal-dark-damage", devilToBoostSomething: "devil-to-boost-something",
    devilToDealDamage1: "devil-to-deal-damage-1", devilToDealDamage2: "devil-to-deal-damage-2",
    devilToDealDamage3: "devil-to-deal-damage-3", devilToRemoveSomething: "devil-to-remove-something",
    die: "die", disease: "disease", drawGame: "draw-game", dream: "dream", exchange: "exchange", fog: "fog",
    gift: "gift", hit: "hit", increase: "increase", makeEntry: "make-entry", miss: "miss", moveCp: "move-cp",
    phenomenon: "phenomenon", poor: "poor", pray: "pray", redraw: "redraw", reference: "reference",
    reflect: "reflect", removeCurses: "remove-curses", removeGuardian: "remove-guardian",
    removeItems: "remove-items", revive: "revive", sacrifice: "sacrifice", safe: "safe",
    selectItem: "select-item", selfCurse: "self-curse", setGuardian: "set-guardian",
    showRemovedItem: "show-removed-item", shuffleTeams: "shuffle-teams", startGame: "start-game",
    startTurn: "start-turn", targetPlayer: "target-player", tiebreak: "tiebreak",
    timeGaugeAlarm: "time-gauge-alarm", turnPlayer: "turn-player", upgradeDisease: "upgrade-disease",
    upgradeHeaven: "upgrade-heaven", useNoItems: "use-no-items", winGame: "win-game",
};
function __expand(node) {
    if (node === null || node === undefined || node === false || node === true) return null;
    if (typeof node === "string" || typeof node === "number") {
        return { type: "#text", props: {}, text: String(node), children: [] };
    }
    if (Array.isArray(node)) {
        const kids = [];
        for (const c of node) { const e = __expand(c); if (e) kids.push(e); }
        return { type: "#fragment", props: {}, children: kids };
    }
    if (typeof node !== "object") return null;
    const type = node.type;
    const props = node.props || {};
    if (type && type.__nativeView) {
        const kids = [];
        const ch0 = props.children;
        const list0 = Array.isArray(ch0) ? ch0 : (ch0 === undefined ? [] : [ch0]);
        for (const c of list0) { const e = __expand(c); if (e) kids.push(e); }
        return { type: "view:" + type.__nativeView, props: {}, children: kids };
    }
    if (typeof type === "function" && !type.__native) {
        const prev = __enter(type);
        let out = null;
        let failed = false;
        try { out = type(props); } catch (e) { failed = true; }
        __exit(prev);
        __runEffects();
        if (failed) {
            const kids = [];
            const ch = props.children;
            const list = Array.isArray(ch) ? ch : (ch === undefined ? [] : [ch]);
            for (const c of list) { const e = __expand(c); if (e) kids.push(e); }
            return { type: "component:" + (type.name || "anonymous"), props: {}, children: kids };
        }
        return __expand(out);
    }
    let tag = "div";
    if (typeof type === "string") tag = type;
    else if (type && type.__native) tag = type.__native;
    else if (type && type.__nativeView) tag = "view:" + type.__nativeView;
    else if (typeof type === "function") tag = "component:" + (type.name || "anonymous");
    const outProps = {};
    let actionId = -1;
    for (const k of Object.keys(props)) {
        if (k === "children") continue;
        const v = props[k];
        if (typeof v === "function") {
            if (k === "action" || k === "onClick" || k === "onSubmit") actionId = __noteAction(v);
            continue;
        }
        if (v === null || v === undefined) continue;
        if (typeof v === "string" || typeof v === "number" || typeof v === "boolean") outProps[k] = String(v);
        else if (Array.isArray(v)) outProps[k] = v.map((x) => String(x)).join(" ");
    }
    const kids = [];
    const ch = props.children;
    const list = Array.isArray(ch) ? ch : (ch === undefined ? [] : [ch]);
    for (const c of list) { const e = __expand(c); if (e) kids.push(e); }
    return { type: tag, props: outProps, actionId: actionId, children: kids };
}
function __renderComponent(fn, propsJson) {
    __beginRender();
    let props = {};
    try { props = JSON.parse(propsJson || "{}"); } catch (e) {}
    return JSON.stringify(__expand({ __vnode: true, type: fn, props: props }));
}
function __renderBible(id, name) {
    const c = __clientMods[id];
    if (!c || !c.bible || !c.bible[name]) return "null";
    return __renderComponent(c.bible[name], "{}");
}
function __renderScreen(id, name, propsJson) {
    const c = __clientMods[id];
    if (!c || !c.screens || !c.screens[name]) return "null";
    return __renderComponent(c.screens[name], propsJson || "{}");
}
function __clientInfo(id) {
    const c = __clientMods[id];
    if (!c) return null;
    return {
        bible: Object.keys(c.bible || {}),
        screens: Object.keys(c.screens || {}),
        events: Object.keys(c.events || {}),
        sounds: c.sounds || {},
        hasViews: Array.isArray(c.views) && c.views.length > 0,
        roomButtons: Array.isArray(c.roomButtons) ? c.roomButtons.length : 0,
        barButtons: Array.isArray(c.barButtons) ? c.barButtons.length : 0,
    };
}
let __pictures = [];
function __battleFacade(side) {
    return {
        effects: {
            picture(content, duration) {
                __pictures.push({ content: __expand(content), duration: duration || 0 });
                return Promise.resolve();
            },
        },
        board: { affectedSide: side || 0, clear() {} },
        shown: { value: null },
        self: null,
        command: null,
        fighters: { all: [], alive: [], enemiesOf() { return []; } },
    };
}
function __callEventJson(id, action, eventJson, side) {
    const c = __clientMods[id];
    if (!c || !c.events || !c.events[action]) return "null";
    __beginRender();
    __pictures = [];
    let event = {};
    try { event = JSON.parse(eventJson || "{}"); } catch (e) {}
    let nextCalled = false;
    const handler = c.events[action];
    let err = null;
    try {
        const r = handler(event, __battleFacade(side || 0), () => { nextCalled = true; return Promise.resolve(); });
        if (r && typeof r.catch === "function") r.catch(() => {});
    } catch (e) { err = String(e); }
    __runEffects();
    return JSON.stringify({ pictures: __pictures, nextCalled: nextCalled, error: err });
}
)MODJS";

const JSClass kGlobalClass = {"global", JSCLASS_GLOBAL_FLAGS, &JS::DefaultGlobalClassOps};

std::string jsStringLiteral(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c; break;
        }
    }
    out += "\"";
    return out;
}

std::string valueToString(JSContext* cx, JS::HandleValue v) {
    JS::RootedString s(cx, JS::ToString(cx, v));
    if (!s) return "";
    JS::UniqueChars c = JS_EncodeStringToUTF8(cx, s);
    return c.get() ? c.get() : "";
}

std::string stringArg(JSContext* cx, JS::CallArgs& args, unsigned i) {
    if (i >= args.length()) return "";
    return valueToString(cx, args[i]);
}

} // namespace

struct ModRuntime::Impl {
    JSContext* cx = nullptr;
    std::unique_ptr<JS::RootedObject> global;
    ModRuntimeHost host;
    std::map<std::string, ModClientInfo> clients;
    std::vector<std::string> loadOrder;
    std::map<std::string, ModVNode> bibleCache;
    std::deque<js::UniquePtr<JS::Dispatchable>> jobs;
    JS::Realm* enteredRealm = nullptr; // realm entered at init, left at teardown
    std::string lastError;
    bool ready = false;

    bool useHostJobs = false;

    void drainJobs(JS::Dispatchable::MaybeShuttingDown mode = JS::Dispatchable::NotShuttingDown) {
        JSAutoRealm ar(cx, global->get());
        if (!useHostJobs) {
            js::RunJobs(cx);
            return;
        }
        int guard = 0;
        while (!jobs.empty() && guard++ < 100000) {
            auto task = std::move(jobs.front());
            jobs.pop_front();
            JS::Dispatchable::Run(cx, std::move(task), mode);
        }
    }

    bool eval(const std::string& source, const char* name, std::string* stringResult = nullptr) {
        JS::CompileOptions opts(cx);
        opts.setFileAndLine(name, 1);
        JS::SourceText<mozilla::Utf8Unit> text;
        if (!text.init(cx, source.data(), source.size(), JS::SourceOwnership::Borrowed)) {
            JS_ClearPendingException(cx);
            return false;
        }
        JS::RootedValue rval(cx);
        bool ok = false;
        {
            JSAutoRealm ar(cx, global->get());
            ok = JS::Evaluate(cx, opts, text, &rval);
            if (ok && stringResult) *stringResult = valueToString(cx, rval);
        }
        if (!ok) {
            JS::RootedValue ex(cx);
            if (JS_GetPendingException(cx, &ex)) {
                std::string msg = valueToString(cx, ex);
                if (!msg.empty()) lastError = msg;
            }
            JS_ClearPendingException(cx);
            drainJobs();
            return false;
        }
        drainJobs();
        return true;
    }
};

namespace {

ModRuntime::Impl* implOf(JSContext* cx) {
    return static_cast<ModRuntime::Impl*>(JS_GetContextPrivate(cx));
}

bool dispatchToEventLoop(void* closure, js::UniquePtr<JS::Dispatchable>&& task) {
    auto* impl = static_cast<ModRuntime::Impl*>(closure);
    if (!impl) return false;
    impl->jobs.push_back(std::move(task));
    return true;
}

bool dispatchDelayed(void* closure, js::UniquePtr<JS::Dispatchable>&& task, uint32_t delayMs) {
    (void)delayMs; // mod jobs are microtasks; run them at the next drain point
    return dispatchToEventLoop(closure, std::move(task));
}

bool nativeIsModOn(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    bool on = impl && impl->host.isModOn && impl->host.isModOn(stringArg(cx, args, 0));
    args.rval().setBoolean(on);
    return true;
}

bool nativeModSettings(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    std::string json = "{}";
    if (impl && impl->host.modSettingsJson) json = impl->host.modSettingsJson(stringArg(cx, args, 0));
    JS::RootedString s(cx, JS_NewStringCopyZ(cx, json.c_str()));
    args.rval().setString(s);
    return true;
}

bool nativeModText(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    std::optional<std::string> t;
    if (impl && impl->host.modText) t = impl->host.modText(stringArg(cx, args, 0), stringArg(cx, args, 1));
    if (t) {
        JS::RootedString s(cx, JS_NewStringCopyZ(cx, t->c_str()));
        args.rval().setString(s);
    } else {
        args.rval().setNull();
    }
    return true;
}

bool nativeCallAction(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    int32_t ticket = 0;
    if (args.length() > 3) JS::ToInt32(cx, args[3], &ticket);
    if (impl && impl->host.callAction)
        impl->host.callAction(stringArg(cx, args, 0), stringArg(cx, args, 1), stringArg(cx, args, 2), (int)ticket);
    args.rval().setUndefined();
    return true;
}

bool nativeCallQuery(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    int32_t ticket = 0;
    if (args.length() > 3) JS::ToInt32(cx, args[3], &ticket);
    if (impl && impl->host.callQuery)
        impl->host.callQuery(stringArg(cx, args, 0), stringArg(cx, args, 1), stringArg(cx, args, 2), (int)ticket);
    args.rval().setUndefined();
    return true;
}

bool nativePlayerData(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    int32_t ticket = 0;
    if (args.length() > 1) JS::ToInt32(cx, args[1], &ticket);
    if (impl && impl->host.playerData) impl->host.playerData(stringArg(cx, args, 0), (int)ticket);
    args.rval().setUndefined();
    return true;
}

bool nativeLog(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    fprintf(stderr, "mods[js]: %s\n", stringArg(cx, args, 0).c_str());
    args.rval().setUndefined();
    return true;
}

bool nativePlaySound(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    if (impl && impl->host.playSound) impl->host.playSound(stringArg(cx, args, 0));
    args.rval().setUndefined();
    return true;
}

bool nativeStateJson(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    std::string json = "{}";
    if (impl && impl->host.stateJson) json = impl->host.stateJson();
    JS::RootedString s(cx, JS_NewStringCopyZ(cx, json.c_str()));
    args.rval().setString(s);
    return true;
}

bool nativeRoomJson(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    std::string json = "null";
    if (impl && impl->host.roomJson) json = impl->host.roomJson();
    JS::RootedString s(cx, JS_NewStringCopyZ(cx, json.c_str()));
    args.rval().setString(s);
    return true;
}

bool nativeModeJson(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    std::string json = "{\"key\":\"training\",\"index\":0}";
    if (impl && impl->host.modeJson) json = impl->host.modeJson();
    JS::RootedString s(cx, JS_NewStringCopyZ(cx, json.c_str()));
    args.rval().setString(s);
    return true;
}

bool nativeOpenScreen(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    if (impl && impl->host.openScreen)
        impl->host.openScreen(stringArg(cx, args, 0), stringArg(cx, args, 1), stringArg(cx, args, 2));
    args.rval().setUndefined();
    return true;
}

bool nativeCloseDialog(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    if (impl && impl->host.closeDialog) impl->host.closeDialog();
    args.rval().setUndefined();
    return true;
}

bool nativeCreateRoom(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    if (impl && impl->host.createRoom) impl->host.createRoom(stringArg(cx, args, 0), stringArg(cx, args, 1));
    args.rval().setUndefined();
    return true;
}

bool nativeOpenMode(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    if (impl && impl->host.openMode) impl->host.openMode(stringArg(cx, args, 0), stringArg(cx, args, 1));
    args.rval().setUndefined();
    return true;
}

void reportError(JSContext* cx, JSErrorReport* report) {
    auto* impl = implOf(cx);
    if (impl && report) impl->lastError = report->message().c_str();
}

// -- alias inference for the bundle's renamed imports ------------------------

bool isIdentStart(char c) { return std::isalpha((unsigned char)c) || c == '_' || c == '$'; }
bool isIdentChar(char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '$'; }

std::set<std::string> declaredNames(const std::string& seg) {
    std::set<std::string> out;
    static const std::regex re(R"((?:var|let|const|function|class)\s+([A-Za-z_$][\w$]*))");
    for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it) out.insert((*it)[1].str());
    return out;
}

const std::set<std::string>& canonicalNames() {
    static const std::set<std::string> names = {
        "signal", "computed", "effect", "untracked", "useEffect", "useSignal", "useState", "useMemo",
        "useCallback", "useRef", "h", "__h", "__signal", "__computed", "__effect", "__untracked",
        "modTools", "after", "before", "wrap", "Button", "Fit", "RoomButton", "BarButton", "Stage",
        "TextForm", "Icon", "ms", "paced", "playSound", "sounds", "state", "room", "mode", "page",
        "userName", "closeDialog", "createRoom", "openDialog", "openMode", "originalModes",
        "Array", "Object", "Map", "Set", "Promise", "JSON", "Math", "Number", "String", "Boolean",
        "Symbol", "Date", "RegExp", "Error", "parseInt", "parseFloat", "isNaN", "setTimeout",
        "clearTimeout", "setInterval", "clearInterval", "queueMicrotask", "console", "undefined",
        "if", "for", "while", "switch", "catch", "function", "return", "typeof", "new", "delete",
        "void", "in", "of", "instanceof", "await", "yield", "else", "do", "try", "throw",
    };
    return names;
}

// All call sites `name(` in the segment with the argument text start offset.
std::vector<std::pair<std::string, size_t>> allCallees(const std::string& seg) {
    std::vector<std::pair<std::string, size_t>> out;
    size_t i = 0;
    while (i < seg.size()) {
        if (isIdentStart(seg[i]) && (i == 0 || (!isIdentChar(seg[i - 1]) && seg[i - 1] != '.'))) {
            size_t j = i;
            while (j < seg.size() && isIdentChar(seg[j])) j++;
            std::string name = seg.substr(i, j - i);
            size_t k = j;
            while (k < seg.size() && (seg[k] == ' ' || seg[k] == '\t')) k++;
            if (k < seg.size() && seg[k] == '(') out.emplace_back(name, k + 1);
            i = j;
        } else {
            i++;
        }
    }
    return out;
}

// Text of the argument list starting just after `(` up to its matching `)`.
std::string argText(const std::string& seg, size_t afterParen) {
    int depth = 1;
    char quote = 0;
    for (size_t i = afterParen; i < seg.size(); i++) {
        char c = seg[i];
        if (quote) {
            if (c == '\\') i++;
            else if (c == quote) quote = 0;
            continue;
        }
        if (c == '\'' || c == '"' || c == '`') quote = c;
        else if (c == '(' || c == '[' || c == '{') depth++;
        else if (c == ')' || c == ']' || c == '}') {
            if (--depth == 0) return seg.substr(afterParen, i - afterParen);
        }
    }
    return "";
}

bool argStartsWithArrowOrFunction(const std::string& args) {
    size_t i = args.find_first_not_of(" \t\r\n");
    if (i == std::string::npos) return false;
    std::string rest = args.substr(i);
    return rest.rfind("function", 0) == 0 || rest[0] == '(' || (std::isalpha((unsigned char)rest[0]) || rest[0] == '_' || rest[0] == '$');
}

struct Aliases {
    std::string jsx, useEffect, signal, computed, effect, untracked;
};

Aliases inferAliases(const std::string& seg, const std::set<std::string>& declared) {
    Aliases out;
    auto usable = [&](const std::string& name) {
        return !name.empty() && !declared.count(name) && !canonicalNames().count(name);
    };
    // jsx: most frequent /* @__PURE__ */ IDENT( callee.
    {
        static const std::regex re(R"(/\*\s*@__PURE__\s*\*/\s*([A-Za-z_$][\w$]*)\s*\()");
        std::map<std::string, int> counts;
        for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it) counts[(*it)[1].str()]++;
        int best = 0;
        for (auto& [name, n] : counts)
            if (usable(name) && n > best) {
                best = n;
                out.jsx = name;
            }
    }
    // Assignments var = callee( for signal/computed detection.
    std::map<std::string, std::string> varToCallee;
    {
        static const std::regex re(R"((?:var|let|const|,|;|\n)\s*([A-Za-z_$][\w$]*)\s*=\s*([A-Za-z_$][\w$]*)\s*\()");
        for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it)
            varToCallee[(*it)[1].str()] = (*it)[2].str();
    }
    auto varMutated = [&](const std::string& v) {
        static const std::regex tail(R"(\.value\s*(?:=|\+\+|--))");
        std::string needle = v + ".value";
        size_t at = seg.find(needle);
        while (at != std::string::npos) {
            std::string after = seg.substr(at + needle.size(), 12);
            if (std::regex_search(after, tail)) return true;
            at = seg.find(needle, at + 1);
        }
        return false;
    };
    auto varRead = [&](const std::string& v) { return seg.find(v + ".value") != std::string::npos; };
    {
        std::map<std::string, int> sigScore, compScore;
        for (auto& [v, callee] : varToCallee) {
            if (!usable(callee) || callee == out.jsx) continue;
            if (varMutated(v)) sigScore[callee]++;
            else if (varRead(v)) {
                // Computed when its call takes a getter function.
                size_t at = seg.find(callee + "(");
                if (at != std::string::npos && argStartsWithArrowOrFunction(argText(seg, at + callee.size() + 1)))
                    compScore[callee]++;
            }
        }
        int best = 0;
        for (auto& [name, n] : sigScore)
            if (n > best) {
                best = n;
                out.signal = name;
            }
        best = 0;
        for (auto& [name, n] : compScore)
            if (n > best && name != out.signal) {
                best = n;
                out.computed = name;
            }
    }
    auto callees = allCallees(seg);
    // useEffect: a call whose second top-level argument is an array literal.
    {
        std::map<std::string, int> counts;
        for (auto& [name, afterParen] : callees) {
            if (!usable(name) || name == out.jsx || name == out.signal || name == out.computed) continue;
            std::string args = argText(seg, afterParen);
            int depth = 0;
            char quote = 0;
            for (size_t i = 0; i < args.size(); i++) {
                char c = args[i];
                if (quote) {
                    if (c == '\\') i++;
                    else if (c == quote) quote = 0;
                    continue;
                }
                if (c == '\'' || c == '"' || c == '`') quote = c;
                else if (c == '(' || c == '[' || c == '{') depth++;
                else if (c == ')' || c == ']' || c == '}') depth--;
                else if (c == ',' && depth == 0) {
                    size_t j = args.find_first_not_of(" \t\r\n", i + 1);
                    if (j != std::string::npos && args[j] == '[') counts[name]++;
                    break;
                }
            }
        }
        int best = 0;
        for (auto& [name, n] : counts)
            if (n > best) {
                best = n;
                out.useEffect = name;
            }
    }
    // effect: bare statement calls with a callback argument.
    {
        std::map<std::string, int> counts;
        static const std::regex re(R"((?:^|[;\n{}])\s*([A-Za-z_$][\w$]*)\s*\()");
        for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it) {
            std::string name = (*it)[1].str();
            if (!usable(name) || name == out.jsx || name == out.signal || name == out.computed || name == out.useEffect) continue;
            size_t callAt = seg.find(name + "(", (size_t)it->position());
            if (callAt == std::string::npos) continue;
            if (argStartsWithArrowOrFunction(argText(seg, callAt + name.size() + 1))) counts[name]++;
        }
        int best = 0;
        for (auto& [name, n] : counts)
            if (n > best) {
                best = n;
                out.effect = name;
            }
    }
    // untracked: a remaining callee used with a callback as a nested argument.
    {
        std::map<std::string, int> counts;
        static const std::regex re(R"([(,]\s*([A-Za-z_$][\w$]*)\s*\(\s*(?:\([^)]*\)\s*=>|function))");
        for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it) {
            std::string name = (*it)[1].str();
            if (!usable(name) || name == out.jsx || name == out.signal || name == out.computed || name == out.useEffect ||
                name == out.effect)
                continue;
            counts[name]++;
        }
        int best = 0;
        for (auto& [name, n] : counts)
            if (n > best) {
                best = n;
                out.untracked = name;
            }
    }
    return out;
}

std::string aliasPrefix(const Aliases& a) {
    std::string out;
    auto line = [&](const std::string& alias, const char* canon) {
        if (!alias.empty()) out += "var " + alias + " = " + canon + ";\n";
    };
    line(a.jsx, "__h");
    line(a.useEffect, "useEffect");
    line(a.signal, "__signal");
    line(a.computed, "__computed");
    line(a.effect, "__effect");
    line(a.untracked, "__untracked");
    return out;
}

ModVNode vnodeFromJson(const ojson& j) {
    ModVNode node;
    if (!j.is_object()) {
        node.type = "#text";
        return node;
    }
    if (j.contains("type") && j["type"].is_string()) node.type = j["type"].get<std::string>();
    if (j.contains("text") && j["text"].is_string()) node.text = j["text"].get<std::string>();
    if (j.contains("actionId") && j["actionId"].is_number_integer()) node.actionId = (int)j["actionId"].get<long long>();
    if (j.contains("props") && j["props"].is_object()) {
        for (auto it = j["props"].begin(); it != j["props"].end(); ++it) {
            const ojson& v = it.value();
            if (v.is_string()) node.props[it.key()] = v.get<std::string>();
            else if (v.is_boolean()) node.props[it.key()] = v.get<bool>() ? "true" : "false";
            else if (v.is_number()) node.props[it.key()] = v.dump();
        }
    }
    if (j.contains("children") && j["children"].is_array()) {
        for (auto& c : j["children"]) node.children.push_back(vnodeFromJson(c));
    }
    return node;
}

} // namespace

ModRuntime::ModRuntime() : impl_(std::make_unique<Impl>()) {}

bool ModRuntime::available() const {
    return impl_ && impl_->ready;
}

ModRuntime::~ModRuntime() {
    if (impl_ && impl_->cx) {
        JS::ShutdownAsyncTasks(impl_->cx);
        impl_->drainJobs(JS::Dispatchable::ShuttingDown);
        if (impl_->enteredRealm) {
            JS::LeaveRealm(impl_->cx, impl_->enteredRealm);
            impl_->enteredRealm = nullptr;
        }
        impl_->global.reset();
        // NOTE: JS_DestroyContext is deliberately skipped. In this build
        // destroyRuntime intermittently faults in GC root tracing during
        // teardown (releaseJitScript); the context memory is process-
        // lifetime (owned by App) and reclaimed by the OS at exit.
        // JS_ShutDown still joins the engine's helper threads so static
        // destruction at exit is clean.
        impl_->cx = nullptr;
        JS_ShutDown();
    }
}

bool ModRuntime::init(ModRuntimeHost host) {
    static bool jsInitialized = false;
    if (!jsInitialized) {
        // Interpreted execution only: mod UI code does not need the JIT, and
        // avoiding it keeps memory protections (and sandbox policies that
        // deny executable mappings) out of the picture.
        JS::DisableJitBackend();
        if (!JS_Init()) return false;
        jsInitialized = true;
    }
    Impl& impl = *impl_;
    impl.host = std::move(host);
    impl.cx = JS_NewContext(64 * 1024 * 1024);
    if (!impl.cx) return false;
    JS_SetContextPrivate(impl.cx, &impl);
    JS::SetWarningReporter(impl.cx, reportError);
    // Internal job queues: host-dispatched jobs fault in promise reaction
    // creation (GetObjectFromHostDefinedData) in this build; the internal
    // queue thread is joined by JS_ShutDown at teardown.
    impl.useHostJobs = false;
    if (!js::UseInternalJobQueues(impl.cx)) {
        impl.useHostJobs = true;
        JS::InitDispatchsToEventLoop(impl.cx, dispatchToEventLoop, dispatchDelayed, &impl);
    }
    if (!JS::InitSelfHostedCode(impl.cx)) return false;
    JS::RootedObject global(impl.cx,
                            JS_NewGlobalObject(impl.cx, &kGlobalClass, nullptr, JS::FireOnNewGlobalHook, JS::RealmOptions{}));
    if (!global) return false;
    impl.enteredRealm = JS::EnterRealm(impl.cx, global);
    if (!JS::InitRealmStandardClasses(impl.cx)) return false;
    impl.global = std::make_unique<JS::RootedObject>(impl.cx, global);
    struct Native {
        const char* name;
        JSNative fn;
        unsigned nargs;
    };
    const Native natives[] = {
        {"__nativeIsModOn", nativeIsModOn, 1},
        {"__nativeModSettings", nativeModSettings, 1},
        {"__nativeModText", nativeModText, 2},
        {"__nativeCallAction", nativeCallAction, 4},
        {"__nativeCallQuery", nativeCallQuery, 4},
        {"__nativePlayerData", nativePlayerData, 2},
        {"__nativePlaySound", nativePlaySound, 1},
        {"__nativeLog", nativeLog, 1},
        {"__nativeStateJson", nativeStateJson, 0},
        {"__nativeRoomJson", nativeRoomJson, 0},
        {"__nativeModeJson", nativeModeJson, 0},
        {"__nativeOpenScreen", nativeOpenScreen, 3},
        {"__nativeCloseDialog", nativeCloseDialog, 0},
        {"__nativeCreateRoom", nativeCreateRoom, 2},
        {"__nativeOpenMode", nativeOpenMode, 2},
    };
    for (auto& n : natives) {
        if (!JS_DefineFunction(impl.cx, global, n.name, n.fn, n.nargs, 0)) return false;
    }
    if (!impl.eval(kPrelude, "modhost-prelude.js")) {
        fprintf(stderr, "mods: client runtime prelude failed: %s\n", impl.lastError.c_str());
        return false;
    }
    impl.ready = true;
    return true;
}

void ModRuntime::loadBundle(const std::string& js, const std::vector<std::string>& modIds) {
    if (!available()) return;
    Impl& impl = *impl_;
    static const std::regex notDefinedRe(R"(([A-Za-z_$][\w$]*) is not defined)");
    for (const std::string& id : modIds) {
        std::string segment = extractClientSegment(js, id);
        if (segment.empty()) continue;
        std::string exportVar = clientExportVar(segment);
        if (exportVar.empty()) {
            fprintf(stderr, "mods: client %s has no export in bundle, skipping\n", id.c_str());
            continue;
        }
        Aliases aliases = inferAliases(segment, declaredNames(segment));
        std::string prefix = aliasPrefix(aliases);
        std::set<std::string> stubbed;
        bool ok = false;
        for (int attempt = 0; attempt < 48 && !ok; attempt++) {
            std::string source = prefix + "(function(){\n" + segment + "\n;__registerClient(" + jsStringLiteral(id) + ", " + exportVar +
                                 ");\n})();";
            impl.lastError.clear();
            ok = impl.eval(source, ("mods/" + id + "/client").c_str());
            if (ok) break;
            std::smatch m;
            if (!std::regex_search(impl.lastError, m, notDefinedRe)) break;
            std::string name = m[1].str();
            if (!stubbed.insert(name).second) break;
            prefix += "var " + name + " = __autoStub(\"" + name + "\");\n";
        }
        if (!ok) {
            fprintf(stderr, "mods: client %s failed to load: %s\n", id.c_str(), impl.lastError.c_str());
            continue;
        }
        std::string infoJson;
        if (!impl.eval("JSON.stringify(__clientInfo(" + jsStringLiteral(id) + "))", "modhost-info.js", &infoJson) || infoJson == "null" ||
            infoJson == "undefined") {
            fprintf(stderr, "mods: client %s produced no client object\n", id.c_str());
            continue;
        }
        ModClientInfo info;
        try {
            ojson j = ojson::parse(infoJson);
            if (j.contains("bible") && j["bible"].is_array())
                for (auto& v : j["bible"])
                    if (v.is_string()) info.biblePages.push_back(v.get<std::string>());
            if (j.contains("screens") && j["screens"].is_array())
                for (auto& v : j["screens"])
                    if (v.is_string()) info.screens.push_back(v.get<std::string>());
            if (j.contains("events") && j["events"].is_array())
                for (auto& v : j["events"])
                    if (v.is_string()) info.events.push_back(v.get<std::string>());
            if (j.contains("sounds") && j["sounds"].is_object())
                for (auto it = j["sounds"].begin(); it != j["sounds"].end(); ++it)
                    if (it.value().is_string()) info.sounds[it.key()] = it.value().get<std::string>();
            if (j.contains("hasViews") && j["hasViews"].is_boolean()) info.hasViews = j["hasViews"].get<bool>();
            if (j.contains("roomButtons") && j["roomButtons"].is_number_integer()) info.roomButtons = (int)j["roomButtons"].get<long long>();
            if (j.contains("barButtons") && j["barButtons"].is_number_integer()) info.barButtons = (int)j["barButtons"].get<long long>();
        } catch (...) {
            continue;
        }
        if (std::find(impl.loadOrder.begin(), impl.loadOrder.end(), id) == impl.loadOrder.end()) impl.loadOrder.push_back(id);
        impl.clients[id] = info;
        fprintf(stderr, "mods: client %s loaded (bible=%zu screens=%zu events=%zu views=%d roomButtons=%d barButtons=%d)\n", id.c_str(),
                info.biblePages.size(), info.screens.size(), info.events.size(), (int)info.hasViews, info.roomButtons, info.barButtons);
    }
}

bool ModRuntime::hasClient(const std::string& id) const {
    return impl_ && impl_->clients.count(id) > 0;
}

const ModClientInfo* ModRuntime::info(const std::string& id) const {
    if (!impl_) return nullptr;
    auto it = impl_->clients.find(id);
    return it == impl_->clients.end() ? nullptr : &it->second;
}

std::vector<std::string> ModRuntime::biblePages(const std::string& id) const {
    auto* inf = info(id);
    return inf ? inf->biblePages : std::vector<std::string>{};
}

bool ModRuntime::hasEvent(const std::string& action) const {
    if (!impl_) return false;
    for (auto& id : impl_->loadOrder) {
        auto* inf = info(id);
        if (inf && std::find(inf->events.begin(), inf->events.end(), action) != inf->events.end()) return true;
    }
    return false;
}

ModVNode ModRuntime::renderBible(const std::string& id, const std::string& name) {
    if (!available()) return ModVNode{};
    std::string key = id + "\n" + name;
    auto it = impl_->bibleCache.find(key);
    if (it != impl_->bibleCache.end()) return it->second;
    std::string json;
    if (!impl_->eval("__renderBible(" + jsStringLiteral(id) + ", " + jsStringLiteral(name) + ")", "modhost-render.js", &json) ||
        json == "null" || json == "undefined")
        return ModVNode{};
    ModVNode node;
    try {
        node = vnodeFromJson(ojson::parse(json));
    } catch (...) {
        return ModVNode{};
    }
    impl_->bibleCache[key] = node;
    return node;
}

ModVNode ModRuntime::renderScreen(const std::string& id, const std::string& screen, const std::string& propsJson) {
    if (!available()) return ModVNode{};
    std::string json;
    if (!impl_->eval("__renderScreen(" + jsStringLiteral(id) + ", " + jsStringLiteral(screen) + ", " + jsStringLiteral(propsJson) + ")",
                     "modhost-render.js", &json) ||
        json == "null" || json == "undefined")
        return ModVNode{};
    try {
        return vnodeFromJson(ojson::parse(json));
    } catch (...) {
        return ModVNode{};
    }
}

std::optional<ModRuntime::EventResult> ModRuntime::callEvent(const std::string& action, const std::string& eventJson, int side) {
    if (!available()) return std::nullopt;
    // Last loaded on-mod handler first, like the web registry.
    for (auto rit = impl_->loadOrder.rbegin(); rit != impl_->loadOrder.rend(); ++rit) {
        const std::string& id = *rit;
        auto* inf = info(id);
        if (!inf || std::find(inf->events.begin(), inf->events.end(), action) == inf->events.end()) continue;
        if (impl_->host.isModOn && !impl_->host.isModOn(id)) continue;
        std::string json;
        std::string call = "__callEventJson(" + jsStringLiteral(id) + ", " + jsStringLiteral(action) + ", " + jsStringLiteral(eventJson) +
                           ", " + std::to_string(side) + ")";
        if (!impl_->eval(call, "modhost-event.js", &json) || json == "null" || json == "undefined") return std::nullopt;
        EventResult result;
        result.modId = id;
        try {
            ojson j = ojson::parse(json);
            if (j.contains("nextCalled") && j["nextCalled"].is_boolean()) result.nextCalled = j["nextCalled"].get<bool>();
            if (j.contains("pictures") && j["pictures"].is_array() && !j["pictures"].empty()) {
                const ojson& pic = j["pictures"][0];
                if (pic.is_object() && pic.contains("content")) {
                    result.picture = vnodeFromJson(pic["content"]);
                    result.hasPicture = true;
                }
                if (pic.is_object() && pic.contains("duration") && pic["duration"].is_number())
                    result.durationMs = (int)pic["duration"].get<double>();
            }
            if (j.contains("error") && j["error"].is_string() && !j["error"].get<std::string>().empty())
                fprintf(stderr, "mods: [%s] event %s failed: %s\n", id.c_str(), action.c_str(), j["error"].get<std::string>().c_str());
        } catch (...) {
            return std::nullopt;
        }
        return result;
    }
    return std::nullopt;
}

bool ModRuntime::invokeAction(int actionId) {
    if (!available() || actionId < 0) return false;
    std::string out;
    return impl_->eval("__invokeAction(" + std::to_string(actionId) + ")", "modhost-invoke.js", &out);
}

void ModRuntime::resolveTicket(int ticket, const std::string& json) {
    if (!available()) return;
    impl_->bibleCache.clear();
    std::string out;
    impl_->eval("__resolveTicketJson(" + std::to_string(ticket) + ", " + jsStringLiteral(json) + ")", "modhost-ticket.js", &out);
}

std::optional<std::string> ModRuntime::soundOverride(const std::string& soundName) const {
    if (!impl_) return std::nullopt;
    for (auto rit = impl_->loadOrder.rbegin(); rit != impl_->loadOrder.rend(); ++rit) {
        auto* inf = info(*rit);
        if (!inf) continue;
        auto it = inf->sounds.find(soundName);
        if (it != inf->sounds.end()) {
            if (impl_->host.isModOn && !impl_->host.isModOn(*rit)) continue;
            return it->second;
        }
    }
    return std::nullopt;
}

const std::string& ModRuntime::lastError() const {
    static const std::string empty;
    return impl_ ? impl_->lastError : empty;
}

} // namespace gf
