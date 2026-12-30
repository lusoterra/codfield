#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace gf {

struct HttpResult {
  long status = 0;
  std::string body;
  std::string contentType;
  std::string etag;
  std::string error;
  bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

class Network {
 public:
  using ResultCallback = std::function<void(HttpResult)>;
  using WatchCallback = std::function<void(const std::string&)>;
  using StatusCallback = std::function<void(long)>;

  void init();
  void shutdown();

  // Performs a one-shot request on a worker thread; the callback runs on the main thread during drain().
  void request(std::string method, std::string url, std::string body, std::vector<std::string> headers, ResultCallback cb);
  // Opens an SSE subscription. `onData` receives each message payload (already deduplicated).
  int watch(std::string url, std::vector<std::string> headers, WatchCallback onData, StatusCallback onStatus = nullptr);
  void unwatch(int id);
  // Runs queued callbacks on the calling (main) thread.
  void drain();

 private:
  struct Watch;
  void post(std::function<void()> fn);
  std::mutex mutex_;
  std::vector<std::function<void()>> queue_;
  std::unordered_map<int, std::shared_ptr<Watch>> watches_;
  std::atomic<int> nextId_{1};
  std::atomic<int> pending_{0};
  std::atomic<bool> abortRequests_{false}; // set by shutdown() to unblock curl transfers
  std::mutex pendingMutex_;
  std::condition_variable pendingCv_;
  bool initialized_ = false;
};

} // namespace gf
