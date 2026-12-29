#include <SDL3/SDL.h>
#include <cstdio>
#include <cstring>
#include <string>

#include "config.h"
#include "gfx/image.h"
#include "gfx/painter.h"
#include "gfx/text.h"
#include "gfx/vk.h"
#include "util.h"

using namespace gf;

int main(int argc, char** argv) {
  std::string shot;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) shot = argv[++i];
  }
  if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
  SDL_Window* win = SDL_CreateWindow("God Field", 1280, 800, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!win) { fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError()); return 1; }
  std::string err;
  VkRenderer vk;
  if (!vk.init(win, &err)) { fprintf(stderr, "vk: %s\n", err.c_str()); return 1; }
  TextEngine te;
  if (!te.init(&vk, "", &err)) { fprintf(stderr, "text: %s\n", err.c_str()); return 1; }
  Painter p;
  if (!p.init(&vk, &te, &err)) { fprintf(stderr, "painter: %s\n", err.c_str()); return 1; }
  ImageCache images;
  images.init(&vk, GF_SOURCE_ASSETS);

  if (!shot.empty()) vk.requestScreenshot(shot);
  bool running = true;
  int frames = 0;
  while (running) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
      if (ev.type == SDL_EVENT_QUIT) running = false;
      if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE) running = false;
      if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) vk.notifyResize();
    }
    if (!shot.empty() && frames >= 3) break;
    if (!vk.beginFrame(Color::hex(0x55bb99))) continue;
    p.beginFrame();
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(win, &pw, &ph);
    float frameScale = std::min({1.0f, (pw - 16.0f) / 1080.0f, (ph - 16.0f) / 720.0f});
    float ox = (pw - 1080.0f * frameScale) / 2.0f, oy = (ph - 720.0f * frameScale) / 2.0f;
    p.setTransform(frameScale, ox, oy);
    p.rect(0, 0, 1080, 720, Color::hex(0x008f6f));
    p.rect(0, 30, 1080, 660, Color::hex(0x77bb33), 20);
    p.rect(90, 120, 900, 300, Color::hex(0xeeffee), 30, 4, Color::hex(0x006f8f));
    p.text("God Field", 540, 140, 90, true, Color::hex(0x008f6f), 110, Align::Center, 900);
    p.text("Native client - hello", 540, 260, 36, false, Color::hex(0x4f4f4f), 50, Align::Center, 900);
    Texture logo = images.asset("/images/logo.webp");
    if (logo != kNoTexture) p.image(logo, 245, 300, 590, 190);
    Texture arrow = images.svg("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"currentColor\"><path d=\"M1,21H23L12,2\"/></svg>", 64, 64);
    p.icon(arrow, 20, 20, 24, 24, Color::hex(0xeeffee));
    vk.endFrame();
    frames++;
  }
  vk.shutdown();
  SDL_DestroyWindow(win);
  SDL_Quit();
  return 0;
}
