#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "gfx/vk.h"

namespace gf {

struct ImageData {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;
  bool ok() const { return w > 0 && h > 0 && rgba.size() == (size_t)w * h * 4; }
};

bool loadImageBytes(const uint8_t* data, size_t size, ImageData& out, std::string* error = nullptr);
bool loadImageFile(const std::string& path, ImageData& out, std::string* error = nullptr);

ImageData renderSvg(const std::string& svg, int w, int h, std::string* error = nullptr);

// Loads images on demand and caches GPU textures.
class ImageCache {
 public:
  // Fetches a server-relative path's bytes (mods stream their images from
  // the server that hosts them). The callback runs later with ok+bytes.
  using RemoteFetcher = std::function<void(const std::string& path, std::function<void(bool, const std::string&)>)>;
  void init(VkRenderer* vk, const std::string& assetsRoot) { vk_ = vk; assets_ = assetsRoot; }
  void setRemoteFetcher(RemoteFetcher fetcher) { remoteFetcher_ = std::move(fetcher); }
  // Accepts "/images/...", "images/..." or a path relative to the assets root.
  // Local files win, except paths prefetched from the server (mod images),
  // which the server's copy overrides.
  Texture asset(const std::string& path);
  Texture assetOrRemote(const std::string& path, const std::string& serverBase);
  // Starts a server fetch for `path` even when a local file exists (used for
  // mod-provided images, whose server copy is authoritative).
  void prefetchRemote(const std::string& path);
  // Drops every server-fetched texture (server switch) and forgets failed
  // paths. Destruction is deferred two frame ticks (see frameTick()).
  void clearRemote();
  // Call once per frame before drawing; destroys retired remote textures.
  void frameTick();
  Texture fromData(const ImageData& data);
  Texture svg(const std::string& svg, int pixelW, int pixelH);
  Texture svgAsset(const std::string& path, int pixelW, int pixelH);
  const std::string& assetsRoot() const { return assets_; }
  std::string resolve(const std::string& path) const;
  // Destroys every cached GPU texture and empties the caches. Call only
  // outside an active frame (no submitted draws may reference the textures).
  void clear();

 private:
  void startRemoteFetch(const std::string& path);
  VkRenderer* vk_ = nullptr;
  std::string assets_;
  std::unordered_map<std::string, Texture> cache_;
  std::unordered_map<std::string, Texture> svgCache_;
  std::unordered_map<std::string, Texture> svgAssetCache_;
  RemoteFetcher remoteFetcher_;
  std::unordered_map<std::string, Texture> remoteCache_; // server-fetched wins over local
  std::unordered_set<std::string> remoteAttempted_;      // fetched or failed this server generation
  std::vector<std::pair<Texture, int>> graveyard_;       // (texture, frame ticks until destroy)
  uint64_t remoteGeneration_ = 0;
};

} // namespace gf
