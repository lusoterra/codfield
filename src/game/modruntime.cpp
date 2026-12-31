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
#include <cstdlib>
#include <deque>
#include <map>
#include <regex>
#include <set>

#include "game/modstream.h"
#include "platform.h"

namespace gf {
namespace {

const char* kPrelude = R"MODJS(
let __activeEffect = null;
const __effects = new Set();
const __effectQueue = new Set();
function __markDirty(sig) {
    for (const e of __effects) if (e.deps.has(sig)) __effectQueue.add(e);
}
function __signal(init) {
    let v = init;
    const s = {};
    Object.defineProperty(s, "value", {
        enumerable: true,
        get() { if (__activeEffect) __activeEffect.deps.add(s); return v; },
        set(x) { if (!Object.is(v, x)) { v = x; __markDirty(s); } },
    });
    s.peek = () => v;
    return s;
}
function __computed(fn) {
    return {
        get value() { return fn(); },
        peek() { const prev = __activeEffect; __activeEffect = null; try { return fn(); } finally { __activeEffect = prev; } },
    };
}
// Native JSON wraps signal-shaped fields as plain {value: ...} objects;
// streamed clients also call .peek() on them (web signals have both).
function __addPeeks(o, depth) {
    if (!o || typeof o !== "object" || depth > 8) return;
    if (Array.isArray(o)) { for (const v of o) __addPeeks(v, depth + 1); return; }
    if (Object.prototype.hasOwnProperty.call(o, "value") && typeof o.peek !== "function") {
        const w = o;
        try { w.peek = () => w.value; } catch (e) {}
    }
    for (const k of Object.keys(o)) { if (k !== "peek") __addPeeks(o[k], depth + 1); }
}
const __errCounts = {};
function __logErr(where, e) {
    const n = (__errCounts[where] = (__errCounts[where] || 0) + 1);
    if (n <= 25) { try { __nativeLog("[" + where + "] " + ((e && e.message) || e)); } catch (e2) {} }
}
function __runEffect(eff) {
    const prev = __activeEffect;
    eff.deps.clear();
    __activeEffect = eff;
    try { eff.fn(); } catch (e) { __logErr("effect", e); } finally { __activeEffect = prev; }
}
function __effect(fn) {
    const eff = { fn: fn, deps: new Set(), dispose() { __effects.delete(eff); __effectQueue.delete(eff); } };
    __effects.add(eff);
    __runEffect(eff);
    return eff;
}
function __flushEffects() {
    let guard = 0;
    while (__effectQueue.size && guard++ < 100) {
        const pending = Array.from(__effectQueue);
        __effectQueue.clear();
        for (const e of pending) if (__effects.has(e)) __runEffect(e);
    }
}
function __untracked(fn) { const prev = __activeEffect; __activeEffect = null; try { return fn(); } finally { __activeEffect = prev; } }
// Minimal context: a Provider jsx type scopes a value over its subtree
// during expansion (flash-2013 passes the item cost ItemBubble -> Bubble).
function __createContext(init) {
    const ctx = { value: init };
    const Provider = function () {};
    Provider.__ctxProvider = ctx;
    ctx.Provider = Provider;
    return ctx;
}
function __useContext(ctx) { return ctx ? ctx.value : undefined; }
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
function useSignal(init) { return __hookSlot(() => __signal(init)); }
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
var ItemBubble = __host("ItemBubble");
var StatBar = __host("StatBar");
var ChatLog = __viewStub("ChatLog");
var damageMs = { fall: 150, hold: 850 };
var darkDamageMs = { fall: 500, hold: 1250 };
var CurseCold = { key: "cold" };
var CurseFever = { key: "fever" };
var CurseHell = { key: "hell" };
var CurseHeaven = { key: "heaven" };
var CurseFog = { key: "fog" };
var CurseFlash = { key: "flash" };
var CurseDream = { key: "dream" };
var CurseDarkcloud = { key: "darkcloud" };
// Bundle-internal hand tile (used by flash-look's FlashHand and the web
// hand): renders the card's image and name from the catalog.
function Tile(props) {
    const card = (props && props.card) || {};
    const mv = card.model && card.model.value;
    const item = (mv && typeof mv === "object") ? mv : (__catalogCache.items.find((i) => i.id === mv) || null);
    if (!item) return __h("div", { class: "hand-card" });
    const used = card.used && card.used.value;
    return __h("div", {
        class: "hand-card",
        "data-used": used || undefined,
        children: [__h("img", { src: item.imagePath || "", alt: item.name || "" }), item.name || ""],
    });
}
// Bundle-internal dialog button (save-account's account buttons): a
// labelled button that opens a dialog whose content is the children
// component.
function DialogButton(props) {
    const label = (props && props.label) || "";
    return __h(Button, {
        action: () => openDialog({ label: label, content: props ? props.children : null }),
        children: label,
    });
}
// Bundle-internal icon namespace (icons.ts exports): mods pass these as
// icon props (e.g. icons_exports.RANKING_ICON); the native renderer maps
// the marker back to a native glyph or draws the label only.
var icons_exports = new Proxy({}, { get: (_t, k) => "__icon__" + String(k) });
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
    head: { appendChild(c) { return c; } },
    body: { appendChild(c) { return c; } },
    documentElement: { setAttribute() {}, removeAttribute() {}, toggleAttribute() {}, style: {}, dataset: {} },
    createElement() { return { style: {}, dataset: {}, textContent: "", setAttribute() {}, getAttribute() { return null; }, toggleAttribute() {}, appendChild(c) { return c; }, remove() {}, addEventListener() {} }; },
    getElementById() { return null; },
    querySelector() { return null; },
    querySelectorAll() { return []; },
    addEventListener() {},
};
var navigator = { userAgent: "godfield-native" };
var location = { search: "", href: "", pathname: "/" };
var localStorage = { getItem() { return null; }, setItem() {}, removeItem() {} };
function requestAnimationFrame(cb) { return __later(cb, 16, 0); }
const __actions = new Map();
let __formAction = -1;
let __nextAction = 1;
function __noteAction(fn) { const id = __nextAction++; __actions.set(id, fn); return id; }
function __invokeInput(id, value) {
    const fn = __actions.get(id);
    if (!fn) return false;
    try {
        const r = fn({ currentTarget: { value: value }, target: { value: value }, preventDefault() {}, stopPropagation() {} });
        if (r && typeof r.then === "function") r.catch(() => {});
        return true;
    } catch (e) { return false; }
}
function __invokeAction(id) {
    const fn = __actions.get(id);
    if (!fn) return false;
    try { const r = fn({ preventDefault() {}, stopPropagation() {}, currentTarget: {}, target: {} }); if (r && typeof r.then === "function") r.catch(() => {}); return true; }
    catch (e) { __logErr("action", e); return false; }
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
state.translations = new Proxy({}, {
    get(_t, prop) {
        if (typeof prop !== "string") return undefined;
        const groups = { Home: "home", Menu: "menu", Settings: "settings", Private: "private", Duel: "duel", Training: "training", Game: "game", App: "app" };
        const m = /^get(\w+)Text$/.exec(prop);
        if (m) {
            const group = groups[m[1]] || m[1].charAt(0).toLowerCase() + m[1].slice(1);
            return (k) => { const v = __nativeGameText(group, k); return v === null || v === undefined ? k : v; };
        }
        return undefined;
    },
});
const room = __signal(null);
const mode = __signal({ key: "training", index: 0 });
const page = __signal({ name: "menu" });
const dialog = __signal(null);
const bibleOpen = __signal(false);
const layout = __signal("desktop");
const GameModeTraining = { index: 0, key: "training" };
const GameModePrivate = { index: 1, key: "private" };
const GameModeDuel = { index: 2, key: "duel" };
// Room objects arrive as plain JSON; the web Room class also carries
// isAway/nameOf helpers that streamed clients call directly.
function __shimRoom(r) {
    if (!r || typeof r !== "object" || typeof r.isAway === "function") return r;
    const users = () => (r.users && r.users.value) || [];
    r.isAway = (uid) => { const u = users().find((x) => x.userId === uid); return !!(u && u.away); };
    r.nameOf = (uid) => { const u = users().find((x) => x.userId === uid); return u ? (u.name || "") : null; };
    return r;
}
function __shimRoomProps(props) {
    if (props && typeof props === "object") __shimRoom(props.room);
}
function __syncDialogClosed() { dialog.value = null; }
const userName = __signal("");
const originalModes = { canHide: () => false };
function __mergeState() {
    try {
        const s = JSON.parse(__nativeStateJson());
        if (s.rules) state.rules = s.rules;
        if (s.language) state.language = s.language;
    } catch (e) {}
}
let __lastRoomJson = "";
let __lastModeJson = "";
function __refreshNativeSignals() {
    try {
        const text = __nativeRoomJson();
        if (text !== __lastRoomJson) {
            __lastRoomJson = text;
            const r = JSON.parse(text);
            __addPeeks(r, 0);
            __shimRoom(r);
            room.value = r;
            if (r && r.page) page.value = { name: r.page };
            if (r && r.userName !== undefined) userName.value = r.userName;
        }
    } catch (e) {}
    try {
        const text = __nativeModeJson();
        if (text !== __lastModeJson) {
            __lastModeJson = text;
            mode.value = JSON.parse(text);
        }
    } catch (e) {}
}
function __beginRender() {
    if (__actions.size > 8192) __actions.clear();
    __refreshCatalog();
    __callCounts.clear();
    __pendingEffects = [];
    __mergeState();
    __refreshNativeSignals();
    __flushEffects();
}
function paced(t) {
    const p = state.rules && state.rules.animationPercent ? state.rules.animationPercent : 100;
    return Math.round(t * p / 100);
}
function playSound(name) { __nativePlaySound(String(name)); }
function closeDialog() { dialog.value = null; __nativeCloseDialog(); }
function __modeKeyOf(m) { return m && typeof m === "object" ? String(m.key || "") : String(m || ""); }
function getFirebaseUserId() { return __nativeUserId(); }
function createRoom(modeKey, password) {
    const t = __ticketPromise();
    __nativeCreateRoom(__modeKeyOf(modeKey), password ? String(password) : "", t.id);
    return t.promise;
}
function openMode(modeKey, roomId) { __nativeOpenMode(__modeKeyOf(modeKey), roomId ? String(roomId) : ""); }
const __dialogs = new Map();
let __nextDialog = 1;
function openDialog(arg) {
    const id = __nextDialog++;
    let label = "";
    let content = null;
    let keepUnderBible = false;
    if (typeof arg === "string") label = arg;
    else if (arg && typeof arg === "object") { label = arg.label || ""; content = arg.content || null; keepUnderBible = !!arg.keepUnderBible; }
    __dialogs.set(id, { label: label, content: content });
    dialog.value = { label: label, content: content, keepUnderBible: keepUnderBible };
    __nativeOpenDialog(id, label);
}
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
const __failedLogged = new Set();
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
    if (type === "__fragment__") {
        const kids = [];
        const chF = props.children;
        const listF = Array.isArray(chF) ? chF : (chF === undefined ? [] : [chF]);
        for (const c of listF) { const e = __expand(c); if (e) kids.push(e); }
        return { type: "#fragment", props: {}, children: kids };
    }
    if (type && type.__ctxProvider) {
        const ctx = type.__ctxProvider;
        const prevValue = ctx.value;
        ctx.value = props.value;
        const kids = [];
        const chP = props.children;
        const listP = Array.isArray(chP) ? chP : (chP === undefined ? [] : [chP]);
        for (const c of listP) { const e = __expand(c); if (e) kids.push(e); }
        ctx.value = prevValue;
        return { type: "#fragment", props: {}, children: kids };
    }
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
        try { out = type(props); } catch (e) {
            failed = true;
            const key = type.name || "?";
            if (!__failedLogged.has(key)) {
                __failedLogged.add(key);
                __nativeLog("[" + key + "] " + ((e && e.message) || e) + " @ " + String(e && e.stack || "").split("\n").slice(0, 3).join(" | "));
            }
        }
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
            const aid = __noteAction(v);
            outProps[k + "__action"] = String(aid);
            if (k === "action" || k === "onClick" || k === "onSubmit") actionId = aid;
            continue;
        }
        if (v === null || v === undefined) continue;
        if (typeof v === "string" || typeof v === "number" || typeof v === "boolean") outProps[k] = String(v);
        else if (Array.isArray(v)) outProps[k] = v.map((x) => String(x)).join(" ");
        else if (typeof v === "object" && !v.__vnode) {
            try { outProps[k + "__json"] = JSON.stringify(v).slice(0, 4096); } catch (e) {}
        }
    }
    if (actionId < 0 && outProps.type === "submit" && __formAction >= 0) actionId = __formAction;
    const kids = [];
    const ch = props.children;
    const list = Array.isArray(ch) ? ch : (ch === undefined ? [] : [ch]);
    const savedForm = __formAction;
    if (tag === "form" && typeof props.onSubmit === "function") __formAction = actionId;
    for (const c of list) { const e = __expand(c); if (e) kids.push(e); }
    __formAction = savedForm;
    return { type: tag, props: outProps, actionId: actionId, children: kids };
}
function __renderComponent(fn, propsJson) {
    __beginRender();
    let props = {};
    try { props = JSON.parse(propsJson || "{}"); } catch (e) {}
    __addPeeks(props, 0);
    __shimRoomProps(props);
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
        viewNames: (c.views || []).map((v) => v && v.view && v.view.__nativeView).filter(Boolean),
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

const __timers = new Map();
let __nextTimer = 1;
function __later(fn, ms, interval) {
    const id = __nextTimer++;
    __timers.set(id, { fn: fn, interval: interval || 0, ms: ms || 0 });
    __nativeScheduleTimer(id, ms || 0);
    return id;
}
function setTimeout(fn, ms) { return __later(fn, ms || 0, 0); }
function setInterval(fn, ms) { return __later(fn, ms || 0, ms || 1); }
function clearTimeout(id) { __timers.delete(id); __nativeCancelTimer(id); }
function clearInterval(id) { clearTimeout(id); }
function __fireTimer(id) {
    const t = __timers.get(id);
    if (!t) return;
    if (t.interval > 0) __nativeScheduleTimer(id, t.ms);
    else __timers.delete(id);
    try { t.fn(); } catch (e) { __logErr("timer", e); }
}
const __catalogCache = { version: -1, items: [] };
var allCategories = [];
function __refreshCatalog() {
    try {
        const v = __nativeCatalogVersion();
        if (v === __catalogCache.version) return;
        const c = JSON.parse(__nativeCatalogJson());
        __catalogCache.version = v;
        __catalogCache.items = c || [];
        const seen = [];
        for (const it of __catalogCache.items) if (!seen.includes(it.category)) seen.push(it.category);
        allCategories.length = 0;
        for (const key of seen) allCategories.push({ key: key });
    } catch (e) {}
}
function itemGroups(category, _layout) {
    return [{ items: __catalogCache.items.filter((c) => c.category === (category && category.key)) }];
}
function cardKey(card) { return card && card.key ? card.key : String(card && card.id !== undefined ? card.id : ""); }
function itemImage(card) { return card && card.imagePath ? card.imagePath : ""; }
function __renderWrap(viewName, propsJson) {
    __beginRender();
    let props = {};
    try { props = JSON.parse(propsJson || "{}"); } catch (e) {}
    __addPeeks(props, 0);
    __shimRoomProps(props);
    let comp = (p) => ({ __vnode: true, type: { __nativeView: viewName }, props: p });
    let found = false;
    for (const id of Object.keys(__clientMods)) {
        if (!__nativeIsModOn(id)) continue;
        const c = __clientMods[id];
        for (const change of (c.views || [])) {
            if (!change || change.kind !== "wrap" || !change.view || change.view.__nativeView !== viewName) continue;
            found = true;
            comp = change.change(comp);
        }
    }
    if (!found) return "null";
    const prev = __enter(comp);
    let out = null;
    let failed = false;
    try { out = comp(props); } catch (e) {
        failed = true;
        const key = "wrap:" + viewName;
        if (!__failedLogged.has(key)) {
            __failedLogged.add(key);
            __nativeLog("[" + key + "] " + ((e && e.message) || e));
        }
    }
    __exit(prev);
    __runEffects();
    if (failed) return "null";
    return JSON.stringify(__expand(out));
}
function __renderAdded(viewName, propsJson, kind) {
    __beginRender();
    let props = {};
    try { props = JSON.parse(propsJson || "{}"); } catch (e) {}
    __addPeeks(props, 0);
    __shimRoomProps(props);
    for (const id of Object.keys(__clientMods)) {
        if (!__nativeIsModOn(id)) continue;
        const c = __clientMods[id];
        for (const change of (c.views || [])) {
            if (!change || !change.view || change.view.__nativeView !== viewName) continue;
            if (kind) { if (change.kind !== kind) continue; }
            else if (change.kind !== "after" && change.kind !== "before") continue;
            const comp = change.added;
            if (typeof comp !== "function") continue;
            const prev = __enter(comp);
            let out = null;
            let failed = false;
            try { out = comp(props); } catch (e) {
                failed = true;
                const key = "added:" + viewName;
                if (!__failedLogged.has(key)) {
                    __failedLogged.add(key);
                    __nativeLog("[" + key + "] " + ((e && e.message) || e));
                }
            }
            __exit(prev);
            __runEffects();
            if (failed) continue;
            const expanded = __expand(out);
            if (expanded) return JSON.stringify(expanded);
        }
    }
    return "null";
}
function __renderButton(id, kind, index) {
    const c = __clientMods[id];
    const arr = c && c[kind];
    if (!arr || !arr[index]) return "null";
    return __renderComponent(arr[index], "{}");
}
function __renderDialog(id) {
    const d = __dialogs.get(id);
    if (!d || !d.content) return "null";
    return __renderComponent(d.content, "{}");
}

const __subs = new Map();
let __nextSub = 1;
var firestoreDocument = {
    userCount: "status/user_count",
    rankings: (mode) => "rankings/" + mode,
    records: (userId) => "records/" + userId,
    room: (mode, roomId) => "modes/" + mode + "/rooms/" + roomId,
    roomMessages: (mode, roomId, audience) => "modes/" + mode + "/rooms/" + roomId + "/messages/" + audience,
};
function subscribeToFirestoreDocument(path, cb) {
    const id = __nextSub++;
    __subs.set(id, cb);
    __nativeSubscribe(id, String(path));
    return () => { __subs.delete(id); __nativeUnsubscribe(id); };
}
function __deliverSub(id, json) {
    const cb = __subs.get(id);
    if (!cb) return;
    let doc = {};
    try { doc = JSON.parse(json); } catch (e) {}
    const data = { get: (k) => doc[k] };
    try { cb(data); } catch (e) {}
}
function toInteropObject(v) { return v; }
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
    std::map<std::string, ModVNode> renderCache; // vnode trees keyed by render kind+args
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
    int32_t ticket = 0;
    if (args.length() > 2) JS::ToInt32(cx, args[2], &ticket);
    if (impl && impl->host.createRoom) impl->host.createRoom(stringArg(cx, args, 0), stringArg(cx, args, 1), (int)ticket);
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

bool nativeUserId(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    // The uid travels in roomJson (userName-adjacent); expose it directly.
    auto* impl = implOf(cx);
    std::string uid;
    if (impl && impl->host.roomJson) {
        try {
            ojson j = ojson::parse(impl->host.roomJson());
            if (j.contains("userId") && j["userId"].is_string()) uid = j["userId"].get<std::string>();
        } catch (...) {
        }
    }
    JS::RootedString s(cx, JS_NewStringCopyZ(cx, uid.c_str()));
    args.rval().setString(s);
    return true;
}

bool nativeSubscribe(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    int32_t id = 0;
    if (args.length() > 0) JS::ToInt32(cx, args[0], &id);
    if (impl && impl->host.subscribe) impl->host.subscribe((int)id, stringArg(cx, args, 1));
    args.rval().setUndefined();
    return true;
}

bool nativeUnsubscribe(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    int32_t id = 0;
    if (args.length() > 0) JS::ToInt32(cx, args[0], &id);
    if (impl && impl->host.unsubscribe) impl->host.unsubscribe((int)id);
    args.rval().setUndefined();
    return true;
}

bool nativeCatalogVersion(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    long long v = (impl && impl->host.catalogVersion) ? impl->host.catalogVersion() : 0;
    args.rval().setNumber((double)v);
    return true;
}

bool nativeCatalogJson(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    std::string json = "[]";
    if (impl && impl->host.catalogJson) json = impl->host.catalogJson();
    JS::RootedString s(cx, JS_NewStringCopyZ(cx, json.c_str()));
    args.rval().setString(s);
    return true;
}

bool nativeGameText(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    std::optional<std::string> t;
    if (impl && impl->host.gameText) t = impl->host.gameText(stringArg(cx, args, 0), stringArg(cx, args, 1));
    if (t) {
        JS::RootedString s(cx, JS_NewStringCopyZ(cx, t->c_str()));
        args.rval().setString(s);
    } else {
        args.rval().setNull();
    }
    return true;
}

bool nativeOpenDialog(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    int32_t id = 0;
    if (args.length() > 0) JS::ToInt32(cx, args[0], &id);
    if (impl && impl->host.openDialog) impl->host.openDialog((int)id, stringArg(cx, args, 1));
    args.rval().setUndefined();
    return true;
}

bool nativeScheduleTimer(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    int32_t id = 0, ms = 0;
    if (args.length() > 0) JS::ToInt32(cx, args[0], &id);
    if (args.length() > 1) JS::ToInt32(cx, args[1], &ms);
    if (impl && impl->host.scheduleTimer) impl->host.scheduleTimer((int)id, (int)ms);
    args.rval().setUndefined();
    return true;
}

bool nativeCancelTimer(JSContext* cx, unsigned argc, JS::Value* vp) {
    JS::CallArgs args = JS::CallArgsFromVp(argc, vp);
    auto* impl = implOf(cx);
    int32_t id = 0;
    if (args.length() > 0) JS::ToInt32(cx, args[0], &id);
    if (impl && impl->host.cancelTimer) impl->host.cancelTimer((int)id);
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
        "StatBar", "ChatLog", "ItemBubble", "layout", "dialog", "bibleOpen", "getFirebaseUserId", "DialogButton",
        "GameModeTraining", "GameModePrivate", "GameModeDuel", "Tile", "damageMs", "darkDamageMs",
        "CurseCold", "CurseFever", "CurseHell", "CurseHeaven", "CurseFog", "CurseFlash", "CurseDream", "CurseDarkcloud",
        "subscribeToFirestoreDocument", "firestoreDocument", "toInteropObject",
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
    std::string jsx, useEffect, signal, computed, effect, untracked, useState, fragment, context, useContext;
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
    // Fragment: jsx(IDENT, ...) where IDENT is the framework's fragment
    // marker (usually "$"). It is only referenced inside components, so
    // load-time stubbing never sees it; alias it to our fragment marker.
    if (!out.jsx.empty()) {
        std::string jsxEsc;
        for (char c : out.jsx) {
            if (c == '$' || c == '^' || c == '.' || c == '*' || c == '+' || c == '?' || c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}' || c == '|' || c == '\\') jsxEsc += '\\';
            jsxEsc += c;
        }
        std::string pat = jsxEsc + "\\s*\\(\\s*([A-Za-z_$][\\w$]*)\\s*,";
        std::regex re(pat);
        std::map<std::string, int> counts;
        for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it) {
            std::string name = (*it)[1].str();
            if (usable(name)) counts[name]++;
        }
        auto score = [](const std::string& n) {
            if (n == "$" || n == "Fragment") return 3;
            if (n.size() == 1) return 2;
            return 1;
        };
        int bestScore = 0, bestCount = 0;
        for (auto& [name, n] : counts) {
            int sc = score(name);
            if (sc > bestScore || (sc == bestScore && n > bestCount)) {
                bestScore = sc;
                bestCount = n;
                out.fragment = name;
            }
        }
        if (bestScore < 2) out.fragment.clear();
    }
    // Assignments var = callee( for signal/computed detection.
    std::map<std::string, std::string> varToCallee;
    {
        static const std::regex re(R"((?:var|let|const|,|;|\n)\s*([A-Za-z_$][\w$]*)\s*=\s*([A-Za-z_$][\w$]*)\s*\()");
        for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it)
            varToCallee[(*it)[1].str()] = (*it)[2].str();
    }
    auto varMutated = [&](const std::string& v) {
        std::string needle = v + ".value";
        size_t at = seg.find(needle);
        while (at != std::string::npos) {
            size_t j = seg.find_first_not_of(" \t\r\n", at + needle.size());
            if (j != std::string::npos) {
                if (seg[j] == '=') return true;
                if (seg[j] == '+' && j + 1 < seg.size() && seg[j + 1] == '+') return true;
                if (seg[j] == '-' && j + 1 < seg.size() && seg[j + 1] == '-') return true;
            }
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
    // useState-like hooks: const [a, b] = IDENT(...) destructuring.
    {
        static const std::regex re(R"(const\s*\[[^\]]*\]\s*=\s*([A-Za-z_$][\w$]*)\s*\()");
        std::map<std::string, int> counts;
        for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it) {
            std::string name = (*it)[1].str();
            if (usable(name) && name != out.jsx) counts[name]++;
        }
        int best = 0;
        for (auto& [name, n] : counts)
            if (n > best) {
                best = n;
                out.useState = name;
            }
    }
    // Context: VAR = CALLEE(...) where VAR.Provider is used in the segment
    // (flash-2013's cost context); READER(VAR) calls are the use-context hook.
    {
        std::map<std::string, int> factoryCounts, readerCounts;
        std::vector<std::string> ctxVars;
        for (auto& [var, callee] : varToCallee) {
            if (!usable(callee) || callee == out.jsx) continue;
            if (seg.find(var + ".Provider") == std::string::npos) continue;
            factoryCounts[callee]++;
            ctxVars.push_back(var);
        }
        int best = 0;
        for (auto& [name, n] : factoryCounts)
            if (n > best) {
                best = n;
                out.context = name;
            }
        if (!out.context.empty()) {
            for (auto& var : ctxVars) {
                std::string pat = "([A-Za-z_$][\\w$]*)\\s*\\(\\s*" + var + "\\s*\\)";
                std::regex re(pat);
                for (std::sregex_iterator it(seg.begin(), seg.end(), re), end; it != end; ++it) {
                    std::string name = (*it)[1].str();
                    if (usable(name) && name != out.context && name != out.jsx) readerCounts[name]++;
                }
            }
            best = 0;
            for (auto& [name, n] : readerCounts)
                if (n > best) {
                    best = n;
                    out.useContext = name;
                }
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
    line(a.useState, "useState");
    line(a.context, "__createContext");
    line(a.useContext, "__useContext");
    if (!a.fragment.empty()) out += "var " + a.fragment + " = \"__fragment__\";\n";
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
        {"__nativeCreateRoom", nativeCreateRoom, 3},
        {"__nativeOpenMode", nativeOpenMode, 2},
        {"__nativeUserId", nativeUserId, 0},
        {"__nativeCatalogVersion", nativeCatalogVersion, 0},
        {"__nativeCatalogJson", nativeCatalogJson, 0},
        {"__nativeGameText", nativeGameText, 2},
        {"__nativeOpenDialog", nativeOpenDialog, 2},
        {"__nativeScheduleTimer", nativeScheduleTimer, 2},
        {"__nativeCancelTimer", nativeCancelTimer, 1},
        {"__nativeSubscribe", nativeSubscribe, 2},
        {"__nativeUnsubscribe", nativeUnsubscribe, 1},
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
    impl.renderCache.clear();
    static const std::regex notDefinedRe(R"(([A-Za-z_$][\w$]*) is not defined)");
    for (const std::string& id : modIds) {
        std::string segment = extractModSegments(js, id);
        if (segment.empty()) segment = extractClientSegment(js, id);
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
            if (j.contains("viewNames") && j["viewNames"].is_array())
                for (auto& v : j["viewNames"])
                    if (v.is_string()) info.viewNames.push_back(v.get<std::string>());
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
    std::string key = "bible\n" + id + "\n" + name;
    auto it = impl_->renderCache.find(key);
    if (it != impl_->renderCache.end()) return it->second;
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
    impl_->renderCache[key] = node;
    return node;
}

ModVNode ModRuntime::renderScreen(const std::string& id, const std::string& screen, const std::string& propsJson) {
    if (!available()) return ModVNode{};
    std::string key = "screen\n" + id + "\n" + screen + "\n" + propsJson;
    auto cit = impl_->renderCache.find(key);
    if (cit != impl_->renderCache.end()) return cit->second;
    std::string json;
    static const bool debugViews = getenv("GODFIELD_DEBUG_MODVIEWS") != nullptr;
    if (!impl_->eval("__renderScreen(" + jsStringLiteral(id) + ", " + jsStringLiteral(screen) + ", " + jsStringLiteral(propsJson) + ")",
                     "modhost-render.js", &json) ||
        json == "null" || json == "undefined")
        return ModVNode{};
    if (debugViews) fprintf(stderr, "mods[view] %s/%s: %.3000s\n", id.c_str(), screen.c_str(), json.c_str());
    try {
        ModVNode node = vnodeFromJson(ojson::parse(json));
        impl_->renderCache[key] = node;
        return node;
    } catch (...) {
        return ModVNode{};
    }
}

ModVNode ModRuntime::renderDialog(int dialogId) {
    if (!available()) return ModVNode{};
    std::string key = "dialog\n" + std::to_string(dialogId);
    auto cit = impl_->renderCache.find(key);
    if (cit != impl_->renderCache.end()) return cit->second;
    std::string json;
    static const bool debugViews = getenv("GODFIELD_DEBUG_MODVIEWS") != nullptr;
    if (!impl_->eval("__renderDialog(" + std::to_string(dialogId) + ")", "modhost-render.js", &json) || json == "null" ||
        json == "undefined")
        return ModVNode{};
    if (debugViews) fprintf(stderr, "mods[view] dialog %d: %.3000s\n", dialogId, json.c_str());
    try {
        ModVNode node = vnodeFromJson(ojson::parse(json));
        impl_->renderCache[key] = node;
        return node;
    } catch (...) {
        return ModVNode{};
    }
}

std::vector<ModVNode> ModRuntime::renderButtons(const std::string& kind) {
    std::vector<ModVNode> out;
    if (!available()) return out;
    for (auto& id : impl_->loadOrder) {
        auto* inf = info(id);
        if (!inf) continue;
        if (impl_->host.isModOn && !impl_->host.isModOn(id)) continue;
        int count = kind == "roomButtons" ? inf->roomButtons : inf->barButtons;
        for (int i = 0; i < count; i++) {
            std::string bkey = "button\n" + id + "\n" + kind + "\n" + std::to_string(i);
            auto cit = impl_->renderCache.find(bkey);
            if (cit != impl_->renderCache.end()) {
                out.push_back(cit->second);
                continue;
            }
            std::string json;
            std::string call = "__renderButton(" + jsStringLiteral(id) + ", " + jsStringLiteral(kind) + ", " + std::to_string(i) + ")";
            if (!impl_->eval(call, "modhost-render.js", &json) || json == "null" || json == "undefined") continue;
            if (getenv("GODFIELD_DEBUG_MODVIEWS")) fprintf(stderr, "mods[view] button %s/%s[%d]: %.1500s\n", id.c_str(), kind.c_str(), i, json.c_str());
            try {
                ModVNode node = vnodeFromJson(ojson::parse(json));
                if (!node.type.empty()) {
                    impl_->renderCache[bkey] = node;
                    out.push_back(node);
                }
            } catch (...) {
            }
        }
    }
    return out;
}

ModVNode ModRuntime::renderAdded(const std::string& viewName, const std::string& propsJson, const std::string& kind) {
    if (!available()) return ModVNode{};
    std::string key = "added\n" + viewName + "\n" + kind + "\n" + propsJson;
    auto cit = impl_->renderCache.find(key);
    if (cit != impl_->renderCache.end()) return cit->second;
    std::string json;
    std::string call = "__renderAdded(" + jsStringLiteral(viewName) + ", " + jsStringLiteral(propsJson) + ", " + jsStringLiteral(kind) + ")";
    if (!impl_->eval(call, "modhost-render.js", &json) || json == "null" || json == "undefined") {
        impl_->renderCache[key] = ModVNode{};
        return ModVNode{};
    }
    if (getenv("GODFIELD_DEBUG_MODVIEWS")) fprintf(stderr, "mods[view] added %s: %.800s\n", viewName.c_str(), json.c_str());
    try {
        ModVNode node = vnodeFromJson(ojson::parse(json));
        impl_->renderCache[key] = node;
        return node;
    } catch (...) {
        return ModVNode{};
    }
}

ModVNode ModRuntime::renderWrap(const std::string& viewName, const std::string& propsJson) {
    if (!available() || !hasWrap(viewName)) return ModVNode{};
    std::string key = "wrap\n" + viewName + "\n" + propsJson;
    auto cit = impl_->renderCache.find(key);
    if (cit != impl_->renderCache.end()) return cit->second;
    std::string json;
    std::string call = "__renderWrap(" + jsStringLiteral(viewName) + ", " + jsStringLiteral(propsJson) + ")";
    if (!impl_->eval(call, "modhost-render.js", &json) || json == "null" || json == "undefined") {
        impl_->renderCache[key] = ModVNode{};
        return ModVNode{};
    }
    if (getenv("GODFIELD_DEBUG_MODVIEWS")) fprintf(stderr, "mods[view] wrap %s: %.300s\n", viewName.c_str(), json.c_str());
    try {
        ModVNode node = vnodeFromJson(ojson::parse(json));
        impl_->renderCache[key] = node;
        return node;
    } catch (...) {
        return ModVNode{};
    }
}

bool ModRuntime::hasWrap(const std::string& viewName) const {
    if (!impl_) return false;
    for (auto& id : impl_->loadOrder) {
        auto* inf = info(id);
        if (inf && std::find(inf->viewNames.begin(), inf->viewNames.end(), viewName) != inf->viewNames.end()) return true;
    }
    return false;
}

bool ModRuntime::hasScreen(const std::string& id, const std::string& name) const {
    auto* inf = info(id);
    return inf && std::find(inf->screens.begin(), inf->screens.end(), name) != inf->screens.end();
}

void ModRuntime::deliverSubscription(int subId, const std::string& json) {
    if (!available()) return;
    std::string out;
    impl_->eval("__deliverSub(" + std::to_string(subId) + ", " + jsStringLiteral(json) + ")", "modhost-sub.js", &out);
    impl_->renderCache.clear();
}

void ModRuntime::fireTimer(int timerId) {
    if (!available()) return;
    std::string out;
    impl_->eval("__fireTimer(" + std::to_string(timerId) + ")", "modhost-timer.js", &out);
    impl_->renderCache.clear();
}

void ModRuntime::syncDialogClosed() {
    if (!available()) return;
    std::string out;
    impl_->eval("__syncDialogClosed()", "modhost-dialog.js", &out);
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
    bool ok = impl_->eval("__invokeAction(" + std::to_string(actionId) + ")", "modhost-invoke.js", &out);
    impl_->renderCache.clear();
    return ok;
}

bool ModRuntime::invokeInput(int actionId, const std::string& value) {
    if (!available() || actionId < 0) return false;
    std::string out;
    bool ok = impl_->eval("__invokeInput(" + std::to_string(actionId) + ", " + jsStringLiteral(value) + ")", "modhost-invoke.js", &out);
    impl_->renderCache.clear();
    return ok;
}

void ModRuntime::resolveTicket(int ticket, const std::string& json) {
    if (!available()) return;
    std::string out;
    impl_->eval("__resolveTicketJson(" + std::to_string(ticket) + ", " + jsStringLiteral(json) + ")", "modhost-ticket.js", &out);
    impl_->renderCache.clear();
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
