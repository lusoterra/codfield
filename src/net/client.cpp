#include "net/client.h"

#include "util.h"

namespace gf {

void ApiClient::configure(Network* net, ServerEntry server) {
  net_ = net;
  setServer(std::move(server));
}

void ApiClient::setServer(ServerEntry server) {
  server_ = std::move(server);
  server_.url = normalizeUrl(server_.url);
  url_ = server_.url;
  identity_ = server_.official ? Identity{} : loadIdentity(url_);
}

std::vector<std::string> ApiClient::authHeaders() const {
  std::vector<std::string> h;
  if (identity_.valid()) h.push_back("Authorization: Bearer " + identity_.token);
  return h;
}

void ApiClient::ensureAuth(std::function<void(bool, const std::string&)> cb) {
  if (server_.official) {
    cb(false, "official");
    return;
  }
  auto validate = [this, cb](const Identity& id, bool created) {
    if (!id.valid()) { cb(false, "authentication failed"); return; }
    // The local server answers 200 with the user count for a valid token, 403 otherwise.
    auto headers = std::vector<std::string>{"Authorization: Bearer " + id.token};
    net_->request("GET", url_ + "/api/doc?path=status/user_count", "", headers, [this, cb, id, created](HttpResult res) {
      if (res.status == 403 || res.status == 401) {
        if (created) { cb(false, "authentication rejected"); return; }
        // Stored token is stale: create a new local account and try once more.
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
  net_->request("POST", url_ + "/api/auth", "{}", {"Content-Type: application/json"}, [this, cb, validate](HttpResult res) mutable {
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

void ApiClient::getDoc(const std::string& path, JsonCallback cb) {
  if (server_.official) { cb(false, ojson(), "official server is not supported yet"); return; }
  net_->request("GET", url_ + "/api/doc?path=" + urlEncode(path), "", authHeaders(), [cb](HttpResult res) {
    if (!res.ok()) {
      cb(false, ojson(), res.error.empty() ? ("HTTP " + std::to_string(res.status)) : res.error);
      return;
    }
    try {
      ojson j = res.body.empty() ? ojson() : ojson::parse(res.body);
      cb(true, j, "");
    } catch (const std::exception& e) {
      cb(false, ojson(), std::string("bad JSON: ") + e.what());
    }
  });
}

void ApiClient::callFunction(const std::string& action, const ojson& payload, JsonCallback cb) {
  if (server_.official) { cb(false, ojson(), "official server is not supported yet"); return; }
  auto headers = authHeaders();
  headers.push_back("Content-Type: application/json");
  net_->request("POST", url_ + "/api/functions/" + action, payload.dump(), headers, [cb](HttpResult res) {
    if (!res.ok()) {
      std::string msg = res.error.empty() ? res.body : res.error;
      if (msg.empty()) msg = "HTTP " + std::to_string(res.status);
      cb(false, ojson(), msg);
      return;
    }
    try {
      ojson j = res.body.empty() ? ojson() : ojson::parse(res.body);
      cb(true, j, "");
    } catch (const std::exception& e) {
      cb(false, ojson(), std::string("bad JSON: ") + e.what());
    }
  });
}

int ApiClient::watchDoc(const std::string& path, std::function<void(const ojson&)> onData, std::function<void(long)> onStatus) {
  if (server_.official) return 0;
  std::string url = url_ + "/api/watch?path=" + urlEncode(path) + "&token=" + urlEncode(identity_.token);
  return net_->watch(url, {}, [onData](const std::string& payload) {
    try {
      ojson j = ojson::parse(payload);
      onData(j);
    } catch (...) {}
  }, onStatus);
}

void ApiClient::unwatch(int id) {
  if (net_ && id > 0) net_->unwatch(id);
}

void ApiClient::fetchText(const std::string& path, std::function<void(int, const std::string&)> cb) {
  net_->request("GET", url_ + path, "", {}, [cb](HttpResult res) {
    cb((int)res.status, res.body);
  });
}

void ApiClient::fetchMods(std::function<void(int, const std::string&, const std::string&)> cb) {
  net_->request("GET", url_ + "/mods.json", "", {}, [cb](HttpResult res) {
    std::string etag;
    cb((int)res.status, res.body, etag);
  });
}

} // namespace gf
