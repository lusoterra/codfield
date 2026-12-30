#include "gfx/image.h"

#include <cstdlib>

#include <webp/decode.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"

#include "util.h"

namespace gf {

bool loadImageBytes(const uint8_t* data, size_t size, ImageData& out, std::string* error) {
  if (size >= 12 && data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F' && data[8] == 'W' && data[9] == 'E' && data[10] == 'B' && data[11] == 'P') {
    int w = 0, h = 0;
    uint8_t* rgba = WebPDecodeRGBA(data, size, &w, &h);
    if (!rgba) { if (error) *error = "WebP decode failed"; return false; }
    out.w = w; out.h = h;
    out.rgba.assign(rgba, rgba + (size_t)w * h * 4);
    WebPFree(rgba);
    return true;
  }
  int w = 0, h = 0, comp = 0;
  unsigned char* px = stbi_load_from_memory(data, (int)size, &w, &h, &comp, 4);
  if (!px) { if (error) *error = std::string("image decode failed: ") + stbi_failure_reason(); return false; }
  out.w = w; out.h = h;
  out.rgba.assign(px, px + (size_t)w * h * 4);
  stbi_image_free(px);
  return true;
}

bool loadImageFile(const std::string& path, ImageData& out, std::string* error) {
  std::string bytes = readFile(path);
  if (bytes.empty()) { if (error) *error = "cannot read " + path; return false; }
  return loadImageBytes((const uint8_t*)bytes.data(), bytes.size(), out, error);
}

std::string ImageCache::resolve(const std::string& path) const {
  std::string p = path;
  while (!p.empty() && p[0] == '/') p.erase(p.begin());
  // Absolute-ish paths that already exist on disk are used as-is.
  if (path.size() > 1 && path[0] == '/' && std::filesystem::exists(path)) return path;
  return pathJoin(assets_, p);
}

void ImageCache::clear() {
  if (vk_) {
    for (auto& [path, t] : cache_) if (t != kNoTexture) vk_->destroyTexture(t);
    for (auto& [key, t] : svgCache_) if (t != kNoTexture) vk_->destroyTexture(t);
    for (auto& [key, t] : svgAssetCache_) if (t != kNoTexture) vk_->destroyTexture(t);
    for (auto& [key, t] : remoteCache_) if (t != kNoTexture) vk_->destroyTexture(t);
    for (auto& [t, ticks] : graveyard_) if (t != kNoTexture) vk_->destroyTexture(t);
  }
  cache_.clear();
  svgCache_.clear();
  svgAssetCache_.clear();
  remoteCache_.clear();
  remoteAttempted_.clear();
  graveyard_.clear();
}

void ImageCache::startRemoteFetch(const std::string& path) {
  if (!remoteFetcher_ || path.empty()) return;
  if (!remoteAttempted_.insert(path).second) return;
  uint64_t gen = remoteGeneration_;
  // The fetcher's callback must run on the main thread (Network::drain
  // delivers ApiClient callbacks there), like every other texture creation.
  remoteFetcher_(path, [this, path, gen](bool ok, const std::string& bytes) {
    static const bool debugImages = getenv("GODFIELD_DEBUG_IMAGES") != nullptr;
    if (debugImages) fprintf(stderr, "image: %s -> %s\n", ok ? "fetched" : "failed", path.c_str());
    if (gen != remoteGeneration_ || !ok) return;
    ImageData img;
    std::string err;
    if (!loadImageBytes((const uint8_t*)bytes.data(), bytes.size(), img, &err)) {
      fprintf(stderr, "image: %s (from server)\n", err.c_str());
      return;
    }
    Texture t = vk_->createTextureRGBA(img.rgba.data(), img.w, img.h);
    if (t == kNoTexture) return;
    auto old = remoteCache_.find(path);
    if (old != remoteCache_.end() && old->second != kNoTexture) graveyard_.push_back({old->second, 2});
    remoteCache_[path] = t;
  });
}

void ImageCache::prefetchRemote(const std::string& path) { startRemoteFetch(path); }

void ImageCache::clearRemote() {
  remoteGeneration_++;
  for (auto& [path, t] : remoteCache_)
    if (t != kNoTexture) graveyard_.push_back({t, 2});
  remoteCache_.clear();
  remoteAttempted_.clear();
}

void ImageCache::frameTick() {
  for (size_t i = 0; i < graveyard_.size();) {
    if (--graveyard_[i].second < 0) {
      if (vk_ && graveyard_[i].first != kNoTexture) vk_->destroyTexture(graveyard_[i].first);
      graveyard_[i] = graveyard_.back();
      graveyard_.pop_back();
    } else {
      i++;
    }
  }
}

Texture ImageCache::asset(const std::string& path) {
  auto rit = remoteCache_.find(path);
  if (rit != remoteCache_.end()) return rit->second;
  auto it = cache_.find(path);
  if (it != cache_.end()) {
    if (it->second == kNoTexture) startRemoteFetch(path);
    return it->second;
  }
  std::string full = resolve(path);
  ImageData img;
  std::string err;
  Texture t = kNoTexture;
  if (loadImageFile(full, img, &err)) {
    t = vk_->createTextureRGBA(img.rgba.data(), img.w, img.h);
    // Cache successes (and, when no remote source may replace a failure,
    // missing-file failures), but retry after a transient GPU allocation
    // failure instead of blanking the asset until restart.
    if (t != kNoTexture) cache_[path] = t;
    else if (!remoteFetcher_) cache_[path] = t;
  } else {
    if (remoteFetcher_) {
      // Record the local miss without the once-only failure print: the
      // server copy may still arrive and win.
      cache_[path] = t;
      startRemoteFetch(path);
    } else {
      if (!path.empty()) fprintf(stderr, "image: %s\n", err.c_str());
      cache_[path] = t;
    }
  }
  return t;
}

Texture ImageCache::assetOrRemote(const std::string& path, const std::string& serverBase) {
  (void)serverBase; // the installed RemoteFetcher already targets the server
  return asset(path);
}

Texture ImageCache::fromData(const ImageData& data) {
  if (!data.ok()) return kNoTexture;
  return vk_->createTextureRGBA(data.rgba.data(), data.w, data.h);
}

Texture ImageCache::svg(const std::string& svg, int pixelW, int pixelH) {
  std::string key = std::to_string(pixelW) + "x" + std::to_string(pixelH) + ":" + std::to_string(std::hash<std::string>{}(svg));
  auto it = svgCache_.find(key);
  if (it != svgCache_.end()) return it->second;
  ImageData img = renderSvg(svg, pixelW, pixelH);
  Texture t = kNoTexture;
  if (img.ok()) {
    t = vk_->createTextureRGBA(img.rgba.data(), img.w, img.h);
    if (t == kNoTexture) return t; // transient: retry next call
  }
  svgCache_[key] = t;
  return t;
}

Texture ImageCache::svgAsset(const std::string& path, int pixelW, int pixelH) {
  std::string key = path + ":" + std::to_string(pixelW) + "x" + std::to_string(pixelH);
  auto it = svgAssetCache_.find(key);
  if (it != svgAssetCache_.end()) return it->second;
  std::string data = readFile(resolve(path));
  Texture t = data.empty() ? kNoTexture : svg(data, pixelW, pixelH);
  // svg() declines to cache its own transient failures by returning
  // kNoTexture with an empty file check above; only cache non-transient
  // results here when the underlying SVG rendered but upload failed is
  // indistinguishable, so cache only successes and missing files.
  if (t != kNoTexture || data.empty()) svgAssetCache_[key] = t;
  return t;
}

} // namespace gf
