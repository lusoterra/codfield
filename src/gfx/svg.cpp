#include "gfx/image.h"

#include <librsvg/rsvg.h>
#include <cairo.h>
#include <cstring>
#include <algorithm>

namespace gf {

ImageData renderSvg(const std::string& svgIn, int w, int h, std::string* error) {
  std::string svg = svgIn;
  // The icon set uses currentColor; draw it white so the vertex color tints it.
  size_t pos = 0;
  while ((pos = svg.find("currentColor", pos)) != std::string::npos) {
    svg.replace(pos, 12, "#ffffff");
    pos += 7;
  }
  GError* err = nullptr;
  RsvgHandle* handle = rsvg_handle_new_from_data((const guint8*)svg.data(), svg.size(), &err);
  if (!handle) {
    if (error) *error = err ? err->message : "SVG parse failed";
    if (err) g_error_free(err);
    return {};
  }
  if (w <= 0) w = 24;
  if (h <= 0) h = 24;
  cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
  cairo_t* cr = cairo_create(surf);
  RsvgRectangle viewport{0, 0, (double)w, (double)h};
  gboolean ok = rsvg_handle_render_document(handle, cr, &viewport, &err);
  cairo_destroy(cr);
  if (!ok) {
    if (error) *error = err ? err->message : "SVG render failed";
    if (err) g_error_free(err);
    cairo_surface_destroy(surf);
    g_object_unref(handle);
    return {};
  }
  cairo_surface_flush(surf);
  const uint8_t* src = cairo_image_surface_get_data(surf);
  int stride = cairo_image_surface_get_stride(surf);
  ImageData out;
  out.w = w; out.h = h;
  out.rgba.resize((size_t)w * h * 4);
  for (int y = 0; y < h; y++) {
    const uint8_t* row = src + (size_t)y * stride;
    for (int x = 0; x < w; x++) {
      uint8_t b = row[x * 4 + 0], g = row[x * 4 + 1], r = row[x * 4 + 2], a = row[x * 4 + 3];
      uint8_t* d = &out.rgba[((size_t)y * w + x) * 4];
      if (a == 0) { d[0] = d[1] = d[2] = d[3] = 0; continue; }
      // Cairo stores premultiplied alpha. Unpremultiply for straight-alpha sampling.
      d[0] = (uint8_t)std::min(255, (r * 255 + a / 2) / a);
      d[1] = (uint8_t)std::min(255, (g * 255 + a / 2) / a);
      d[2] = (uint8_t)std::min(255, (b * 255 + a / 2) / a);
      d[3] = a;
    }
  }
  cairo_surface_destroy(surf);
  g_object_unref(handle);
  return out;
}

} // namespace gf
