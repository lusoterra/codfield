#include "gfx/text.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H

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

bool TextEngine::init(VkRenderer* vk, const std::string& bundledFont, std::string* error) {
  vk_ = vk;
  bundledFont_ = bundledFont;
  // A/B rendering mode: "super" (default), "light" (1:1 light-hinted
  // coverage) or "light-snap" (light + whole-pixel glyph placement).
  if (const char* m = getenv("GODFIELD_TEXT_MODE")) {
    if (!strcmp(m, "light")) { mode_ = Mode::Light; supersample_ = 1; }
    else if (!strcmp(m, "light-snap")) { mode_ = Mode::LightSnap; supersample_ = 1; }
    else mode_ = Mode::Super;
  }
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

void TextEngine::beginFrame() {
  if (!atlasFull_) return;
  // The atlas filled up last frame (some glyphs were dropped). Every glyph
  // upload includes its zero padding, so the atlas can simply be repacked.
  atlasFull_ = false;
  penX_ = penY_ = rowH_ = 0;
  glyphs_.clear();
}

int TextEngine::openFace(const std::string& path, int index, float varWeight) {
  std::string key = path + "#" + std::to_string(index) + "#" + std::to_string((int)varWeight);
  auto it = faceIndex_.find(key);
  if (it != faceIndex_.end()) return it->second;
  FT_Face ft = nullptr;
  if (FT_New_Face((FT_Library)ftLib_, path.c_str(), index, &ft) != 0) return -1;
  if (varWeight > 0) {
    // Pin the variable font's 'wght' axis so this face renders at one weight.
    FT_MM_Var* mm = nullptr;
    if (FT_Get_MM_Var(ft, &mm) != 0 || !mm) return -1;
    bool ok = false;
    for (FT_UInt i = 0; i < mm->num_axis; i++) {
      if (mm->axis[i].tag == FT_MAKE_TAG('w', 'g', 'h', 't')) {
        FT_Fixed coord = (FT_Fixed)(varWeight * 65536.0f);
        ok = FT_Set_Var_Design_Coordinates(ft, 1, &coord) == 0;
        break;
      }
    }
    FT_Done_MM_Var((FT_Library)ftLib_, mm);
    if (!ok) { FT_Done_Face(ft); return -1; }
  }
  Face f;
  f.ft = ft;
  f.id = faces_.size() + 1;
  f.path = path;
  f.index = index;
  f.varWeight = varWeight;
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
  // Prefer the bundled variable Roboto (the web client's font) at the right weight.
  if (!bundledFont_.empty()) {
    int fi = openFace(bundledFont_, 0, bold ? 700.0f : 400.0f);
    if (fi >= 0) { primary_[slot] = fi; return fi; }
  }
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
  return shapeImpl(text, size, bold, out, true);
}

float TextEngine::measure(std::string_view text, float size, bool bold) {
  std::vector<TextGlyph> tmp;
  return shapeImpl(text, size, bold, tmp, false);
}

float TextEngine::shapeImpl(std::string_view text, float size, bool bold, std::vector<TextGlyph>& out, bool rasterize) {
  // Glyph bitmaps are rasterized at this size (physical px, before supersampling).
  // Quantizing to half pixels bounds the cache/atlas when the window is resized
  // continuously, at the cost of at most a quarter pixel of glyph size error.
  float rasterPx = std::max(1.0f, std::round(size * 2.0f) / 2.0f);
  int rasterScale = (int)std::lround(rasterPx * supersample_ * 64.0f); // 26.6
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
    if (rasterize) {
      FT_Set_Char_Size(ft, 0, (FT_F26Dot6)rasterScale, 72, 72);
    }

    // Shape at the quantized raster size, not the raw physical size: the
    // bitmap, its bearings and its advances then come from one scale, and a
    // continuously resized window cannot mint an unbounded number of cached
    // HarfBuzz fonts (the glyph cache was already bounded by this grid, the
    // hb cache was not - it quantized to 1/64 px).
    int scale = (int)std::lround(rasterPx * 64.0f);
    uint64_t hbKey = ((uint64_t)(uint32_t)fi << 32) | (uint32_t)scale;
    hb_font_t* hbf = nullptr;
    auto hbit = hbFonts_.find(hbKey);
    if (hbit != hbFonts_.end()) {
      hbf = hbit->second.font;
    } else {
      hb_face_t* hbface = hb_ft_face_create_referenced(ft);
      hbf = hb_font_create(hbface);
      hb_font_set_scale(hbf, scale, scale);
      hb_ot_font_set_funcs(hbf);
      if (face.varWeight > 0) {
        hb_variation_t var{0, 0};
        var.tag = HB_TAG('w', 'g', 'h', 't');
        var.value = face.varWeight;
        hb_font_set_variations(hbf, &var, 1);
      }
      hbFonts_[hbKey] = HBFont{hbface, hbf};
    }
    if (!hbBuffer_) hbBuffer_ = hb_buffer_create();
    hb_buffer_t* buf = hbBuffer_;
    hb_buffer_reset(buf);
    hb_buffer_add_utf8(buf, run.data(), (int)run.size(), 0, (int)run.size());
    hb_buffer_guess_segment_properties(buf);
    hb_shape(hbf, buf, nullptr, 0);
    unsigned count = 0;
    hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buf, &count);
    hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buf, &count);
    for (unsigned gi = 0; gi < count; gi++) {
      uint32_t gid = infos[gi].codepoint;
      CachedGlyph cg;
      bool haveGlyph = false;
      if (rasterize) {
        // Layout (advances/bearings below) uses unhinted metrics, so bitmaps are
        // rasterized unhinted too. Hinted bitmaps against unhinted advances made
        // glyphs overlap or gap erratically compared to the browser.
        uint64_t key = ((uint64_t)(uint32_t)fi << 48) | ((uint64_t)(uint32_t)rasterScale << 24) | (gid & 0xFFFFFFu);
        auto it = glyphs_.find(key);
        if (it == glyphs_.end()) {
          CachedGlyph nc;
          nc.empty = true;
          // Super mode rasterizes unhinted (layout advances below are unhinted
          // too; hinted bitmaps against unhinted advances made glyphs overlap
          // or gap erratically compared to the browser). The light modes are
          // the 1:1 comparison path: FreeType light hinting - the same engine
          // setting SDL_ttf's TTF_HINTING_LIGHT drives - with plain coverage.
          int loadFlags = (mode_ == Mode::Super ? (int)FT_LOAD_NO_HINTING : (int)FT_LOAD_TARGET_LIGHT) |
                          FT_LOAD_NO_BITMAP;
          if (FT_Load_Glyph(ft, gid, loadFlags) == 0 &&
              FT_Render_Glyph(ft->glyph, FT_RENDER_MODE_NORMAL) == 0) {
            FT_GlyphSlot slot = ft->glyph;
            if (slot->bitmap.pixel_mode == FT_PIXEL_MODE_GRAY && slot->bitmap.pitch > 0) {
              nc.bearingX = slot->bitmap_left / (float)supersample_;
              nc.bearingY = slot->bitmap_top / (float)supersample_;
              nc.w = (int)slot->bitmap.width;
              nc.h = (int)slot->bitmap.rows;
              if (nc.w > 0 && nc.h > 0) {
                int needW = nc.w + 2 * kPad, needH = nc.h + 2 * kPad;
                if (penX_ + needW > atlasSize_) { penX_ = 0; penY_ += rowH_; rowH_ = 0; }
                if (penY_ + needH > atlasSize_) {
                  atlasFull_ = true; // dropped this frame; repacked in beginFrame()
                  nc.w = nc.h = 0;
                } else {
                  nc.ax = penX_ + kPad; nc.ay = penY_ + kPad;
                  penX_ += needW;
                  rowH_ = std::max(rowH_, needH);
                  // Upload the glyph with a zero border so linear filtering at
                  // the quad edges cannot bleed into neighbouring glyphs. This
                  // also makes atlas reset possible without a full clear.
                  int uw = nc.w + 2 * kPad, uh = nc.h + 2 * kPad;
                  glyphTmp_.assign((size_t)uw * uh, 0);
                  for (int r = 0; r < nc.h; r++)
                    memcpy(&glyphTmp_[(size_t)(r + kPad) * uw + kPad], slot->bitmap.buffer + r * slot->bitmap.pitch, nc.w);
                  vk_->updateTextureR8(atlas_, nc.ax - kPad, nc.ay - kPad, uw, uh, glyphTmp_.data());
                  nc.empty = false;
                  nc.rasterized = true;
                }
              }
            }
          }
          it = glyphs_.emplace(key, nc).first;
        }
        cg = it->second;
        haveGlyph = cg.rasterized && cg.w > 0 && cg.h > 0;
      }
      if (rasterize && haveGlyph) {
        float gx = penX + pos[gi].x_offset / 64.0f + cg.bearingX;
        float gy = -(pos[gi].y_offset / 64.0f) - cg.bearingY;
        TextGlyph tg;
        tg.x = gx; tg.y = gy;
        tg.w = cg.w / (float)supersample_; tg.h = cg.h / (float)supersample_;
        tg.u0 = cg.ax / (float)atlasSize_; tg.v0 = cg.ay / (float)atlasSize_;
        tg.u1 = (cg.ax + cg.w) / (float)atlasSize_; tg.v1 = (cg.ay + cg.h) / (float)atlasSize_;
        out.push_back(tg);
      }
      penX += pos[gi].x_advance / 64.0f;
    }
  }
  return penX;
}

} // namespace gf
