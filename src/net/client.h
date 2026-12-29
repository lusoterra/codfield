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

  // Validates the stored identity, creating a local account if needed.
  void ensureAuth(std::function<void(bool ok, const std::string& error)> cb);
  void getDoc(const std::string& path, JsonCallback cb);
  void callFunction(const std::string& action, const ojson& payload, JsonCallback cb);
  int watchDoc(const std::string& path, std::function<void(const ojson&)> onData, std::function<void(long)> onStatus = nullptr);
  void unwatch(int id);
  void fetchText(const std::string& path, std::function<void(int status, const std::string& body)> cb);
  void fetchMods(std::function<void(int status, const std::string& body, const std::string& etag)> cb);

  // Switches to another server, setting the stored identity for it.
  void setServer(ServerEntry server);
  std::string currentUrl() const { return url_; }

 private:
  std::vector<std::string> authHeaders() const;
  Network* net_ = nullptr;
  ServerEntry server_;
  std::string url_;
  Identity identity_;
};

} // namespace gf
