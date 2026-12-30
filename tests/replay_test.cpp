// Regression tests for replay file loading.
//
// Covers both replay shapes the client must accept:
//   - the web client's export ({format:1, id, mode, updates:[GameState...]})
//     — see the two real fixtures in replays/, captured from a Dogfield
//     instance, which previously failed to load at all;
//   - our own native saves ({format:"godfield-replay", snapshots:[...]}).
// Parsing goes through parseReplayFrames + decodeGameState (the exact code
// App::playReplayFile uses), so a format regression fails here in CI
// instead of as a user-reported "replay won't open".
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "game/model.h"

using namespace gf;

static int failures = 0;

static void check(bool cond, const std::string& what) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", what.c_str());
        failures++;
    }
}

static ojson readJson(const std::string& path) {
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ojson::parse(ss.str());
}

static void checkWebReplay(const std::string& path, int expectedFrames, int expectedEvents, int expectedLastGf,
                           const std::string& expectedSelf, const std::string& expectedFirstSelfName) {
    ojson doc;
    try {
        doc = readJson(path);
    } catch (...) {
        check(false, path + ": fixture parses as JSON");
        return;
    }
    ReplayFrames replay;
    check(parseReplayFrames(doc, replay), path + ": parseReplayFrames accepts web format");
    check(replay.webFormat, path + ": detected as web format");
    check(replay.mode == "training", path + ": mode is training");
    check((int)replay.frames.size() == expectedFrames, path + ": frame count");

    std::string self = pickReplaySelfUid(replay.frames[0], "someone-else");
    check(self == expectedSelf, path + ": self uid is the human player");

    int totalEvents = 0;
    int prevUpdateCount = 0;
    for (auto& frame : replay.frames) {
        GameState g = decodeGameState(frame);
        check(g.updateCount > prevUpdateCount, path + ": updateCount strictly increasing");
        prevUpdateCount = g.updateCount;
        check(g.players.size() == 2, path + ": two players decode");
        for (auto& ev : g.events) {
            check(!ev.action.empty(), path + ": every event has an action");
            totalEvents++;
        }
    }
    check(totalEvents == expectedEvents, path + ": total event count");
    GameState first = decodeGameState(replay.frames[0]);
    check(first.players.size() == 2, path + ": first frame players");
    bool selfNameOk = false;
    for (auto& p : first.players)
        if (p.userId && *p.userId == expectedSelf) selfNameOk = p.name == expectedFirstSelfName;
    check(selfNameOk, path + ": self player name");
    GameState last = decodeGameState(replay.frames.back());
    check(last.isOver, path + ": last frame is over");
    check(last.gf == expectedLastGf, path + ": last gf");
}

static void checkNativeShape() {
    ojson frame = ojson::object();
    frame["players"] = ojson::array();
    ojson p = ojson::object();
    p["id"] = 1;
    p["userId"] = "u1";
    p["name"] = "Solo";
    p["hp"] = 40;
    p["mp"] = 10;
    p["cp"] = 20;
    frame["players"].push_back(p);
    frame["gf"] = 1;
    frame["updateCount"] = 1;
    frame["events"] = ojson::array();
    ojson ev = ojson::object();
    ev["action"] = "startGame";
    frame["events"].push_back(ev);

    ojson doc = ojson::object();
    doc["format"] = "godfield-replay";
    doc["version"] = 1;
    doc["mode"] = "training";
    doc["selfUserId"] = "u1";
    doc["snapshots"] = ojson::array({frame, frame});

    ReplayFrames replay;
    check(parseReplayFrames(doc, replay), "native format accepted");
    check(!replay.webFormat, "native format not flagged web");
    check(replay.frames.size() == 2, "native frame count");
    GameState g = decodeGameState(replay.frames[1]);
    check(g.players.size() == 1 && g.events.size() == 1 && g.events[0].action == "startGame", "native frame decodes");
}

static void checkRejected(const ojson& doc, const std::string& what) {
    ReplayFrames replay;
    check(!parseReplayFrames(doc, replay), what);
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "replays";
    checkWebReplay(dir + "/god-field-2026-12-29-7ivJIH.json", 52, 371, 58, "player-2", "Lev");
    checkWebReplay(dir + "/god-field-2026-12-29-8iQJmQ.json", 11, 82, 15, "player-1", "Lev");
    checkNativeShape();

    checkRejected(ojson::object(), "empty object rejected");
    checkRejected(ojson::array(), "non-object rejected");
    {
        ojson doc = ojson::object();
        doc["updates"] = ojson::array();
        checkRejected(doc, "empty updates rejected");
    }
    {
        ojson doc = ojson::object();
        doc["updates"] = ojson::array({42});
        checkRejected(doc, "non-object frame rejected");
    }
    {
        ojson doc = ojson::object();
        doc["snapshots"] = "nope";
        checkRejected(doc, "non-array snapshots rejected");
    }
    {
        // Preferred uid wins over first-with-uid ordering.
        ojson frame = ojson::object();
        frame["players"] = ojson::array();
        ojson a = ojson::object();
        a["userId"] = "first";
        ojson b = ojson::object();
        b["userId"] = "second";
        frame["players"].push_back(a);
        frame["players"].push_back(b);
        check(pickReplaySelfUid(frame, "second") == "second", "preferred uid wins");
        check(pickReplaySelfUid(frame, "nobody") == "first", "first userId fallback");
        check(pickReplaySelfUid(ojson::object(), "nobody") == "nobody", "no players falls back to preferred");
    }

    if (failures > 0) {
        fprintf(stderr, "replay_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("replay_test: all checks passed\n");
    return 0;
}
