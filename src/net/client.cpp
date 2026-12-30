#include "net/client.h"

#include <algorithm>

#include "util.h"

namespace gf {

// Public Firebase project identifiers used by the official website (also documented by the
// God-Field/Dogfield-vita reimplementation). Only anonymous sign-in and normal training
// game actions are used by this client.
// NOTE: the "API key" below is a public project identifier, not a secret credential -
// Firebase web API keys ship in every client bundle (godfield.net's own JS contains
// this key) and are meant to be embedded; access is controlled by API restrictions and
// Firestore rules server-side. Secret scanners flagging it are false positives.
static constexpr const char* kFbApiKey = "AIzaSyCBvMvZkHymK04BfEaERtbmELhyL8-mtAg";
static constexpr const char* kFbProject = "godfield";
static constexpr const char* kFbIdentity = "https://identitytoolkit.googleapis.com/v1";
static constexpr const char* kFbSecureToken = "https://securetoken.googleapis.com/v1";
static constexpr const char* kFbFunctions = "https://asia-northeast1-godfield.cloudfunctions.net";
static constexpr const char* kFbValidation = "boAeyUjOFfkgf0XnDp141HVmZkM=";
static constexpr const char* kFbUserAgent = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/153.0.0.0 Safari/537.36";
static constexpr const char* kFbClient = "eyJ2ZXJzaW9uIjoyLCJoZWFydGJlYXRzIjpbeyJhZ2VudCI6ImZpcmUtY29yZS8wLjE2LjQgZmlyZS1jb3JlLWVzbTIwMjAvMC4xNi40IGZpcmUtanMvIGZpcmUtanMtYWxsLWNkbi8xMy4xLjAgZmlyZS1hdXRoLzEuMTMuOCBmaXJlLWF1dGgtZXNtMjAyMC8xLjEzLjggZmlyZS1mc3QvNC4xOS4wIGZpcmUtZnN0LWVzbTIwMjAvNC4xOS4wIiwiZGF0ZXMiOlsiMjAyNi0xMS0wNSJdfV19";

void ApiClient::configure(Network* net, ServerEntry server) {
  net_ = net;
  setServer(std::move(server));
}

void ApiClient::setServer(ServerEntry server) {
  generation_++;
  server_ = std::move(server);
  server_.url = normalizeUrl(server_.url);
  url_ = server_.url;
  identity_ = loadIdentity(url_);
  officialRefreshing_ = false;
  // Fail coalesced auth waiters instead of dropping them silently; in-flight
  // completions from the old generation check generation_ before acting.
  auto waiters = std::move(authWaiters_);
  authWaiters_.clear();
  for (auto& w : waiters) {
    if (!w.cb) continue;
    try { w.cb(false, "superseded by server switch"); } catch (...) {}
  }
  reauthInFlight_ = false;
  auto rwaiters = std::move(reauthWaiters_);
  reauthWaiters_.clear();
  for (auto& w : rwaiters) {
    if (!w) continue;
    try { w(false); } catch (...) {}
  }
  polls_.clear();
}

void ApiClient::reauthenticate(std::function<void(bool)> done) {
  if (server_.official) {
    ensureOfficialToken([done](bool ok, const std::string&) { if (done) done(ok); });
    return;
  }
  if (reauthInFlight_) {
    reauthWaiters_.push_back(std::move(done));
    return;
  }
  reauthInFlight_ = true;
  uint64_t gen = generation_;
  ensureAuth([this, gen, done](bool ok, const std::string&) {
    if (gen != generation_) { if (done) done(false); return; }
    reauthInFlight_ = false;
    auto waiters = std::move(reauthWaiters_);
    reauthWaiters_.clear();
    if (done) { try { done(ok); } catch (...) {} }
    for (auto& w : waiters) {
      if (!w) continue;
      try { w(ok); } catch (...) {}
    }
  });
}

std::vector<std::string> ApiClient::authHeaders() const {
  std::vector<std::string> h;
  if (identity_.valid()) h.push_back("Authorization: Bearer " + identity_.token);
  return h;
}

std::vector<std::string> ApiClient::browserHeaders(bool json) {
  std::vector<std::string> h = {
    "Accept: */*",
    "Origin: https://godfield.net",
    "Referer: https://godfield.net/",
    std::string("User-Agent: ") + kFbUserAgent,
    "X-Browser-Channel: stable",
    "X-Browser-Copyright: Copyright 2026 Google LLC. All Rights Reserved.",
    std::string("X-Browser-Validation: ") + kFbValidation,
    "X-Browser-Year: 2026",
    "X-Client-Version: Chrome/JsCore/13.1.0/FirebaseCore-web",
    std::string("X-Firebase-Client: ") + kFbClient,
  };
  if (json) h.push_back("Content-Type: application/json");
  return h;
}

// ---------------------------------------------------------------- official backend

void ApiClient::finishOfficialAuth(bool ok, const std::string& err) {
  officialRefreshing_ = false;
  if (ok && identity_.valid()) saveIdentity(url_, identity_);
  auto waiters = std::move(authWaiters_);
  authWaiters_.clear();
  for (auto& w : waiters) {
    if (!w.cb) continue;
    try { w.cb(ok, err); } catch (...) {} // one bad waiter must not strand the rest
  }
}

void ApiClient::officialSignUp(std::function<void(bool, const std::string&)> done) {
  uint64_t gen = generation_;
  std::string url = std::string(kFbIdentity) + "/accounts:signUp?key=" + kFbApiKey;
  net_->request("POST", url, "{\"returnSecureToken\":true}", browserHeaders(true), [this, gen, done](HttpResult res) {
    if (gen != generation_) { done(false, "superseded by server switch"); return; }
    if (!res.ok()) {
      done(false, res.error.empty() ? ("Sign-up HTTP " + std::to_string(res.status)) : res.error);
      return;
    }
    try {
      ojson j = ojson::parse(res.body);
      Identity id;
      id.uid = j.value("localId", std::string());
      id.token = j.value("idToken", std::string());
      id.refresh = j.value("refreshToken", std::string());
      uint64_t lifetime = 3600;
      if (j.contains("expiresIn")) {
        if (j["expiresIn"].is_string()) lifetime = std::strtoull(j["expiresIn"].get<std::string>().c_str(), nullptr, 10);
        else if (j["expiresIn"].is_number()) lifetime = (uint64_t)j["expiresIn"].get<double>();
      }
      id.expiresAt = nowMs() + lifetime * 1000ULL;
      if (id.uid.empty() || id.token.empty()) { done(false, "invalid sign-up response"); return; }
      identity_ = id;
      done(true, "");
    } catch (const std::exception& e) {
      done(false, std::string("invalid sign-up JSON: ") + e.what());
    }
  });
}

void ApiClient::ensureOfficialToken(std::function<void(bool, const std::string&)> cb) {
  uint64_t gen = generation_;
  uint64_t now = nowMs();
  if (identity_.valid() && identity_.expiresAt > 0 && now + 60000ULL < identity_.expiresAt) {
    cb(true, "");
    return;
  }
  if (officialRefreshing_) {
    authWaiters_.push_back(AuthWaiter{cb});
    return;
  }
  officialRefreshing_ = true;
  auto done = [this, gen, cb](bool ok, const std::string& err) {
    if (gen != generation_) { cb(false, "superseded by server switch"); return; }
    if (ok) { finishOfficialAuth(true, ""); cb(true, ""); }
    else { finishOfficialAuth(false, err); cb(false, err); }
  };
  if (!identity_.refresh.empty()) {
    std::string url = std::string(kFbSecureToken) + "/token?key=" + kFbApiKey;
    std::string body = "grant_type=refresh_token&refresh_token=" + urlEncode(identity_.refresh);
    auto headers = browserHeaders(false);
    headers.push_back("Content-Type: application/x-www-form-urlencoded");
    net_->request("POST", url, body, headers, [this, gen, done](HttpResult res) {
      if (gen != generation_) { done(false, "superseded by server switch"); return; }
      if (res.ok()) {
        try {
          ojson j = ojson::parse(res.body);
          std::string token = j.value("id_token", std::string());
          std::string refresh = j.value("refresh_token", identity_.refresh);
          std::string uid = j.value("user_id", identity_.uid);
          uint64_t lifetime = 3600;
          if (j.contains("expires_in")) {
            if (j["expires_in"].is_string()) lifetime = std::strtoull(j["expires_in"].get<std::string>().c_str(), nullptr, 10);
            else if (j["expires_in"].is_number()) lifetime = (uint64_t)j["expires_in"].get<double>();
          }
          if (token.empty() || uid.empty()) { done(false, "invalid refresh response"); return; }
          identity_.uid = uid;
          identity_.token = token;
          identity_.refresh = refresh;
          identity_.expiresAt = nowMs() + lifetime * 1000ULL;
          done(true, "");
        } catch (const std::exception& e) {
          done(false, std::string("invalid refresh JSON: ") + e.what());
        }
        return;
      }
      // Only 400/401/403 mean the account itself was refused (matching the
      // Vita/3DS clients); other failures (404/429/network) keep the account.
      bool refused = res.status >= 400 && res.status < 404;
      if (refused) {
        // The saved account is gone or refused: create a fresh anonymous account once.
        identity_ = {};
        clearIdentity(url_);
        officialSignUp(done);
      } else {
        done(false, res.error.empty() ? ("Refresh HTTP " + std::to_string(res.status)) : res.error);
      }
    });
    return;
  }
  officialSignUp(done);
}

void ApiClient::officialRequest(std::string method, std::string url, std::string body, std::vector<std::string> headers,
                                JsonCallback cb, bool canRetry) {
  uint64_t gen = generation_;
  ensureOfficialToken([this, gen, method, url, body, headers, cb, canRetry](bool ok, const std::string& err) {
    if (!ok) { cb(false, ojson(), err); return; }
    if (gen != generation_) { cb(false, ojson(), "superseded by server switch"); return; }
    auto hs = headers;
    hs.push_back("Authorization: Bearer " + identity_.token);
    net_->request(method, url, body, hs, [this, gen, method, url, body, headers, cb, canRetry](HttpResult res) {
      if (gen != generation_) { cb(false, ojson(), "superseded by server switch"); return; }
      if (res.status == 401 && canRetry) {
        identity_.expiresAt = 1; // force a token refresh
        officialRequest(method, url, body, headers, cb, false);
        return;
      }
      if (!res.ok()) {
        std::string msg = res.error.empty() ? ("HTTP " + std::to_string(res.status)) : res.error;
        if (res.status >= 400 && !res.body.empty()) msg = res.body;
        cb(false, ojson(), msg);
        return;
      }
      try {
        ojson j = res.body.empty() ? ojson::object() : ojson::parse(res.body);
        cb(true, j, "");
      } catch (const std::exception& e) {
        cb(false, ojson(), std::string("bad JSON: ") + e.what());
      }
    });
  });
}

ojson ApiClient::decodeFirestoreValue(const ojson& val) {
  if (!val.is_object()) return val;
  for (auto it = val.begin(); it != val.end(); ++it) {
    const std::string& k = it.key();
    if (k == "nullValue") return nullptr;
    if (k == "booleanValue" || k == "doubleValue" || k == "timestampValue" || k == "stringValue" ||
        k == "bytesValue" || k == "referenceValue" || k == "geoPointValue") return it.value();
    if (k == "integerValue") {
      if (it.value().is_string()) {
        try { return (long long)std::stoll(it.value().get<std::string>()); } catch (...) { return 0; }
      }
      return it.value();
    }
    if (k == "arrayValue") {
      ojson arr = ojson::array();
      if (it.value().is_object() && it.value().contains("values") && it.value()["values"].is_array()) {
        for (auto& item : it.value()["values"]) arr.push_back(decodeFirestoreValue(item));
      }
      return arr;
    }
    if (k == "mapValue") {
      ojson obj = ojson::object();
      if (it.value().is_object() && it.value().contains("fields") && it.value()["fields"].is_object()) {
        for (auto fit = it.value()["fields"].begin(); fit != it.value()["fields"].end(); ++fit) {
          obj[fit.key()] = decodeFirestoreValue(fit.value());
        }
      }
      return obj;
    }
  }
  return val;
}

ojson ApiClient::decodeFirestoreDocument(const ojson& doc) {
  ojson out = ojson::object();
  if (!doc.is_object()) return out;
  if (doc.contains("fields") && doc["fields"].is_object()) {
    for (auto it = doc["fields"].begin(); it != doc["fields"].end(); ++it) out[it.key()] = decodeFirestoreValue(it.value());
  }
  if (doc.contains("updateTime")) out["__documentUpdateTime"] = doc["updateTime"];
  return out;
}

std::string ApiClient::firestoreDocUrl(const std::string& path) {
  std::string encoded;
  size_t start = 0;
  while (start <= path.size()) {
    size_t slash = path.find('/', start);
    std::string seg = slash == std::string::npos ? path.substr(start) : path.substr(start, slash - start);
    if (!encoded.empty()) encoded += "/";
    encoded += urlEncode(seg);
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  return std::string("https://firestore.googleapis.com/v1/projects/") + kFbProject + "/databases/(default)/documents/" + encoded;
}

void ApiClient::officialGetDoc(const std::string& path, JsonCallback cb, bool canRetry) {
  uint64_t gen = generation_;
  ensureOfficialToken([this, gen, path, cb, canRetry](bool ok, const std::string& err) {
    if (!ok) { cb(false, ojson(), err); return; }
    if (gen != generation_) { cb(false, ojson(), "superseded by server switch"); return; }
    std::string url = firestoreDocUrl(path);
    auto headers = std::vector<std::string>{"Authorization: Bearer " + identity_.token};
    net_->request("GET", url, "", headers, [this, gen, path, cb, canRetry](HttpResult res) {
      if (gen != generation_) { cb(false, ojson(), "superseded by server switch"); return; }
      if (res.status == 401 && canRetry) {
        identity_.expiresAt = 1;
        officialGetDoc(path, cb, false);
        return;
      }
      if (res.status == 404) { cb(true, ojson::object(), ""); return; }
      if (!res.ok()) {
        cb(false, ojson(), res.error.empty() ? ("Firestore HTTP " + std::to_string(res.status)) : res.error);
        return;
      }
      try {
        ojson j = ojson::parse(res.body);
        cb(true, decodeFirestoreDocument(j), "");
      } catch (const std::exception& e) {
        cb(false, ojson(), std::string("bad Firestore JSON: ") + e.what());
      }
    });
  });
}

// ---------------------------------------------------------------- public API

void ApiClient::ensureAuth(std::function<void(bool, const std::string&)> cb) {
  if (server_.official) {
    ensureOfficialToken(std::move(cb));
    return;
  }
  uint64_t gen = generation_;
  auto validate = [this, gen, cb](const Identity& id, bool created) {
    if (gen != generation_) { cb(false, "superseded by server switch"); return; }
    if (!id.valid()) { cb(false, "authentication failed"); return; }
    auto headers = std::vector<std::string>{"Authorization: Bearer " + id.token};
    net_->request("GET", url_ + "/api/doc?path=status/user_count", "", headers, [this, gen, cb, id, created](HttpResult res) {
      if (gen != generation_) { cb(false, "superseded by server switch"); return; }
      if (res.status == 403 || res.status == 401) {
        if (created) { cb(false, "authentication rejected"); return; }
        identity_ = {};
        clearIdentity(url_);
        ensureAuth(cb);
        return;
      }
      if (!res.ok()) { cb(false, res.error.empty() ? ("HTTP " + std::to_string(res.status)) : res.error); return; }
      identity_ = id;
      saveIdentity(url_, id);
      cb(true, "");
    });
  };
  if (identity_.valid()) {
    validate(identity_, false);
    return;
  }
  net_->request("POST", url_ + "/api/auth", "{}", {"Content-Type: application/json"}, [this, gen, cb, validate](HttpResult res) mutable {
    if (gen != generation_) { cb(false, "superseded by server switch"); return; }
    if (!res.ok()) { cb(false, res.error.empty() ? ("HTTP " + std::to_string(res.status)) : res.error); return; }
    try {
      ojson j = ojson::parse(res.body);
      Identity id{j.value("uid", std::string()), j.value("token", std::string())};
      validate(id, true);
    } catch (const std::exception& e) {
      cb(false, std::string("bad auth response: ") + e.what());
    }
  });
}

void ApiClient::deleteAccount(std::function<void(bool, const std::string&)> cb) {
  uint64_t gen = generation_;
  auto done = [this, gen, cb](bool ok, const std::string& err) {
    if (gen != generation_) { if (cb) cb(false, "superseded by server switch"); return; }
    if (ok) {
      identity_ = {};
      clearIdentity(url_);
      officialRefreshing_ = false;
    }
    if (cb) cb(ok, err);
  };
  if (server_.official) {
    if (!identity_.valid()) { done(true, ""); return; }
    std::string url = std::string(kFbIdentity) + "/accounts:delete?key=" + kFbApiKey;
    std::string body = ojson{{"idToken", identity_.token}}.dump();
    net_->request("POST", url, body, browserHeaders(true), [done](HttpResult res) {
      if (res.ok() || res.status == 400) done(true, "");
      else done(false, res.error.empty() ? ("HTTP " + std::to_string(res.status)) : res.error);
    });
    return;
  }
  net_->request("DELETE", url_ + "/api/auth", "", authHeaders(), [done](HttpResult res) {
    if (res.ok() || res.status == 401 || res.status == 403) done(true, "");
    else done(false, res.error.empty() ? ("HTTP " + std::to_string(res.status)) : res.error);
  });
}

void ApiClient::importIdentity(const Identity& id, const std::string& serverUrl) {
  saveIdentity(serverUrl, id);
  if (normalizeUrl(serverUrl) == url_) identity_ = id;
}

void ApiClient::getDoc(const std::string& path, JsonCallback cb) {
  if (server_.official) {
    officialGetDoc(path, cb, true);
    return;
  }
  uint64_t gen = generation_;
  auto attempt = std::make_shared<std::function<void(bool)>>();
  // finish() breaks the attempt self-cycle before invoking the callback.
  auto finish = [attempt, cb](bool ok, const ojson& j, const std::string& e) {
    *attempt = nullptr;
    if (cb) cb(ok, j, e);
  };
  *attempt = [this, gen, path, cb, finish, attempt](bool retried) {
    net_->request("GET", url_ + "/api/doc?path=" + urlEncode(path), "", authHeaders(), [this, gen, path, cb, finish, retried, attempt](HttpResult res) {
      if (gen != generation_) { finish(false, ojson(), "superseded by server switch"); return; }
      if ((res.status == 401 || res.status == 403) && !retried) {
        // Session died (e.g. server restarted): re-authenticate and retry once.
        reauthenticate([this, gen, finish, attempt](bool ok) {
          if (gen != generation_) { finish(false, ojson(), "superseded by server switch"); return; }
          if (!ok) { finish(false, ojson(), "HTTP 403"); return; }
          (*attempt)(true);
        });
        return;
      }
      if (!res.ok()) {
        finish(false, ojson(), res.error.empty() ? ("HTTP " + std::to_string(res.status)) : res.error);
        return;
      }
      try {
        ojson j = res.body.empty() ? ojson() : ojson::parse(res.body);
        finish(true, j, "");
      } catch (const std::exception& e) {
        finish(false, ojson(), std::string("bad JSON: ") + e.what());
      }
    });
  };
  (*attempt)(false);
}

void ApiClient::callFunction(const std::string& action, const ojson& payload, JsonCallback cb) {
  if (server_.official) {
    std::string body = payload.is_null() ? "{}" : payload.dump();
    officialRequest("POST", std::string(kFbFunctions) + "/" + urlEncode(action), body, {"Content-Type: application/json"}, cb, true);
    return;
  }
  uint64_t gen = generation_;
  std::string body = payload.dump();
  auto attempt = std::make_shared<std::function<void(bool)>>();
  auto finish = [attempt, cb](bool ok, const ojson& j, const std::string& e) {
    *attempt = nullptr;
    if (cb) cb(ok, j, e);
  };
  *attempt = [this, gen, action, body, cb, finish, attempt](bool retried) {
    auto headers = authHeaders();
    headers.push_back("Content-Type: application/json");
    net_->request("POST", url_ + "/api/functions/" + action, body, headers, [this, gen, action, cb, finish, retried, attempt](HttpResult res) {
      if (gen != generation_) { finish(false, ojson(), "superseded by server switch"); return; }
      if ((res.status == 401 || res.status == 403) && !retried) {
        reauthenticate([this, gen, finish, attempt](bool ok) {
          if (gen != generation_) { finish(false, ojson(), "superseded by server switch"); return; }
          if (!ok) { finish(false, ojson(), "HTTP 403"); return; }
          (*attempt)(true);
        });
        return;
      }
      if (!res.ok()) {
        std::string msg = res.error.empty() ? res.body : res.error;
        if (msg.empty()) msg = "HTTP " + std::to_string(res.status);
        finish(false, ojson(), msg);
        return;
      }
      try {
        ojson j = res.body.empty() ? ojson() : ojson::parse(res.body);
        finish(true, j, "");
      } catch (const std::exception& e) {
        finish(false, ojson(), std::string("bad JSON: ") + e.what());
      }
    });
  };
  (*attempt)(false);
}

int ApiClient::watchDoc(const std::string& path, std::function<void(const ojson&)> onData, std::function<void(long)> onStatus) {
  if (!server_.official) {
    std::string url = url_ + "/api/watch?path=" + urlEncode(path) + "&token=" + urlEncode(identity_.token);
    return net_->watch(url, {}, [onData](const std::string& payload) {
      try { onData(ojson::parse(payload)); } catch (...) {}
    }, onStatus);
  }
  PollWatch w;
  w.id = nextWatchId_++;
  w.path = path;
  if (path.find("/messages/") != std::string::npos) w.intervalMs = 1500;
  else if (path.find("/rooms/") != std::string::npos) w.intervalMs = 350;
  else if (path == "status/user_count") w.intervalMs = 5000;
  else w.intervalMs = 1500;
  w.onData = std::move(onData);
  w.onStatus = std::move(onStatus);
  polls_.push_back(std::move(w));
  return nextWatchId_ - 1;
}

void ApiClient::unwatch(int id) {
  if (server_.official) {
    polls_.erase(std::remove_if(polls_.begin(), polls_.end(), [id](const PollWatch& w) { return w.id == id; }), polls_.end());
    return;
  }
  if (net_ && id > 0) net_->unwatch(id);
}

void ApiClient::poll(uint64_t now) {
  if (!server_.official) return;
  for (size_t i = 0; i < polls_.size(); i++) {
    PollWatch& w = polls_[i];
    if (w.inFlight || now < w.nextDue) continue;
    w.inFlight = true;
    int id = w.id;
    std::string path = w.path;
    getDoc(path, [this, id](bool ok, const ojson& doc, const std::string&) {
      auto it = std::find_if(polls_.begin(), polls_.end(), [id](const PollWatch& x) { return x.id == id; });
      if (it == polls_.end()) return;
      PollWatch& ww = *it;
      ww.inFlight = false;
      ww.nextDue = nowMs() + (uint64_t)ww.intervalMs;
      long status = ok ? 200 : 500;
      if (status != ww.lastStatus) {
        ww.lastStatus = status;
        if (ww.onStatus) ww.onStatus(status);
      }
      if (!ok) return;
      std::string sig;
      if (doc.is_object() && doc.contains("__documentUpdateTime") && doc["__documentUpdateTime"].is_string()) sig = doc["__documentUpdateTime"].get<std::string>();
      else sig = doc.dump();
      if (sig == ww.lastSig) return;
      ww.lastSig = sig;
      if (ww.onData) ww.onData(doc);
    });
  }
}

void ApiClient::fetchText(const std::string& path, std::function<void(int, const std::string&)> cb) {
  uint64_t gen = generation_;
  net_->request("GET", url_ + path, "", {}, [this, gen, cb](HttpResult res) {
    if (gen != generation_) { cb(0, ""); return; }
    cb((int)res.status, res.body);
  });
}

void ApiClient::fetchMods(std::function<void(int, const std::string&, const std::string&)> cb) {
  uint64_t gen = generation_;
  net_->request("GET", url_ + "/mods.json", "", {}, [this, gen, cb](HttpResult res) {
    if (gen != generation_) { cb(0, "", ""); return; }
    cb((int)res.status, res.body, res.etag);
  });
}

void ApiClient::fetchReplay(const std::string& id, std::function<void(bool, const std::string&)> cb) {
  if (server_.official) {
    if (cb) cb(false, "");
    return;
  }
  uint64_t gen = generation_;
  auto attempt = std::make_shared<std::function<void(bool)>>();
  auto finish = [attempt, cb](bool ok, const std::string& body) {
    *attempt = nullptr;
    if (cb) cb(ok, body);
  };
  *attempt = [this, gen, id, cb, finish, attempt](bool retried) {
    net_->request("GET", url_ + "/api/replays/" + urlEncode(id), "", authHeaders(), [this, gen, cb, finish, retried, attempt](HttpResult res) {
      if (gen != generation_) { finish(false, ""); return; }
      if ((res.status == 401 || res.status == 403) && !retried) {
        reauthenticate([this, gen, finish, attempt](bool ok) {
          if (gen != generation_ || !ok) { finish(false, ""); return; }
          (*attempt)(true);
        });
        return;
      }
      finish(res.ok(), res.ok() ? res.body : std::string());
    });
  };
  (*attempt)(false);
}

void ApiClient::fetchModsVersion(std::function<void(int, const std::string&)> cb) {
  uint64_t gen = generation_;
  net_->request("HEAD", url_ + "/mods.json", "", {}, [this, gen, cb](HttpResult res) {
    if (gen != generation_) { cb(0, ""); return; }
    cb((int)res.status, res.etag);
  });
}

} // namespace gf
