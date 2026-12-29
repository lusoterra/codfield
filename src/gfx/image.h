#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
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
  void init(VkRenderer* vk, const std::string& assetsRoot) { vk_ = vk; assets_ = assetsRoot; }
  // Accepts "/images/...", "images/..." or a path relative to the assets root.
  Texture asset(const std::string& path);
  Texture assetOrRemote(const std::string& path, const std::string& serverBase);
  Texture fromData(const ImageData& data);
  Texture svg(const std::string& svg, int pixelW, int pixelH);
  Texture svgAsset(const std::string& path, int pixelW, int pixelH);
  const std::string& assetsRoot() const { return assets_; }
  std::string resolve(const std::string& path) const;
  // Destroys every cached GPU texture and empties the caches. Call only
  // outside an active frame (no submitted draws may reference the textures).
  void clear();

 private:
  VkRenderer* vk_ = nullptr;
  std::string assets_;
  std::unordered_map<std::string, Texture> cache_;
  std::unordered_map<std::string, Texture> svgCache_;
  std::unordered_map<std::string, Texture> svgAssetCache_;
};

} // namespace gf
