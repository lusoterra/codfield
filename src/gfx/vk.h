#pragma once
#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>
#include <vector>

#include "util.h"

namespace gf {

using Texture = uint32_t;
constexpr Texture kNoTexture = 0;

struct Vertex {
  float x, y;        // physical pixel position
  float u, v;        // texture coords
  float r, g, b, a;  // color
  float lx, ly;      // local position relative to rect center (physical pixels)
  float hx, hy;      // half size (physical pixels)
  float mode;        // 0 texture, 1 rounded rect, 2 soft shadow
  float radius;      // corner radius (physical)
  float border;      // border width (physical), 0 = none
  float softness;    // shadow softness
  float r2, g2, b2, a2; // border / second color
};
static_assert(sizeof(Vertex) == 80, "vertex layout");

struct DrawCmd {
  Texture tex;
  VkRect2D scissor;
  uint32_t first;
  uint32_t count;
};

class VkRenderer {
 public:
  bool init(SDL_Window* window, std::string* error);
  void shutdown();
  bool beginFrame(Color clear);
  void endFrame();
  void waitIdle();
  void notifyResize();
  // force=true rebuilds even when the pixel size looks unchanged (e.g. after
  // VK_ERROR_OUT_OF_DATE at the same size, or a partial earlier failure).
  bool recreateSwapchain(bool force = false);

  VkExtent2D extent() const { return extent_; }
  bool frameActive() const { return frameActive_; }
  float dpiScale() const { return dpiScale_; }

  Texture createTextureRGBA(const uint8_t* rgba, int w, int h);
  Texture createGlyphAtlas(int size);
  void updateTextureRGBA(Texture t, int x, int y, int w, int h, const uint8_t* rgba);
  void updateTextureR8(Texture t, int x, int y, int w, int h, const uint8_t* data);
  void destroyTexture(Texture t);
  int textureWidth(Texture t) const;
  int textureHeight(Texture t) const;

  // Immediate geometry submission for the current frame.
  void setScissor(const Rect& physical);
  void draw(Texture tex, const Vertex* verts, size_t count);
  void requestScreenshot(const std::string& path) { screenshotPath_ = path; }

  std::string lastError;

 private:
  struct Tex {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    int w = 0, h = 0;
    bool r8 = false;
    bool mipmapped = false;
    uint32_t mipLevels = 1;
    bool mipsReady = false; // levels above 0 hold generated data (not UNDEFINED)
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
  };

  bool createInstance();
  bool pickDevice();
  bool createDevice();
  bool createSwapchain();
  bool createFramebuffers();
  bool createRenderPass();
  bool createPipeline();
  bool createCommandBuffers();
  bool createSync();
  uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props);
  bool createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, VkBuffer& buf, VkDeviceMemory& mem);
  bool uploadImage(VkImage image, int x, int y, int w, int h, const void* data, size_t bytesPerPixel, bool r8);
  void transitionImage(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                       VkAccessFlags srcAccess, VkAccessFlags dstAccess, VkPipelineStageFlags srcStage,
                       VkPipelineStageFlags dstStage, uint32_t level = 0);
  struct PendingUpload {
    Texture tex = 0;
    int x = 0, y = 0, w = 0, h = 0;
    std::vector<uint8_t> data;
  };
  void flushUploads(uint32_t slot);
  void destroyBuffer(VkBuffer& buf, VkDeviceMemory& mem);
  // Recreates a frame slot's fence in signaled state after a begin/submit
  // failure left it unsignaled, so the next vkWaitForFences cannot hang forever.
  void resetFenceSignaled(uint32_t slot);
  Texture createTextureInternal(int w, int h, int bytesPerPixel, VkFormat format, bool mipmapped = false);
  void queueUpload(Texture t, int x, int y, int w, int h, const void* data, size_t size);
  std::vector<PendingUpload> uploads_;
  std::vector<VkDeviceSize> uploadOffsets_;
  // Per-frame-in-flight resources: the CPU may record the next frame while
  // the GPU still runs the previous one, so each slot owns its fence,
  // semaphores, vertex buffer and upload staging buffer. A slot's resources
  // are only rewritten once its fence has been waited on again, which is
  // what makes the overlap safe.
  static constexpr uint32_t kFramesInFlight = 2;
  struct FrameSlot {
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore semImageAvailable = VK_NULL_HANDLE;
    VkSemaphore semRenderFinished = VK_NULL_HANDLE;
    VkBuffer vbo = VK_NULL_HANDLE;
    VkDeviceMemory vboMem = VK_NULL_HANDLE;
    VkDeviceSize vboCap = 0;
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMem = VK_NULL_HANDLE;
    VkDeviceSize stagingCap = 0;
    VkCommandBuffer uploadCmd = VK_NULL_HANDLE;
    bool uploadCmdPending = false; // freed when the slot is flushed again
  };
  std::vector<FrameSlot> slots_;
  uint32_t curSlot_ = 0;

  SDL_Window* window_ = nullptr;
  VkInstance instance_ = VK_NULL_HANDLE;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkPhysicalDevice phys_ = VK_NULL_HANDLE;
  VkDevice dev_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  uint32_t queueFamily_ = 0;
  VkSurfaceFormatKHR surfaceFormat_{};
  VkExtent2D extent_{};
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  std::vector<VkImage> swapImages_;
  std::vector<VkImageView> swapViews_;
  std::vector<VkFramebuffer> framebuffers_;
  VkRenderPass renderPass_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
  VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
  VkPipeline pipeline_ = VK_NULL_HANDLE;
  VkSampler sampler_ = VK_NULL_HANDLE;
  VkSampler samplerMip_ = VK_NULL_HANDLE; // trilinear, for the glyph atlas
  VkDescriptorPool descPool_ = VK_NULL_HANDLE;
  VkCommandPool cmdPool_ = VK_NULL_HANDLE;
  std::vector<VkCommandBuffer> cmdBufs_;
  VkBuffer readbackBuf_ = VK_NULL_HANDLE;
  VkDeviceMemory readbackMem_ = VK_NULL_HANDLE;
  VkDeviceSize readbackCap_ = 0;

  uint32_t imageIndex_ = 0;
  uint32_t frame_ = 0;
  bool frameActive_ = false;
  bool swapDirty_ = false;
  bool swapchainReady_ = false; // swapchain + render pass + framebuffers all built
  float dpiScale_ = 1.0f;

  std::vector<Tex> textures_;
  std::vector<Vertex> frameVerts_;
  std::vector<DrawCmd> frameCmds_;
  VkRect2D currentScissor_{};
  bool scissorSet_ = false;

  std::string screenshotPath_;
};

} // namespace gf
