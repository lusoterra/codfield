#include "audio/audio.h"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include <cstdio>
#include <vector>

#include "util.h"

namespace gf {

bool Audio::init(const std::string& assetsRoot) {
  if (engine_) shutdown();
  root_ = assetsRoot;
  auto* engine = new ma_engine();
  ma_engine_config cfg = ma_engine_config_init();
  cfg.noAutoStart = 0;
  if (ma_engine_init(&cfg, engine) != MA_SUCCESS) {
    // No audio device (headless, CI): keep silent instead of failing startup.
    delete engine;
    return false;
  }
  engine_ = engine;
  enabled_ = true;
  setVolume(volume_, muted_);
  return true;
}

void Audio::shutdown() {
  if (!engine_) return;
  auto* engine = static_cast<ma_engine*>(engine_);
  ma_engine_uninit(engine);
  delete engine;
  engine_ = nullptr;
  enabled_ = false;
}

void Audio::setVolume(int volume, bool muted) {
  volume_ = volume;
  muted_ = muted;
  if (!engine_) return;
  auto* engine = static_cast<ma_engine*>(engine_);
  // A little quieter than the browser default so effects do not startle.
  ma_engine_set_volume(engine, muted ? 0.0f : (float)volume / 100.0f * 0.45f);
}

void Audio::play(const std::string& name) {
  if (!engine_ || muted_ || volume_ == 0 || name.empty()) return;
  auto* engine = static_cast<ma_engine*>(engine_);
  std::string path = pathJoin(pathJoin(root_, "audio"), name + ".mp3");
  ma_engine_play_sound(engine, path.c_str(), nullptr);
}

void Audio::playFile(const std::string& path) {
  if (!engine_ || muted_ || volume_ == 0 || path.empty()) return;
  auto* engine = static_cast<ma_engine*>(engine_);
  ma_engine_play_sound(engine, path.c_str(), nullptr);
}

} // namespace gf
