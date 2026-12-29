#include "gfx/text.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <hb.h>
#include <hb-ot.h>
#include <hb-ft.h>
#include <fontconfig/fontconfig.h>

#include <cstring>

namespace gf {

static size_t nextCp(std::string_view s, size_t i, uint32_t& cp) {
  unsigned char c = (unsigned char)s[i];
  if (c < 0x80) { cp = c; return 1; }
  if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { cp = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F); return 2; }
  if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { cp = ((c & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F); return 3; }
  if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { cp = ((c & 0x07) << 18) | ((s[i + 1] & 0x3F) << 12) | ((s[i + 2] & 0x3F) << 6) | (s[i + 3] & 0x3F); return 4; }
  cp = 0xFFFD; return 1;
}

bool TextEngine::init(VkRenderer* vk, std::string* error) {
  vk_ = vk;
  if (!FcInit()) { if (error) *error = "fontconfig init failed"; return false; }
  FT_Library lib = nullptr;
  if (FT_Init_FreeType(&lib) != 0) { if (error) *error = "freetype init failed"; return false; }
  ftLib_ = lib;
  atlas_ = vk_->createGlyphAtlas(atlasSize_);
  if (atlas_ == kNoTexture) { if (error) *error = "glyph atlas allocation failed"; return false; }
  return true;
}

void TextEngine::shutdown() {
  // Faces are kept until the process exits; FreeType cleanup is best-effort.
  glyphs_.clear();
  faces_.clear();
}

int TextEngine::openFace(const std::string& path, int index) {
  std::string key = path + "#" + std::to_string(index);
  auto it = faceIndex_.find(key);
  if (it != faceIndex_.end()) return it->second;
  FT_Face ft = nullptr;
  if (FT_New_Face((FT_Library)ftLib_, path.c_str(), index, &ft) != 0) return -1;
  Face f;
  f.ft = ft;
  f.id = faces_.size() + 1;
  f.path = path;
  f.index = index;
  faces_.push_back(f);
  faceIndex_[key] = (int)faces_.size() - 1;
  return (int)faces_.size() - 1;
}

static bool matchFamily(FcConfig* cfg, const char* family, int weight, std::string& path, int& index) {
  FcPattern* pat = FcPatternCreate();
  FcPatternAddString(pat, FC_FAMILY, (const FcChar8*)family);
  FcPatternAddInteger(pat, FC_WEIGHT, weight);
  FcConfigSubstitute(cfg, pat, FcMatchPattern);
  FcDefaultSubstitute(pat);
  FcResult result;
  FcPattern* m = FcFontMatch(cfg, pat, &result);
  bool ok = false;
  if (m) {
    FcChar8* file = nullptr;
    int idx = 0;
    if (FcPatternGetString(m, FC_FILE, 0, &file) == FcResultMatch) {
      path = (const char*)file;
      FcPatternGetInteger(m, FC_INDEX, 0, &idx);
      index = idx;
      ok = true;
    }
    FcPatternDestroy(m);
  }
  FcPatternDestroy(pat);
  return ok;
}

int TextEngine::primaryFace(bool bold) {
  int slot = bold ? 1 : 0;
  if (hasPrimary_[slot]) return primary_[slot];
  hasPrimary_[slot] = true;
  FcConfig* cfg = FcConfigGetCurrent();
  std::string path; int idx = 0;
  if (!matchFamily(cfg, "system-ui", bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR, path, idx)) {
    if (!matchFamily(cfg, "sans-serif", bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR, path, idx)) return -1;
  }
  primary_[slot] = openFace(path, idx);
  return primary_[slot];
}

int TextEngine::faceForCodepoint(uint32_t cp, bool bold) {
  int prim = primaryFace(bold);
  if (prim >= 0 && FT_Get_Char_Index(faces_[prim].ft, cp) != 0) return prim;
  uint64_t key = ((uint64_t)cp << 1) | (bold ? 1 : 0);
  auto it = cpFace_.find(key);
  if (it != cpFace_.end()) return it->second;
  int found = prim;
  FcConfig* cfg = FcConfigGetCurrent();
  FcPattern* pat = FcPatternCreate();
  FcPatternAddString(pat, FC_FAMILY, (const FcChar8*)"sans-serif");
  FcPatternAddInteger(pat, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
  FcCharSet* cs = FcCharSetCreate();
  FcCharSetAddChar(cs, cp);
  FcPatternAddCharSet(pat, FC_CHARSET, cs);
  FcConfigSubstitute(cfg, pat, FcMatchPattern);
  FcDefaultSubstitute(pat);
  FcResult res;
  FcFontSet* set = FcFontSort(cfg, pat, FcFalse, nullptr, &res);
  if (set) {
    for (int i = 0; i < set->nfont; i++) {
      FcChar8* file = nullptr;
      int idx = 0;
      if (FcPatternGetString(set->fonts[i], FC_FILE, 0, &file) != FcResultMatch) continue;
      FcPatternGetInteger(set->fonts[i], FC_INDEX, 0, &idx);
      int fi = openFace((const char*)file, idx);
      if (fi >= 0 && FT_Get_Char_Index(faces_[fi].ft, cp) != 0) { found = fi; break; }
    }
    FcFontSetDestroy(set);
  }
  FcCharSetDestroy(cs);
  FcPatternDestroy(pat);
  cpFace_[key] = found;
  return found;
}

static void setPixelSize(FT_Face face, float size) {
  FT_Set_Char_Size(face, 0, (FT_F26Dot6)std::lround(size * 64.0f), 72, 72);
}

float TextEngine::ascent(float size, bool bold) {
  int fi = primaryFace(bold);
  if (fi < 0) return size * 0.8f;
  FT_Face f = faces_[fi].ft;
  setPixelSize(f, size);
  return f->size->metrics.ascender / 64.0f;
}

float TextEngine::descent(float size, bool bold) {
  int fi = primaryFace(bold);
  if (fi < 0) return size * 0.2f;
  FT_Face f = faces_[fi].ft;
  setPixelSize(f, size);
  return -f->size->metrics.descender / 64.0f;
}

float TextEngine::lineHeight(float size, bool bold) {
  int fi = primaryFace(bold);
  if (fi < 0) return size * 1.2f;
  FT_Face f = faces_[fi].ft;
  setPixelSize(f, size);
  return f->size->metrics.height / 64.0f;
}

float TextEngine::shape(std::string_view text, float size, bool bold, std::vector<TextGlyph>& out) {
  float penX = 0;
  size_t i = 0;
  while (i < text.size()) {
    uint32_t cp; size_t n = nextCp(text, i, cp);
    int fi = faceForCodepoint(cp, bold);
    if (fi < 0) { i += n; continue; }
    size_t start = i;
    i += n;
    while (i < text.size()) {
      uint32_t cp2; size_t n2 = nextCp(text, i, cp2);
      int f2 = faceForCodepoint(cp2, bold);
      if (f2 != fi) break;
      i += n2;
    }
    std::string run(text.substr(start, i - start));
    Face& face = faces_[fi];
    FT_Face ft = face.ft;
    setPixelSize(ft, size);

    hb_face_t* hbface = hb_ft_face_create_referenced(ft);
    hb_font_t* hbf = hb_font_create(hbface);
    int scale = (int)std::lround(size * 64.0f);
    hb_font_set_scale(hbf, scale, scale);
    hb_ot_font_set_funcs(hbf);
    hb_buffer_t* buf = hb_buffer_create();
    hb_buffer_add_utf8(buf, run.data(), (int)run.size(), 0, (int)run.size());
    hb_buffer_guess_segment_properties(buf);
    hb_shape(hbf, buf, nullptr, 0);
    unsigned count = 0;
    hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buf, &count);
    hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buf, &count);
    for (unsigned gi = 0; gi < count; gi++) {
      uint32_t gid = infos[gi].codepoint;
      uint64_t key = ((uint64_t)fi << 56) ^ ((uint64_t)scale << 28) ^ gid;
      auto it = glyphs_.find(key);
      if (it == glyphs_.end()) {
        CachedGlyph cg;
        cg.empty = true;
        cg.advance = 0;
        if (FT_Load_Glyph(ft, gid, FT_LOAD_DEFAULT) == 0) {
          cg.advance = ft->glyph->metrics.horiAdvance / 64.0f;
          if (FT_Render_Glyph(ft->glyph, FT_RENDER_MODE_NORMAL) == 0) {
            FT_GlyphSlot slot = ft->glyph;
            cg.bearingX = slot->bitmap_left;
            cg.bearingY = slot->bitmap_top;
            cg.w = slot->bitmap.width;
            cg.h = slot->bitmap.rows;
            if (cg.w > 0 && cg.h > 0) {
              if (penX_ + cg.w + 1 > atlasSize_) { penX_ = 0; penY_ += rowH_ + 1; rowH_ = 0; }
              if (penY_ + cg.h > atlasSize_) { cg.w = cg.h = 0; }
              else {
                cg.ax = penX_; cg.ay = penY_;
                penX_ += cg.w + 1;
                rowH_ = std::max(rowH_, cg.h);
                // Upload each glyph row into the atlas.
                if (slot->bitmap.pitch == cg.w) {
                  vk_->updateTextureR8(atlas_, cg.ax, cg.ay, cg.w, cg.h, slot->bitmap.buffer);
                } else {
                  std::vector<uint8_t> tmp((size_t)cg.w * cg.h);
                  for (int r = 0; r < cg.h; r++) memcpy(&tmp[(size_t)r * cg.w], slot->bitmap.buffer + r * slot->bitmap.pitch, cg.w);
                  vk_->updateTextureR8(atlas_, cg.ax, cg.ay, cg.w, cg.h, tmp.data());
                }
                cg.empty = false;
                cg.rasterized = true;
              }
            }
          }
        }
        it = glyphs_.emplace(key, cg).first;
      }
      const CachedGlyph& cg = it->second;
      float gx = penX + pos[gi].x_offset / 64.0f + cg.bearingX;
      float gy = -(pos[gi].y_offset / 64.0f) - cg.bearingY;
      if (cg.rasterized && cg.w > 0 && cg.h > 0) {
        TextGlyph tg;
        tg.x = gx; tg.y = gy; tg.w = (float)cg.w; tg.h = (float)cg.h;
        tg.u0 = cg.ax / (float)atlasSize_; tg.v0 = cg.ay / (float)atlasSize_;
        tg.u1 = (cg.ax + cg.w) / (float)atlasSize_; tg.v1 = (cg.ay + cg.h) / (float)atlasSize_;
        out.push_back(tg);
      }
      penX += pos[gi].x_advance / 64.0f;
    }
    hb_buffer_destroy(buf);
    hb_font_destroy(hbf);
    hb_face_destroy(hbface);
  }
  return penX;
}

float TextEngine::measure(std::string_view text, float size, bool bold) {
  std::vector<TextGlyph> tmp;
  return shape(text, size, bold, tmp);
}

} // namespace gf
