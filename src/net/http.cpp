#include "net/http.h"

#include <curl/curl.h>

#include "util.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <thread>

namespace gf {

struct Network::Watch {
  std::string url;
  std::vector<std::string> headers;
  WatchCallback onData;
  StatusCallback onStatus;
  std::function<void(const std::string&)> deliver;
  std::function<void(long)> deliverStatus;
  std::thread thread;
  std::atomic<bool> stop{false};
  int id = 0;
};

static size_t bodyWrite(char* ptr, size_t size, size_t nmemb, void* userdata) {
  auto* out = (std::string*)userdata;
  out->append(ptr, size * nmemb);
  return size * nmemb;
}

static size_t headerWrite(char* ptr, size_t size, size_t nmemb, void* userdata) {
  auto* out = (std::string*)userdata;
  out->append(ptr, size * nmemb);
  return size * nmemb;
}

void Network::init() {
  if (initialized_) return;
  curl_global_init(CURL_GLOBAL_DEFAULT);
  abortRequests_ = false;
  initialized_ = true;
}

void Network::shutdown() {
  std::vector<std::shared_ptr<Watch>> list;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& [id, w] : watches_) {
      w->stop = true;
      list.push_back(w);
    }
    watches_.clear();
  }
  for (auto& w : list) {
    if (w->thread.joinable()) w->thread.join();
  }
  // Abort in-flight one-shot transfers instead of waiting out their 30s
  // timeout, then wait for the workers to unwind.
  abortRequests_ = true;
  // Wait for in-flight one-shot requests, which only touch the queue.
  {
    std::unique_lock<std::mutex> lock(pendingMutex_);
    pendingCv_.wait(lock, [&] { return pending_.load() == 0; });
  }
  std::lock_guard<std::mutex> lock(mutex_);
  queue_.clear();
}

void Network::post(std::function<void()> fn) {
  std::lock_guard<std::mutex> lock(mutex_);
  queue_.push_back(std::move(fn));
}

void Network::drain() {
  std::vector<std::function<void()>> local;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    local.swap(queue_);
  }
  // One throwing callback must not destroy the rest of the queue (which would
  // strand e.g. poll watches with inFlight stuck) or escape into the frame loop.
  for (auto& fn : local) {
    try {
      fn();
    } catch (const std::exception& e) {
      fprintf(stderr, "network: callback threw: %s\n", e.what());
    } catch (...) {
      fprintf(stderr, "network: callback threw unknown exception\n");
    }
  }
}

static int xferAbort(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  auto* flag = (const std::atomic<bool>*)clientp;
  return (flag && flag->load()) ? 1 : 0; // nonzero aborts the transfer
}

static CURL* makeEasy(const std::string& method, const std::string& url, const std::string& body,
                      const std::vector<std::string>& headers, std::string* out, std::string* respHeaders,
                      const std::atomic<bool>* abortFlag = nullptr) {
  CURL* h = curl_easy_init();
  if (!h) return nullptr;
  curl_easy_setopt(h, CURLOPT_URL, url.c_str());
  curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 10L);
  curl_easy_setopt(h, CURLOPT_TIMEOUT, 30L);
  if (abortFlag) {
    curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, xferAbort);
    curl_easy_setopt(h, CURLOPT_XFERINFODATA, abortFlag);
    curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
  }
  curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "");
  curl_easy_setopt(h, CURLOPT_USERAGENT, "godfield-native/0.1");
  if (out) {
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, bodyWrite);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, out);
  }
  if (respHeaders) {
    curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, headerWrite);
    curl_easy_setopt(h, CURLOPT_HEADERDATA, respHeaders);
  }
  struct curl_slist* hs = nullptr;
  for (auto& hdr : headers) hs = curl_slist_append(hs, hdr.c_str());
  if (hs) curl_easy_setopt(h, CURLOPT_HTTPHEADER, hs);
  if (method == "POST") {
    curl_easy_setopt(h, CURLOPT_POST, 1L);
    curl_easy_setopt(h, CURLOPT_POSTFIELDS, body.data());
    curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE, (long)body.size());
  } else if (method == "DELETE") {
    curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "DELETE");
  } else if (method == "HEAD") {
    curl_easy_setopt(h, CURLOPT_NOBODY, 1L);
  }
  // The slist must outlive the transfer; the worker frees it after cleanup.
  curl_easy_setopt(h, CURLOPT_PRIVATE, hs);
  return h;
}

static void freeEasy(CURL* h) {
  if (!h) return;
  curl_slist* hs = nullptr;
  curl_easy_getinfo(h, CURLINFO_PRIVATE, &hs);
  curl_easy_cleanup(h);
  if (hs) curl_slist_free_all(hs);
}

void Network::request(std::string method, std::string url, std::string body, std::vector<std::string> headers, ResultCallback cb) {
  pending_++;
  try {
    std::thread([this, method, url, body, headers, cb]() {
    HttpResult res;
    std::string respHeaders;
    CURL* h = makeEasy(method, url, body, headers, &res.body, &respHeaders, &abortRequests_);
    if (!h) {
      res.error = "curl init failed";
    } else {
      CURLcode rc = curl_easy_perform(h);
      if (rc != CURLE_OK) res.error = curl_easy_strerror(rc);
      curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &res.status);
      // Content type and ETag of the last header block.
      size_t pos = respHeaders.rfind("content-type:");
      if (pos == std::string::npos) pos = respHeaders.rfind("Content-Type:");
      if (pos != std::string::npos) {
        size_t eol = respHeaders.find("\r\n", pos);
        res.contentType = respHeaders.substr(pos + 13, eol == std::string::npos ? std::string::npos : eol - pos - 13);
      }
      size_t ep = respHeaders.rfind("etag:");
      if (ep == std::string::npos) ep = respHeaders.rfind("ETag:");
      if (ep != std::string::npos) {
        size_t eol = respHeaders.find("\r\n", ep);
        std::string v = respHeaders.substr(ep + 5, eol == std::string::npos ? std::string::npos : eol - ep - 5);
        size_t b = v.find_first_not_of(" \t");
        size_t e = v.find_last_not_of(" \t\r");
        if (b != std::string::npos) res.etag = v.substr(b, e == std::string::npos ? std::string::npos : e - b + 1);
      }
      freeEasy(h);
    }
    post([cb, res = std::move(res)]() mutable { if (cb) cb(res); });
    if (--pending_ == 0) { std::lock_guard<std::mutex> lock(pendingMutex_); pendingCv_.notify_all(); }
    }).detach();
  } catch (...) {
    // Thread creation failed: report the error instead of leaking pending_
    // (which would hang shutdown() forever) and dropping the callback.
    if (--pending_ == 0) { std::lock_guard<std::mutex> lock(pendingMutex_); pendingCv_.notify_all(); }
    post([cb]() mutable {
      HttpResult res;
      res.error = "thread creation failed";
      if (cb) cb(res);
    });
  }
}

int Network::watch(std::string url, std::vector<std::string> headers, WatchCallback onData, StatusCallback onStatus) {
  auto w = std::make_shared<Watch>();
  w->url = std::move(url);
  w->headers = std::move(headers);
  w->onData = std::move(onData);
  w->onStatus = std::move(onStatus);
  w->id = nextId_++;
  int watchId = w->id;
  w->deliver = [this, watchId](const std::string& payload) {
    post([this, watchId, payload]() {
      std::shared_ptr<Watch> ww;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = watches_.find(watchId);
        if (it == watches_.end()) return;
        ww = it->second;
      }
      if (ww->onData) ww->onData(payload);
    });
  };
  w->deliverStatus = [this, watchId](long code) {
    post([this, watchId, code]() {
      std::shared_ptr<Watch> ww;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = watches_.find(watchId);
        if (it == watches_.end()) return;
        ww = it->second;
      }
      if (ww->onStatus) ww->onStatus(code);
    });
  };
  Network* self = this;
  {
    // Register before spawning so a concurrent shutdown/unwatch always finds it.
    std::lock_guard<std::mutex> lock(mutex_);
    watches_[w->id] = w;
  }
  w->thread = std::thread([w, self]() {
    CURLM* multi = curl_multi_init();
    if (!multi) return;
    std::string lastData;
    long lastReportedStatus = 0;
    auto reportStatus = [&](long code) {
      if (code != 0 && code != lastReportedStatus) {
        lastReportedStatus = code;
        w->deliverStatus(code);
      }
    };
    // One SSE connection. During a server-requested reopen a second
    // connection is opened alongside the first (the server keeps the old
    // stream valid for a grace window); the old one is retired only once
    // the new one has proven itself with response headers, so updates keep
    // flowing across the handover and presence does not lapse. Both
    // connections share the dedup state (lastData).
    struct Conn {
      CURL* easy = nullptr;
      Network::Watch* watch = nullptr;
      std::string* lastData = nullptr;
      std::string buf, eventName, dataBuf;
      bool reopenRequested = false;
      uint64_t startedAt = 0;
    };
    std::unique_ptr<Conn> primary, pending;
    auto makeConn = [&]() -> std::unique_ptr<Conn> {
      CURL* easy = makeEasy("GET", w->url, "", w->headers, nullptr, nullptr);
      if (!easy) return nullptr;
      curl_easy_setopt(easy, CURLOPT_TIMEOUT, 0L); // SSE streams stay open
      auto conn = std::make_unique<Conn>();
      conn->easy = easy;
      conn->watch = w.get();
      conn->lastData = &lastData;
      conn->startedAt = monotonicMs();
      curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, +[](char* ptr, size_t size, size_t nmemb, void* ud) -> size_t {
        auto* c = (Conn*)ud;
        size_t n = size * nmemb;
        c->buf.append(ptr, n);
        size_t start = 0;
        while (true) {
          size_t nl = c->buf.find('\n', start);
          if (nl == std::string::npos) break;
          std::string line = c->buf.substr(start, nl - start);
          if (!line.empty() && line.back() == '\r') line.pop_back();
          start = nl + 1;
          if (line.empty()) {
            if (!c->dataBuf.empty()) {
              if (c->eventName == "reopen") {
                c->reopenRequested = true; // loop opens the successor; stream stays open
              } else if (c->eventName.empty() || c->eventName == "message") {
                if (*c->lastData != c->dataBuf) {
                  *c->lastData = c->dataBuf;
                  c->watch->deliver(c->dataBuf);
                }
              }
              c->dataBuf.clear();
            }
            c->eventName.clear();
          } else if (line[0] == ':') {
            // comment / heartbeat
          } else if (line.rfind("event:", 0) == 0) {
            c->eventName = line.substr(6);
            while (!c->eventName.empty() && c->eventName[0] == ' ') c->eventName.erase(c->eventName.begin());
          } else if (line.rfind("data:", 0) == 0) {
            std::string d = line.substr(5);
            if (!d.empty() && d[0] == ' ') d.erase(d.begin());
            if (!c->dataBuf.empty()) c->dataBuf += "\n";
            c->dataBuf += d;
          }
        }
        if (start > 0) c->buf.erase(0, start);
        return n;
      });
      curl_easy_setopt(easy, CURLOPT_WRITEDATA, conn.get());
      curl_multi_add_handle(multi, easy);
      return conn;
    };
    auto dropConn = [&](std::unique_ptr<Conn>& conn) {
      if (!conn) return;
      curl_multi_remove_handle(multi, conn->easy);
      freeEasy(conn->easy);
      conn.reset();
    };
    auto codeOf = [&](Conn* conn) -> long {
      long code = 0;
      if (conn && conn->easy) curl_easy_getinfo(conn->easy, CURLINFO_RESPONSE_CODE, &code);
      return code;
    };
    bool haveDeath = false;
    bool lastDeathReopen = false;
    long lastDeathCode = 0;
    uint64_t lastDeathDuration = 0;
    while (!w->stop) {
      if (!primary && !pending) {
        if (haveDeath && !lastDeathReopen && (lastDeathCode == 0 || lastDeathCode >= 400 || lastDeathDuration < 2000)) {
          for (int i = 0; i < 20 && !w->stop; i++) sleepMs(100);
          if (w->stop) break;
        }
        primary = makeConn();
        if (!primary) { sleepMs(1000); continue; }
        haveDeath = false;
      }
      int running = 0;
      curl_multi_perform(multi, &running);
      std::vector<CURL*> doneHandles;
      int msgs = 0;
      CURLMsg* msg = nullptr;
      while ((msg = curl_multi_info_read(multi, &msgs)) != nullptr) {
        if (msg->msg == CURLMSG_DONE) doneHandles.push_back(msg->easy_handle);
      }
      auto isDone = [&](Conn* conn) {
        return conn && std::find(doneHandles.begin(), doneHandles.end(), conn->easy) != doneHandles.end();
      };
      if (pending && isDone(pending.get())) {
        reportStatus(codeOf(pending.get()));
        dropConn(pending); // failed overlap attempt; primary keeps streaming
      }
      if (primary && isDone(primary.get())) {
        lastDeathCode = codeOf(primary.get());
        reportStatus(lastDeathCode);
        lastDeathDuration = monotonicMs() - primary->startedAt;
        lastDeathReopen = primary->reopenRequested;
        haveDeath = true;
        dropConn(primary);
        if (pending) {
          primary = std::move(pending);
          pending.reset();
          haveDeath = false;
        }
      }
      if (primary) reportStatus(codeOf(primary.get()));
      if (pending) reportStatus(codeOf(pending.get()));
      // The successor proved itself with headers: retire the old stream.
      if (primary && pending) {
        long pc = codeOf(pending.get());
        if (pc != 0 && pc < 400) {
          dropConn(primary);
          primary = std::move(pending);
          pending.reset();
        }
      }
      // Successor never got headers (stalled connect): abandon the attempt.
      if (pending && codeOf(pending.get()) == 0 && monotonicMs() - pending->startedAt > 15000) dropConn(pending);
      if (primary && primary->reopenRequested && !pending) {
        primary->reopenRequested = false;
        pending = makeConn();
        if (!pending) primary->reopenRequested = true;
      }
      if (primary || pending) curl_multi_poll(multi, nullptr, 0, 50, nullptr);
    }
    dropConn(primary);
    dropConn(pending);
    curl_multi_cleanup(multi);
    (void)self;
  });
  return w->id;
}

void Network::unwatch(int id) {
  std::shared_ptr<Watch> w;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = watches_.find(id);
    if (it == watches_.end()) return;
    w = it->second;
    watches_.erase(it);
  }
  w->stop = true;
  if (w->thread.joinable()) w->thread.join();
}

} // namespace gf
