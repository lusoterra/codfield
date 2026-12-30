#pragma once
#include <string>

namespace gf {

class Audio {
 public:
  Audio() = default;
  Audio(const Audio&) = delete;
  Audio& operator=(const Audio&) = delete;
  Audio(Audio&&) = delete;
  Audio& operator=(Audio&&) = delete;
  ~Audio() { shutdown(); }

  bool init(const std::string& assetsRoot);
  void shutdown();
  void setVolume(int volume, bool muted);
  void play(const std::string& name);
  // Plays an audio file by full path (streamed mod sound overrides).
  void playFile(const std::string& path);
  bool enabled() const { return enabled_; }

 private:
  void* engine_ = nullptr;
  std::string root_;
  int volume_ = 50;
  bool muted_ = false;
  bool enabled_ = false;
};

} // namespace gf
