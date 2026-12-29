#include "gfx/image.h"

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
  }
  cache_.clear();
  svgCache_.clear();
  svgAssetCache_.clear();
}

Texture ImageCache::asset(const std::string& path) {
  auto it = cache_.find(path);
  if (it != cache_.end()) return it->second;
  std::string full = resolve(path);
  ImageData img;
  std::string err;
  Texture t = kNoTexture;
  if (loadImageFile(full, img, &err)) {
    t = vk_->createTextureRGBA(img.rgba.data(), img.w, img.h);
    // Cache successes and missing-file failures, but retry after a transient
    // GPU allocation failure instead of blanking the asset until restart.
    if (t != kNoTexture) cache_[path] = t;
  } else {
    if (!path.empty()) fprintf(stderr, "image: %s\n", err.c_str());
    cache_[path] = t;
  }
  return t;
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
