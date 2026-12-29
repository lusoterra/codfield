#include "net/http.h"

#include <curl/curl.h>

#include "util.h"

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
      // Content type of the last header block.
      size_t pos = respHeaders.rfind("content-type:");
      if (pos == std::string::npos) pos = respHeaders.rfind("Content-Type:");
      if (pos != std::string::npos) {
        size_t eol = respHeaders.find("\r\n", pos);
        res.contentType = respHeaders.substr(pos + 13, eol == std::string::npos ? std::string::npos : eol - pos - 13);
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
    while (!w->stop) {
      uint64_t connectStart = monotonicMs();
      bool reopenRequested = false;
      CURL* easy = makeEasy("GET", w->url, "", w->headers, nullptr, nullptr);
      if (!easy) { self->post([] {}); sleepMs(1000); continue; }
      // Disable the 30s total timeout: SSE streams stay open.
      curl_easy_setopt(easy, CURLOPT_TIMEOUT, 0L);
      std::string buf;
      std::string eventName;
      std::string dataBuf;
      struct Ctx { Network::Watch* w; std::string* buf; std::string* eventName; std::string* dataBuf; std::string* lastData; bool* reopenRequested; } ctx{w.get(), &buf, &eventName, &dataBuf, &lastData, &reopenRequested};
      curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, +[](char* ptr, size_t size, size_t nmemb, void* ud) -> size_t {
        auto* c = (Ctx*)ud;
        size_t n = size * nmemb;
        c->buf->append(ptr, n);
        size_t start = 0;
        bool restart = false;
        while (true) {
          size_t nl = c->buf->find('\n', start);
          if (nl == std::string::npos) break;
          std::string line = c->buf->substr(start, nl - start);
          if (!line.empty() && line.back() == '\r') line.pop_back();
          start = nl + 1;
          if (line.empty()) {
            if (!c->dataBuf->empty()) {
              if (*c->eventName == "reopen") {
                restart = true;
                *c->reopenRequested = true;
              } else if (c->eventName->empty() || *c->eventName == "message") {
                if (*c->dataBuf != *c->lastData) {
                  *c->lastData = *c->dataBuf;
                  auto ww = c->w;
                  ww->deliver(*c->dataBuf);
                }
              }
              c->dataBuf->clear();
            }
            c->eventName->clear();
          } else if (line[0] == ':') {
            // comment / heartbeat
          } else if (line.rfind("event:", 0) == 0) {
            *c->eventName = line.substr(6);
            while (!c->eventName->empty() && (*c->eventName)[0] == ' ') c->eventName->erase(c->eventName->begin());
          } else if (line.rfind("data:", 0) == 0) {
            std::string d = line.substr(5);
            if (!d.empty() && d[0] == ' ') d.erase(d.begin());
            if (!c->dataBuf->empty()) *c->dataBuf += "\n";
            *c->dataBuf += d;
          }
          if (restart) break;
        }
        if (start > 0) c->buf->erase(0, start);
        return restart ? 0 : n;
      });
      curl_easy_setopt(easy, CURLOPT_WRITEDATA, &ctx);
      curl_multi_add_handle(multi, easy);
      bool done = false;
      int running = 1;
      while (!done && !w->stop) {
        curl_multi_perform(multi, &running);
        // Report the status as soon as headers arrive, and again whenever it
        // changes (e.g. a reconnect after revocation now gets its 403).
        long liveCode = 0;
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &liveCode);
        if (liveCode != 0 && liveCode != lastReportedStatus) {
          lastReportedStatus = liveCode;
          w->deliverStatus(liveCode);
        }
        int msgs = 0;
        while (CURLMsg* m = curl_multi_info_read(multi, &msgs)) {
          if (m->msg == CURLMSG_DONE) done = true;
        }
        if (!done) curl_multi_poll(multi, nullptr, 0, 50, nullptr);
      }
      long code = 0;
      curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &code);
      if (code != 0 && code != lastReportedStatus) {
        lastReportedStatus = code;
        w->deliverStatus(code);
      }
      curl_multi_remove_handle(multi, easy);
      freeEasy(easy);
      if (w->stop) break;
      uint64_t duration = monotonicMs() - connectStart;
      if (!reopenRequested && (code == 0 || code >= 400 || duration < 2000)) {
        // Back off before reconnecting (errors, and streams that close again
        // almost immediately). A server-requested reopen reconnects at once.
        for (int i = 0; i < 20 && !w->stop; i++) sleepMs(100);
      }
    }
    curl_multi_cleanup(multi);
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
