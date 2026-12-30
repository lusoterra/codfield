#pragma once
#include <functional>
#include <string>
#include <vector>

#include "net/http.h"
#include "platform.h"

namespace gf {

using JsonCallback = std::function<void(bool ok, const ojson& data, const std::string& error)>;

class ApiClient {
 public:
  void configure(Network* net, ServerEntry server);
  const ServerEntry& server() const { return server_; }
  bool isOfficial() const { return server_.official; }
  std::string base() const { return server_.url; }
  const Identity& identity() const { return identity_; }
  bool hasIdentity() const { return identity_.valid(); }

  // Validates the stored identity, creating a local account / signing in anonymously to Firebase if needed.
  void ensureAuth(std::function<void(bool ok, const std::string& error)> cb);
  // Re-validates (and if rejected, replaces) the identity - used to recover
  // automatically after a server restart invalidates the session. Coalesced:
  // concurrent callers share one re-authentication.
  void reauthenticate(std::function<void(bool ok)> done);
  // Deletes the current account (official: Firebase accounts:delete; custom
  // server: DELETE /api/auth) and clears the stored identity on success.
  void deleteAccount(std::function<void(bool ok, const std::string& error)> cb);
  // Stores an imported identity for the given server URL (the same file the
  // normal sign-in flow uses), and adopts it when it is the current server.
  void importIdentity(const Identity& id, const std::string& serverUrl);
  void getDoc(const std::string& path, JsonCallback cb);
  void callFunction(const std::string& action, const ojson& payload, JsonCallback cb);
  int watchDoc(const std::string& path, std::function<void(const ojson&)> onData, std::function<void(long)> onStatus = nullptr);
  void unwatch(int id);
  void fetchText(const std::string& path, std::function<void(int status, const std::string& body)> cb);
  void fetchMods(std::function<void(int status, const std::string& body, const std::string& etag)> cb);
  // HEAD /mods.json: reports the server's current mods ETag (the web client
  // reloads when it differs from the one its page started with).
  void fetchModsVersion(std::function<void(int status, const std::string& etag)> cb);
  // GET /api/replays/<id> on custom servers (the replays mod's file route):
  // cb(ok, body) with the replay JSON document as served.
  void fetchReplay(const std::string& id, std::function<void(bool ok, const std::string& body)> cb);

  // Drives polling-based watches on the official backend. Call once per frame on the main thread.
  void poll(uint64_t nowMs);

  // Switches to another server, setting the stored identity for it.
  void setServer(ServerEntry server);
  std::string currentUrl() const { return url_; }

 private:
  struct PollWatch {
    int id = 0;
    std::string path;
    int intervalMs = 1500;
    std::function<void(const ojson&)> onData;
    std::function<void(long)> onStatus;
    std::string lastSig;
    bool inFlight = false;
    uint64_t nextDue = 0;
    long lastStatus = 0; // last status delivered to onStatus (0 = none yet)
  };
  struct AuthWaiter { std::function<void(bool, const std::string&)> cb; };

  std::vector<std::string> authHeaders() const;
  void ensureOfficialToken(std::function<void(bool, const std::string&)> cb);
  void finishOfficialAuth(bool ok, const std::string& err);
  void officialSignUp(std::function<void(bool, const std::string&)> done);
  void officialRequest(std::string method, std::string url, std::string body, std::vector<std::string> headers,
                       JsonCallback cb, bool canRetry);
  void officialGetDoc(const std::string& path, JsonCallback cb, bool canRetry);
  static ojson decodeFirestoreValue(const ojson& v);
  static ojson decodeFirestoreDocument(const ojson& doc);
  static std::string firestoreDocUrl(const std::string& path);
  static std::vector<std::string> browserHeaders(bool json);

  Network* net_ = nullptr;
  ServerEntry server_;
  std::string url_;
  Identity identity_;

  bool officialRefreshing_ = false;
  // Bumped on every server switch; async completions captured against an old
  // generation must not touch identity/url_ or fire success continuations.
  uint64_t generation_ = 0;
  bool reauthInFlight_ = false;
  std::vector<std::function<void(bool)>> reauthWaiters_;
  std::vector<AuthWaiter> authWaiters_;
  std::vector<PollWatch> polls_;
  int nextWatchId_ = 1;
};

} // namespace gf
