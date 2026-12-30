#include "gfx/vk.h"

#include <SDL3/SDL_vulkan.h>

#include <cstring>
#include <cstdio>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "shaders.h"

namespace gf {


bool VkRenderer::init(SDL_Window* window, std::string* error) {
  window_ = window;
  if (!createInstance()) { if (error) *error = lastError; return false; }
  if (!pickDevice()) { if (error) *error = lastError; return false; }
  if (!createDevice()) { if (error) *error = lastError; return false; }
  if (!createSwapchain()) { if (error) *error = lastError; return false; }
  if (!createRenderPass()) { if (error) *error = lastError; return false; }
  if (!createFramebuffers()) { if (error) *error = lastError; return false; }
  swapchainReady_ = true;
  if (!createPipeline()) { if (error) *error = lastError; return false; }
  if (!createCommandBuffers()) { if (error) *error = lastError; return false; }
  if (!createSync()) { if (error) *error = lastError; return false; }
  textures_.clear();
  textures_.push_back(Tex{}); // index 0 unused
  return true;
}

bool VkRenderer::createInstance() {
  unsigned extCount = 0;
  const char* const* exts = SDL_Vulkan_GetInstanceExtensions(&extCount);
  if (!exts) { lastError = std::string("SDL_Vulkan_GetInstanceExtensions: ") + SDL_GetError(); return false; }
  VkApplicationInfo app{};
  app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.pApplicationName = "God Field";
  app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
  app.pEngineName = "godfield-native";
  app.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  ci.pApplicationInfo = &app;
  ci.enabledExtensionCount = extCount;
  ci.ppEnabledExtensionNames = exts;
  VkResult r = vkCreateInstance(&ci, nullptr, &instance_);
  if (r != VK_SUCCESS) { lastError = "vkCreateInstance failed: " + std::to_string(r); return false; }
  if (!SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_)) {
    lastError = std::string("SDL_Vulkan_CreateSurface: ") + SDL_GetError();
    return false;
  }
  return true;
}

bool VkRenderer::pickDevice() {
  uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance_, &count, nullptr);
  if (count == 0) { lastError = "No Vulkan physical devices"; return false; }
  std::vector<VkPhysicalDevice> devs(count);
  vkEnumeratePhysicalDevices(instance_, &count, devs.data());
  VkPhysicalDevice best = VK_NULL_HANDLE;
  int bestScore = -1;
  for (auto d : devs) {
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(d, &props);
    uint32_t qcount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(d, &qcount, nullptr);
    std::vector<VkQueueFamilyProperties> qs(qcount);
    vkGetPhysicalDeviceQueueFamilyProperties(d, &qcount, qs.data());
    for (uint32_t i = 0; i < qcount; i++) {
      VkBool32 present = VK_FALSE;
      vkGetPhysicalDeviceSurfaceSupportKHR(d, i, surface_, &present);
      if ((qs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
        int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
                  : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
        if (score > bestScore) { bestScore = score; best = d; queueFamily_ = i; }
        break;
      }
    }
  }
  if (!best) { lastError = "No Vulkan device with graphics+present queue"; return false; }
  phys_ = best;
  return true;
}

bool VkRenderer::createDevice() {
  float prio = 1.0f;
  VkDeviceQueueCreateInfo qi{};
  qi.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
  qi.queueFamilyIndex = queueFamily_;
  qi.queueCount = 1;
  qi.pQueuePriorities = &prio;
  const char* exts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
  VkDeviceCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  ci.queueCreateInfoCount = 1;
  ci.pQueueCreateInfos = &qi;
  ci.enabledExtensionCount = 1;
  ci.ppEnabledExtensionNames = exts;
  VkResult r = vkCreateDevice(phys_, &ci, nullptr, &dev_);
  if (r != VK_SUCCESS) { lastError = "vkCreateDevice failed: " + std::to_string(r); return false; }
  vkGetDeviceQueue(dev_, queueFamily_, 0, &queue_);

  VkDescriptorSetLayoutBinding b{};
  b.binding = 0;
  b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  b.descriptorCount = 1;
  b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  VkDescriptorSetLayoutCreateInfo dl{};
  dl.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  dl.bindingCount = 1;
  dl.pBindings = &b;
  if (vkCreateDescriptorSetLayout(dev_, &dl, nullptr, &setLayout_) != VK_SUCCESS) {
    lastError = "descriptor set layout failed"; return false;
  }
  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4096};
  VkDescriptorPoolCreateInfo pi{};
  pi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  pi.maxSets = 4096;
  pi.poolSizeCount = 1;
  pi.pPoolSizes = &ps;
  if (vkCreateDescriptorPool(dev_, &pi, nullptr, &descPool_) != VK_SUCCESS) {
    lastError = "descriptor pool failed"; return false;
  }
  VkSamplerCreateInfo si{};
  si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  si.magFilter = VK_FILTER_LINEAR;
  si.minFilter = VK_FILTER_LINEAR;
  si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  si.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  si.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  si.maxLod = 0.0f;
  if (vkCreateSampler(dev_, &si, nullptr, &sampler_) != VK_SUCCESS) {
    lastError = "sampler failed"; return false;
  }
  si.minFilter = VK_FILTER_LINEAR;
  si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
  // Bias one level up: at the atlas's 4x minification, unbiased trilinear
  // sampling hits the level whose texels are screen-sized, and bilinear
  // filtering between them adds a second tent kernel on top of the box
  // prefilter, widening every edge to ~2px. One level up keeps the
  // prefiltered samples at half-pixel spacing for a ~1px ramp.
  si.mipLodBias = -1.0f;
  si.maxLod = 16.0f;
  if (vkCreateSampler(dev_, &si, nullptr, &samplerMip_) != VK_SUCCESS) {
    lastError = "sampler failed"; return false;
  }
  return true;
}

bool VkRenderer::createSwapchain() {
  VkSurfaceCapabilitiesKHR caps;
  vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys_, surface_, &caps);
  uint32_t fmtCount = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface_, &fmtCount, nullptr);
  std::vector<VkSurfaceFormatKHR> formats(fmtCount);
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface_, &fmtCount, formats.data());
  VkSurfaceFormatKHR chosen = formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : formats[0];
  for (auto& f : formats) {
    if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
        f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { chosen = f; break; }
  }
  surfaceFormat_ = chosen;
  VkExtent2D ext = caps.currentExtent;
  if (ext.width == 0xFFFFFFFFu) {
    int w = 1, h = 1;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    ext = {(uint32_t)std::max(1, w), (uint32_t)std::max(1, h)};
  }
  ext.width = std::clamp(ext.width, caps.minImageExtent.width, caps.maxImageExtent.width);
  ext.height = std::clamp(ext.height, caps.minImageExtent.height, caps.maxImageExtent.height);
  extent_ = ext;
  uint32_t imageCount = caps.minImageCount + 1;
  if (caps.maxImageCount && imageCount > caps.maxImageCount) imageCount = caps.maxImageCount;
  VkSwapchainCreateInfoKHR ci{};
  ci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
  ci.surface = surface_;
  ci.minImageCount = imageCount;
  ci.imageFormat = surfaceFormat_.format;
  ci.imageColorSpace = surfaceFormat_.colorSpace;
  ci.imageExtent = extent_;
  ci.imageArrayLayers = 1;
  ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ci.preTransform = caps.currentTransform;
  ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  // Prefer mailbox (latest frame wins: low latency, no FIFO queue buildup
  // judder), then relaxed FIFO; plain FIFO is the guaranteed fallback.
  ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
  {
    uint32_t modeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(phys_, surface_, &modeCount, nullptr);
    std::vector<VkPresentModeKHR> modes(modeCount);
    if (modeCount) vkGetPhysicalDeviceSurfacePresentModesKHR(phys_, surface_, &modeCount, modes.data());
    bool hasMailbox = false, hasRelaxed = false;
    for (auto m : modes) {
      if (m == VK_PRESENT_MODE_MAILBOX_KHR) hasMailbox = true;
      if (m == VK_PRESENT_MODE_FIFO_RELAXED_KHR) hasRelaxed = true;
    }
    if (hasMailbox) ci.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
    else if (hasRelaxed) ci.presentMode = VK_PRESENT_MODE_FIFO_RELAXED_KHR;
  }
  ci.clipped = VK_TRUE;
  // Destroy the previous swapchain before creating the new one. Wayland compositors
  // (KWin with wp_fifo_manager_v1) terminate the connection if two swapchains exist
  // for the same surface, and the Vulkan specification only allows a single swapchain
  // per surface unless the old one is passed as oldSwapchain.
  for (auto fb : framebuffers_) vkDestroyFramebuffer(dev_, fb, nullptr);
  framebuffers_.clear();
  for (auto v : swapViews_) vkDestroyImageView(dev_, v, nullptr);
  swapViews_.clear();
  swapImages_.clear();
  if (swapchain_) {
    vkDestroySwapchainKHR(dev_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
  }
  if (vkCreateSwapchainKHR(dev_, &ci, nullptr, &swapchain_) != VK_SUCCESS) {
    lastError = "vkCreateSwapchainKHR failed"; return false;
  }
  uint32_t sc = 0;
  vkGetSwapchainImagesKHR(dev_, swapchain_, &sc, nullptr);
  swapImages_.resize(sc);
  vkGetSwapchainImagesKHR(dev_, swapchain_, &sc, swapImages_.data());
  for (auto img : swapImages_) {
    VkImageViewCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = surfaceFormat_.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view;
    if (vkCreateImageView(dev_, &vi, nullptr, &view) != VK_SUCCESS) { lastError = "swapchain view failed"; return false; }
    swapViews_.push_back(view);
  }
  return true;
}

bool VkRenderer::createFramebuffers() {
  for (auto fb : framebuffers_) vkDestroyFramebuffer(dev_, fb, nullptr);
  framebuffers_.clear();
  for (size_t i = 0; i < swapViews_.size(); i++) {
    VkFramebufferCreateInfo fi{};
    fi.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fi.renderPass = renderPass_;
    fi.attachmentCount = 1;
    fi.pAttachments = &swapViews_[i];
    fi.width = extent_.width;
    fi.height = extent_.height;
    fi.layers = 1;
    VkFramebuffer fb;
    if (vkCreateFramebuffer(dev_, &fi, nullptr, &fb) != VK_SUCCESS) { lastError = "framebuffer failed"; return false; }
    framebuffers_.push_back(fb);
  }
  return true;
}

bool VkRenderer::createRenderPass() {
  VkAttachmentDescription color{};
  color.format = surfaceFormat_.format;
  color.samples = VK_SAMPLE_COUNT_1_BIT;
  color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sub{};
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.colorAttachmentCount = 1;
  sub.pColorAttachments = &ref;
  VkSubpassDependency dep{};
  dep.srcSubpass = VK_SUBPASS_EXTERNAL;
  dep.dstSubpass = 0;
  dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.srcAccessMask = 0;
  dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  VkRenderPassCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  ci.attachmentCount = 1;
  ci.pAttachments = &color;
  ci.subpassCount = 1;
  ci.pSubpasses = &sub;
  ci.dependencyCount = 1;
  ci.pDependencies = &dep;
  if (renderPass_) vkDestroyRenderPass(dev_, renderPass_, nullptr);
  if (vkCreateRenderPass(dev_, &ci, nullptr, &renderPass_) != VK_SUCCESS) {
    lastError = "render pass failed"; return false;
  }
  return true;
}

bool VkRenderer::createPipeline() {
  // Safe to call again after swapchain recreation (the surface format, and
  // therefore the render pass, may have changed; the old pipeline is invalid).
  if (pipeline_) { vkDestroyPipeline(dev_, pipeline_, nullptr); pipeline_ = VK_NULL_HANDLE; }
  if (pipelineLayout_) { vkDestroyPipelineLayout(dev_, pipelineLayout_, nullptr); pipelineLayout_ = VK_NULL_HANDLE; }
  VkShaderModule vert = VK_NULL_HANDLE, frag = VK_NULL_HANDLE;
  auto makeMod = [&](const uint8_t* data, size_t size, VkShaderModule& out) {
    VkShaderModuleCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = size;
    ci.pCode = (const uint32_t*)data;
    return vkCreateShaderModule(dev_, &ci, nullptr, &out) == VK_SUCCESS;
  };
  if (!makeMod(kVertSpv, kVertSpvSize, vert) || !makeMod(kFragSpv, kFragSpvSize, frag)) {
    lastError = "shader module failed";
    if (vert) vkDestroyShaderModule(dev_, vert, nullptr);
    if (frag) vkDestroyShaderModule(dev_, frag, nullptr);
    return false;
  }
  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vert;
  stages[0].pName = "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = frag;
  stages[1].pName = "main";
  VkVertexInputBindingDescription bind{};
  bind.binding = 0;
  bind.stride = sizeof(Vertex);
  bind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
  VkVertexInputAttributeDescription attrs[6]{};
  attrs[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, x)};
  attrs[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, u)};
  attrs[2] = {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, r)};
  attrs[3] = {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, lx)};
  attrs[4] = {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, mode)};
  attrs[5] = {5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, r2)};
  VkPipelineVertexInputStateCreateInfo vi{};
  vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vi.vertexBindingDescriptionCount = 1;
  vi.pVertexBindingDescriptions = &bind;
  vi.vertexAttributeDescriptionCount = 6;
  vi.pVertexAttributeDescriptions = attrs;
  VkPipelineInputAssemblyStateCreateInfo ia{};
  ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo vp{};
  vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
  vp.viewportCount = 1;
  vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs{};
  rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rs.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo ms{};
  ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState ba{};
  ba.blendEnable = VK_TRUE;
  ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
  ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  ba.colorBlendOp = VK_BLEND_OP_ADD;
  ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
  ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  ba.alphaBlendOp = VK_BLEND_OP_ADD;
  ba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo cb{};
  cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  cb.attachmentCount = 1;
  cb.pAttachments = &ba;
  VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo ds{};
  ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
  ds.dynamicStateCount = 2;
  ds.pDynamicStates = dynStates;
  VkPushConstantRange pcr{};
  pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
  pcr.offset = 0;
  pcr.size = sizeof(float) * 2;
  VkPipelineLayoutCreateInfo pl{};
  pl.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pl.setLayoutCount = 1;
  pl.pSetLayouts = &setLayout_;
  pl.pushConstantRangeCount = 1;
  pl.pPushConstantRanges = &pcr;
  if (vkCreatePipelineLayout(dev_, &pl, nullptr, &pipelineLayout_) != VK_SUCCESS) {
    lastError = "pipeline layout failed";
    vkDestroyShaderModule(dev_, vert, nullptr);
    vkDestroyShaderModule(dev_, frag, nullptr);
    return false;
  }
  VkGraphicsPipelineCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  ci.stageCount = 2;
  ci.pStages = stages;
  ci.pVertexInputState = &vi;
  ci.pInputAssemblyState = &ia;
  ci.pViewportState = &vp;
  ci.pRasterizationState = &rs;
  ci.pMultisampleState = &ms;
  ci.pColorBlendState = &cb;
  ci.pDynamicState = &ds;
  ci.layout = pipelineLayout_;
  ci.renderPass = renderPass_;
  ci.subpass = 0;
  VkResult r = vkCreateGraphicsPipelines(dev_, VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline_);
  vkDestroyShaderModule(dev_, vert, nullptr);
  vkDestroyShaderModule(dev_, frag, nullptr);
  if (r != VK_SUCCESS) { lastError = "graphics pipeline failed: " + std::to_string(r); return false; }
  return true;
}

bool VkRenderer::createCommandBuffers() {
  VkCommandPoolCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  ci.queueFamilyIndex = queueFamily_;
  if (vkCreateCommandPool(dev_, &ci, nullptr, &cmdPool_) != VK_SUCCESS) { lastError = "command pool failed"; return false; }
  cmdBufs_.resize(kFramesInFlight);
  VkCommandBufferAllocateInfo ai{};
  ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  ai.commandPool = cmdPool_;
  ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  ai.commandBufferCount = (uint32_t)cmdBufs_.size();
  if (vkAllocateCommandBuffers(dev_, &ai, cmdBufs_.data()) != VK_SUCCESS) { lastError = "command buffers failed"; return false; }
  return true;
}

bool VkRenderer::createSync() {
  VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  slots_.assign(kFramesInFlight, FrameSlot{});
  for (auto& slot : slots_) {
    if (vkCreateSemaphore(dev_, &si, nullptr, &slot.semImageAvailable) != VK_SUCCESS ||
        vkCreateSemaphore(dev_, &si, nullptr, &slot.semRenderFinished) != VK_SUCCESS ||
        vkCreateFence(dev_, &fi, nullptr, &slot.fence) != VK_SUCCESS) {
      lastError = "sync objects failed"; return false;
    }
  }
  return true;
}

uint32_t VkRenderer::findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) {
  VkPhysicalDeviceMemoryProperties mp;
  vkGetPhysicalDeviceMemoryProperties(phys_, &mp);
  for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
    if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) return i;
  }
  return 0;
}

void VkRenderer::destroyBuffer(VkBuffer& buf, VkDeviceMemory& mem) {
  if (buf) vkDestroyBuffer(dev_, buf, nullptr);
  if (mem) vkFreeMemory(dev_, mem, nullptr);
  buf = VK_NULL_HANDLE;
  mem = VK_NULL_HANDLE;
}

void VkRenderer::resetFenceSignaled(uint32_t slot) {
  FrameSlot& s = slots_[slot];
  if (s.fence) vkDestroyFence(dev_, s.fence, nullptr);
  s.fence = VK_NULL_HANDLE;
  VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  vkCreateFence(dev_, &fi, nullptr, &s.fence);
}

bool VkRenderer::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props,
                              VkBuffer& buf, VkDeviceMemory& mem) {
  VkBufferCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  ci.size = size;
  ci.usage = usage;
  ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  VkBuffer nb = VK_NULL_HANDLE;
  if (vkCreateBuffer(dev_, &ci, nullptr, &nb) != VK_SUCCESS) return false;
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(dev_, nb, &req);
  VkMemoryAllocateInfo ai{};
  ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = findMemoryType(req.memoryTypeBits, props);
  VkDeviceMemory nm = VK_NULL_HANDLE;
  if (vkAllocateMemory(dev_, &ai, nullptr, &nm) != VK_SUCCESS) { vkDestroyBuffer(dev_, nb, nullptr); return false; }
  if (vkBindBufferMemory(dev_, nb, nm, 0) != VK_SUCCESS) {
    vkFreeMemory(dev_, nm, nullptr);
    vkDestroyBuffer(dev_, nb, nullptr);
    return false;
  }
  buf = nb;
  mem = nm;
  return true;
}

void VkRenderer::transitionImage(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                                 VkAccessFlags srcAccess, VkAccessFlags dstAccess,
                                 VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage, uint32_t level) {
  VkImageMemoryBarrier b{};
  b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  b.srcAccessMask = srcAccess;
  b.dstAccessMask = dstAccess;
  b.oldLayout = from;
  b.newLayout = to;
  b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}


Texture VkRenderer::createTextureInternal(int w, int h, int bpp, VkFormat format, bool mipmapped) {
  Tex tex;
  tex.w = w; tex.h = h; tex.r8 = (bpp == 1);
  tex.mipmapped = mipmapped;
  if (mipmapped) {
    int m = std::max(w, h);
    tex.mipLevels = 1;
    while ((m >> (int)tex.mipLevels) > 0) tex.mipLevels++;
  }
  tex.layout = VK_IMAGE_LAYOUT_UNDEFINED;
  VkImageCreateInfo ii{};
  ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  ii.imageType = VK_IMAGE_TYPE_2D;
  ii.format = format;
  ii.extent = {(uint32_t)w, (uint32_t)h, 1};
  ii.mipLevels = tex.mipLevels;
  ii.arrayLayers = 1;
  ii.samples = VK_SAMPLE_COUNT_1_BIT;
  ii.tiling = VK_IMAGE_TILING_OPTIMAL;
  ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
             (mipmapped ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0);
  ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  if (vkCreateImage(dev_, &ii, nullptr, &tex.image) != VK_SUCCESS) return kNoTexture;
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(dev_, tex.image, &req);
  VkMemoryAllocateInfo ai{};
  ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  ai.allocationSize = req.size;
  uint32_t type = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  // Some software drivers have no DEVICE_LOCAL-only type; fall back to any type.
  VkPhysicalDeviceMemoryProperties mp;
  vkGetPhysicalDeviceMemoryProperties(phys_, &mp);
  if (type >= mp.memoryTypeCount || !(mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
    type = findMemoryType(req.memoryTypeBits, 0);
  ai.memoryTypeIndex = type;
  if (vkAllocateMemory(dev_, &ai, nullptr, &tex.mem) != VK_SUCCESS) { vkDestroyImage(dev_, tex.image, nullptr); return kNoTexture; }
  if (vkBindImageMemory(dev_, tex.image, tex.mem, 0) != VK_SUCCESS) {
    vkFreeMemory(dev_, tex.mem, nullptr);
    vkDestroyImage(dev_, tex.image, nullptr);
    return kNoTexture;
  }

  VkImageViewCreateInfo vi{};
  vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  vi.image = tex.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = format;
  if (bpp == 1) {
    vi.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
    vi.components.g = VK_COMPONENT_SWIZZLE_R;
    vi.components.b = VK_COMPONENT_SWIZZLE_R;
    vi.components.a = VK_COMPONENT_SWIZZLE_R;
  }
  vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, tex.mipLevels, 0, 1};
  auto failTex = [&]() {
    if (tex.view) vkDestroyImageView(dev_, tex.view, nullptr);
    if (tex.mem) vkFreeMemory(dev_, tex.mem, nullptr);
    if (tex.image) vkDestroyImage(dev_, tex.image, nullptr);
    return kNoTexture;
  };
  if (vkCreateImageView(dev_, &vi, nullptr, &tex.view) != VK_SUCCESS) return failTex();

  VkDescriptorSetAllocateInfo dsai{};
  dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  dsai.descriptorPool = descPool_;
  dsai.descriptorSetCount = 1;
  dsai.pSetLayouts = &setLayout_;
  if (vkAllocateDescriptorSets(dev_, &dsai, &tex.set) != VK_SUCCESS) return failTex();
  VkDescriptorImageInfo dii{mipmapped ? samplerMip_ : sampler_, tex.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet wd{};
  wd.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  wd.dstSet = tex.set;
  wd.dstBinding = 0;
  wd.descriptorCount = 1;
  wd.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  wd.pImageInfo = &dii;
  vkUpdateDescriptorSets(dev_, 1, &wd, 0, nullptr);

  textures_.push_back(tex);
  return (Texture)(textures_.size() - 1);
}

void VkRenderer::queueUpload(Texture t, int x, int y, int w, int h, const void* data, size_t size) {
  if (t == kNoTexture || t >= textures_.size()) return;
  PendingUpload up;
  up.tex = t; up.x = x; up.y = y; up.w = w; up.h = h;
  up.data.resize(size);
  if (data) memcpy(up.data.data(), data, size);
  uploads_.push_back(std::move(up));
}

void VkRenderer::flushUploads(uint32_t slot) {
  if (uploads_.empty()) return;
  FrameSlot& s = slots_[slot];
  // Lay all uploads out in one staging buffer. Failures leave uploads_ queued
  // for a retry on the next frame instead of submitting through bad handles.
  uploadOffsets_.assign(uploads_.size(), 0);
  std::vector<VkDeviceSize>& offsets = uploadOffsets_;
  VkDeviceSize total = 0;
  for (size_t i = 0; i < uploads_.size(); i++) {
    offsets[i] = total;
    total += (uploads_[i].data.size() + 15) & ~(VkDeviceSize)15;
  }
  if (total > s.stagingCap) {
    destroyBuffer(s.staging, s.stagingMem);
    s.stagingCap = 0;
    VkDeviceSize cap = std::max(total, (VkDeviceSize)1024 * 1024);
    if (!createBuffer(cap, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, s.staging, s.stagingMem))
      return;
    s.stagingCap = cap;
  }
  void* mapped = nullptr;
  if (vkMapMemory(dev_, s.stagingMem, 0, total, 0, &mapped) != VK_SUCCESS || !mapped) return;
  for (size_t i = 0; i < uploads_.size(); i++) memcpy((uint8_t*)mapped + offsets[i], uploads_[i].data.data(), uploads_[i].data.size());
  vkUnmapMemory(dev_, s.stagingMem);

  // This slot's previous upload command buffer is complete by now: this
  // flush runs in endFrame, after beginFrame waited for this slot's fence
  // (the frame that followed that upload has finished on the GPU).
  if (s.uploadCmdPending) {
    vkFreeCommandBuffers(dev_, cmdPool_, 1, &s.uploadCmd);
    s.uploadCmd = VK_NULL_HANDLE;
    s.uploadCmdPending = false;
  }
  VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = cmdPool_;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  if (vkAllocateCommandBuffers(dev_, &cai, &cmd) != VK_SUCCESS) return;
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) { vkFreeCommandBuffers(dev_, cmdPool_, 1, &cmd); return; }
  for (size_t i = 0; i < uploads_.size(); i++) {
    PendingUpload& up = uploads_[i];
    Tex& tex = textures_[up.tex];
    bool initial = tex.layout == VK_IMAGE_LAYOUT_UNDEFINED;
    transitionImage(cmd, tex.image, tex.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    initial ? 0 : VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                    initial ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy region{};
    region.bufferOffset = offsets[i];
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageOffset = {up.x, up.y, 0};
    region.imageExtent = {(uint32_t)up.w, (uint32_t)up.h, 1};
    vkCmdCopyBufferToImage(cmd, s.staging, tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    transitionImage(cmd, tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    tex.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  }
  // Regenerate mip chains for touched mipmapped textures (the glyph atlas).
  // Glyphs are rasterized at 4x and minified ~4x on screen; without mips the
  // bilinear sampler point-samples that minification and text edges alias
  // into jaggies. Blitting the halving chain here costs a third of an atlas
  // copy per flush while glyphs are still loading.
  {
    Texture seen[8];
    int nSeen = 0;
    for (auto& up : uploads_) {
      Tex& tex = textures_[up.tex];
      if (!tex.mipmapped || tex.mipLevels < 2) continue;
      bool dup = false;
      for (int i = 0; i < nSeen; i++) if (seen[i] == up.tex) dup = true;
      if (dup || nSeen >= 8) continue;
      seen[nSeen++] = up.tex;
      transitionImage(cmd, tex.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0);
      int mw = tex.w, mh = tex.h;
      for (uint32_t lvl = 1; lvl < tex.mipLevels; lvl++) {
        int nw = std::max(1, mw / 2), nh = std::max(1, mh / 2);
        transitionImage(cmd, tex.image,
                        tex.mipsReady ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        tex.mipsReady ? VK_ACCESS_SHADER_READ_BIT : 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                        tex.mipsReady ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, lvl);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, lvl - 1, 0, 1};
        blit.srcOffsets[1] = {(int32_t)mw, (int32_t)mh, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, lvl, 0, 1};
        blit.dstOffsets[1] = {(int32_t)nw, (int32_t)nh, 1};
        vkCmdBlitImage(cmd, tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        transitionImage(cmd, tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, lvl - 1);
        mw = nw; mh = nh;
      }
      transitionImage(cmd, tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, tex.mipLevels - 1);
      tex.mipsReady = true;
    }
  }
  vkEndCommandBuffer(cmd);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  // No queue-wide wait here: this is submitted on the same queue immediately
  // before the frame that samples the textures, so queue order guarantees the
  // copies complete first. This slot's staging buffer is only rewritten when
  // the slot comes around again, after beginFrame waited its fence.
  VkResult sr = vkQueueSubmit(queue_, 1, &si, VK_NULL_HANDLE);
  if (sr != VK_SUCCESS) {
    vkFreeCommandBuffers(dev_, cmdPool_, 1, &cmd);
    return; // keep uploads queued for the next frame
  }
  // Freed at this slot's next flush, once its fence has passed again.
  s.uploadCmd = cmd;
  s.uploadCmdPending = true;
  uploads_.clear();
}

Texture VkRenderer::createTextureRGBA(const uint8_t* rgba, int w, int h) {
  Texture t = createTextureInternal(w, h, 4, VK_FORMAT_R8G8B8A8_UNORM);
  if (t == kNoTexture) return t;
  if (rgba) queueUpload(t, 0, 0, w, h, rgba, (size_t)w * h * 4);
  else {
    std::vector<uint8_t> zero((size_t)w * h * 4, 0);
    queueUpload(t, 0, 0, w, h, zero.data(), zero.size());
  }
  return t;
}

Texture VkRenderer::createGlyphAtlas(int size) {
  // No full-atlas clear: glyph uploads include a zero padding border, and quads
  // never sample outside their glyph rect plus that border.
  return createTextureInternal(size, size, 1, VK_FORMAT_R8_UNORM, true);
}

void VkRenderer::updateTextureRGBA(Texture t, int x, int y, int w, int h, const uint8_t* rgba) {
  queueUpload(t, x, y, w, h, rgba, (size_t)w * h * 4);
}

void VkRenderer::updateTextureR8(Texture t, int x, int y, int w, int h, const uint8_t* data) {
  queueUpload(t, x, y, w, h, data, (size_t)w * h);
}

void VkRenderer::destroyTexture(Texture t) {
  if (t == kNoTexture || t >= textures_.size()) return;
  Tex& tex = textures_[t];
  if (tex.set) vkFreeDescriptorSets(dev_, descPool_, 1, &tex.set);
  if (tex.view) vkDestroyImageView(dev_, tex.view, nullptr);
  if (tex.image) vkDestroyImage(dev_, tex.image, nullptr);
  if (tex.mem) vkFreeMemory(dev_, tex.mem, nullptr);
  tex = Tex{};
}

int VkRenderer::textureWidth(Texture t) const { return (t && t < textures_.size()) ? textures_[t].w : 0; }
int VkRenderer::textureHeight(Texture t) const { return (t && t < textures_.size()) ? textures_[t].h : 0; }

void VkRenderer::setScissor(const Rect& physical) {
  int x = (int)std::floor(physical.x);
  int y = (int)std::floor(physical.y);
  int r = (int)std::ceil(physical.x + physical.w);
  int b = (int)std::ceil(physical.y + physical.h);
  x = std::clamp(x, 0, (int)extent_.width);
  y = std::clamp(y, 0, (int)extent_.height);
  r = std::clamp(r, x, (int)extent_.width);
  b = std::clamp(b, y, (int)extent_.height);
  currentScissor_.offset = {(int32_t)x, (int32_t)y};
  currentScissor_.extent = {(uint32_t)(r - x), (uint32_t)(b - y)};
  scissorSet_ = true;
}

void VkRenderer::draw(Texture tex, const Vertex* verts, size_t count) {
  if (!frameActive_ || count == 0 || tex == kNoTexture) return;
  if (!scissorSet_) { currentScissor_.offset = {0, 0}; currentScissor_.extent = {extent_.width, extent_.height}; }
  uint32_t first = (uint32_t)frameVerts_.size();
  frameVerts_.insert(frameVerts_.end(), verts, verts + count);
  if (!frameCmds_.empty()) {
    DrawCmd& last = frameCmds_.back();
    if (last.tex == tex && last.scissor.offset.x == currentScissor_.offset.x && last.scissor.offset.y == currentScissor_.offset.y &&
        last.scissor.extent.width == currentScissor_.extent.width && last.scissor.extent.height == currentScissor_.extent.height) {
      last.count += (uint32_t)count;
      return;
    }
  }
  frameCmds_.push_back(DrawCmd{tex, currentScissor_, first, (uint32_t)count});
}

void VkRenderer::waitIdle() {
  if (dev_) vkDeviceWaitIdle(dev_);
}

void VkRenderer::notifyResize() { swapDirty_ = true; }

bool VkRenderer::recreateSwapchain(bool force) {
  if (!dev_) return false;
  // SDL sends a size-changed event during window creation on Wayland even when the
  // pixel size did not change; do not churn the swapchain in that case. But only
  // trust the unchanged-size shortcut when a full swapchain (with framebuffers)
  // is actually ready, and never on a forced rebuild (same-size OUT_OF_DATE).
  if (!force && swapchainReady_ && window_ && swapchain_) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    if (w > 0 && h > 0 && (uint32_t)w == extent_.width && (uint32_t)h == extent_.height) {
      swapDirty_ = false;
      return true;
    }
  }
  swapchainReady_ = false;
  waitIdle();
  if (!createSwapchain()) return false;
  if (!createRenderPass()) return false;
  if (!createFramebuffers()) return false;
  // The render pass (and possibly the surface format) changed, so the graphics
  // pipeline built against the old one must be rebuilt too.
  if (!createPipeline()) return false;
  swapchainReady_ = true;
  swapDirty_ = false;
  return true;
}

bool VkRenderer::beginFrame(Color clear) {
  if (swapDirty_) { if (!recreateSwapchain()) return false; }
  if (!swapchainReady_ || extent_.width == 0 || extent_.height == 0 || framebuffers_.empty()) {
    swapDirty_ = true;
    if (!recreateSwapchain(true)) return false;
  }
  curSlot_ = frame_ % kFramesInFlight;
  FrameSlot& slot = slots_[curSlot_];
  // Only this slot's earlier frame is waited on; the other slot may still be
  // running on the GPU while the CPU records this frame.
  VkResult r = vkWaitForFences(dev_, 1, &slot.fence, VK_TRUE, UINT64_MAX);
  if (r != VK_SUCCESS) return false;
  r = vkAcquireNextImageKHR(dev_, swapchain_, UINT64_MAX, slot.semImageAvailable, VK_NULL_HANDLE, &imageIndex_);
  if (r == VK_ERROR_OUT_OF_DATE_KHR) {
    if (!recreateSwapchain(true)) return false;
    r = vkAcquireNextImageKHR(dev_, swapchain_, UINT64_MAX, slot.semImageAvailable, VK_NULL_HANDLE, &imageIndex_);
  }
  if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return false;
  if (imageIndex_ >= framebuffers_.size()) { swapDirty_ = true; return false; }
  // From here the fence gets reset; any failure must leave a signaled fence
  // behind or the next vkWaitForFences would block forever.
  if (vkResetFences(dev_, 1, &slot.fence) != VK_SUCCESS) { resetFenceSignaled(curSlot_); return false; }
  VkCommandBuffer cmd = cmdBufs_[curSlot_];
  if (vkResetCommandBuffer(cmd, 0) != VK_SUCCESS) { resetFenceSignaled(curSlot_); return false; }
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) { resetFenceSignaled(curSlot_); return false; }

  VkClearValue cv{};
  cv.color.float32[0] = clear.r; cv.color.float32[1] = clear.g; cv.color.float32[2] = clear.b; cv.color.float32[3] = clear.a;
  VkRenderPassBeginInfo rp{};
  rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  rp.renderPass = renderPass_;
  rp.framebuffer = framebuffers_[imageIndex_];
  rp.renderArea = {{0, 0}, extent_};
  rp.clearValueCount = 1;
  rp.pClearValues = &cv;
  vkCmdBeginRenderPass(cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
  VkViewport vp{0, 0, (float)extent_.width, (float)extent_.height, 0, 1};
  vkCmdSetViewport(cmd, 0, 1, &vp);
  VkRect2D full{{0, 0}, extent_};
  vkCmdSetScissor(cmd, 0, 1, &full);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
  float ext[2] = {(float)extent_.width, (float)extent_.height};
  vkCmdPushConstants(cmd, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(ext), ext);

  frameVerts_.clear();
  frameCmds_.clear();
  currentScissor_ = full;
  scissorSet_ = false;
  frameActive_ = true;

  if (!screenshotPath_.empty()) {
    VkDeviceSize need = (VkDeviceSize)extent_.width * extent_.height * 4;
    if (need > readbackCap_) {
      destroyBuffer(readbackBuf_, readbackMem_);
      readbackCap_ = 0;
      if (!createBuffer(need, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, readbackBuf_, readbackMem_)) {
        screenshotPath_.clear(); // drop the request rather than copy into a bad buffer
      } else {
        readbackCap_ = need;
      }
    }
  }
  return true;
}

void VkRenderer::endFrame() {
  if (!frameActive_) return;
  FrameSlot& slot = slots_[curSlot_];
  VkCommandBuffer cmd = cmdBufs_[curSlot_];
  VkDeviceSize shotBytes = (VkDeviceSize)extent_.width * extent_.height * 4;
  bool shot = !screenshotPath_.empty() && readbackBuf_ != VK_NULL_HANDLE && readbackCap_ >= shotBytes;
  flushUploads(curSlot_);

  bool drewVerts = false;
  if (!frameVerts_.empty()) {
    VkDeviceSize bytes = frameVerts_.size() * sizeof(Vertex);
    bool vboOk = true;
    if (bytes > slot.vboCap) {
      destroyBuffer(slot.vbo, slot.vboMem);
      slot.vboCap = 0;
      VkDeviceSize cap = std::max(bytes, (VkDeviceSize)4 * 1024 * 1024);
      if (!createBuffer(cap, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, slot.vbo, slot.vboMem)) {
        vboOk = false;
      } else {
        slot.vboCap = cap;
      }
    }
    void* mapped = nullptr;
    if (vboOk && vkMapMemory(dev_, slot.vboMem, 0, bytes, 0, &mapped) == VK_SUCCESS && mapped) {
      memcpy(mapped, frameVerts_.data(), (size_t)bytes);
      vkUnmapMemory(dev_, slot.vboMem);
      VkDeviceSize off = 0;
      vkCmdBindVertexBuffers(cmd, 0, 1, &slot.vbo, &off);
      Texture lastBound = kNoTexture;
      for (auto& dc : frameCmds_) {
        vkCmdSetScissor(cmd, 0, 1, &dc.scissor);
        if (dc.tex != lastBound) {
          vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0, 1, &textures_[dc.tex].set, 0, nullptr);
          lastBound = dc.tex;
        }
        vkCmdDraw(cmd, dc.count, 1, dc.first, 0);
      }
      drewVerts = true;
    }
    (void)drewVerts;
  }
  vkCmdEndRenderPass(cmd);
  if (shot) {
    VkImage img = swapImages_[imageIndex_];
    transitionImage(cmd, img, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                    VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent_.width, extent_.height, 1};
    vkCmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readbackBuf_, 1, &region);
    transitionImage(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                    VK_ACCESS_TRANSFER_READ_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
  }
  vkEndCommandBuffer(cmd);

  VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSubmitInfo si{};
  si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  si.waitSemaphoreCount = 1;
  si.pWaitSemaphores = &slot.semImageAvailable;
  si.pWaitDstStageMask = &waitStage;
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  si.signalSemaphoreCount = 1;
  si.pSignalSemaphores = &slot.semRenderFinished;
  if (vkQueueSubmit(queue_, 1, &si, slot.fence) != VK_SUCCESS) {
    // The fence was reset in beginFrame and will never be signaled by this
    // failed submit; replace it so the next frame cannot hang waiting.
    resetFenceSignaled(curSlot_);
    frameActive_ = false;
    return;
  }
  // Normally the fence is waited on at the next beginFrame. A screenshot must
  // wait here because the readback is consumed on the CPU right away.
  if (shot) {
    vkWaitForFences(dev_, 1, &slot.fence, VK_TRUE, UINT64_MAX);
    void* mapped = nullptr;
    if (vkMapMemory(dev_, readbackMem_, 0, readbackCap_, 0, &mapped) == VK_SUCCESS && mapped) {
      int w = (int)extent_.width, h = (int)extent_.height;
      std::vector<uint8_t> rgba((size_t)w * h * 4);
      const uint8_t* src = (const uint8_t*)mapped;
      bool bgr = surfaceFormat_.format == VK_FORMAT_B8G8R8A8_UNORM || surfaceFormat_.format == VK_FORMAT_B8G8R8A8_SRGB;
      for (size_t i = 0; i < (size_t)w * h; i++) {
        rgba[i * 4 + 0] = bgr ? src[i * 4 + 2] : src[i * 4 + 0];
        rgba[i * 4 + 1] = src[i * 4 + 1];
        rgba[i * 4 + 2] = bgr ? src[i * 4 + 0] : src[i * 4 + 2];
        rgba[i * 4 + 3] = 255;
      }
      vkUnmapMemory(dev_, readbackMem_);
      stbi_write_png(screenshotPath_.c_str(), w, h, 4, rgba.data(), w * 4);
    }
    screenshotPath_.clear();
  }

  VkPresentInfoKHR pi{};
  pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &slot.semRenderFinished;
  pi.swapchainCount = 1;
  pi.pSwapchains = &swapchain_;
  pi.pImageIndices = &imageIndex_;
  VkResult pr = vkQueuePresentKHR(queue_, &pi);
  if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) swapDirty_ = true;
  frame_++;
  frameActive_ = false;
}

void VkRenderer::shutdown() {
  if (!dev_) return;
  waitIdle();
  for (auto& slot : slots_) {
    destroyBuffer(slot.staging, slot.stagingMem);
    slot.stagingCap = 0;
    if (slot.uploadCmdPending) { vkFreeCommandBuffers(dev_, cmdPool_, 1, &slot.uploadCmd); slot.uploadCmd = VK_NULL_HANDLE; slot.uploadCmdPending = false; }
    destroyBuffer(slot.vbo, slot.vboMem);
    slot.vboCap = 0;
  }
  uploads_.clear();
  for (size_t i = 1; i < textures_.size(); i++) destroyTexture((Texture)i);
  textures_.clear();
  swapchainReady_ = false;
  // NOTE: the screenshot readback buffer is intentionally left for the driver to reclaim at
  // device destruction; destroying it after a copy crashes some software Vulkan drivers.
  for (auto fb : framebuffers_) vkDestroyFramebuffer(dev_, fb, nullptr);
  for (auto v : swapViews_) vkDestroyImageView(dev_, v, nullptr);
  if (renderPass_) vkDestroyRenderPass(dev_, renderPass_, nullptr);
  if (swapchain_) vkDestroySwapchainKHR(dev_, swapchain_, nullptr);
  if (pipeline_) vkDestroyPipeline(dev_, pipeline_, nullptr);
  if (pipelineLayout_) vkDestroyPipelineLayout(dev_, pipelineLayout_, nullptr);
  if (setLayout_) vkDestroyDescriptorSetLayout(dev_, setLayout_, nullptr);
  if (descPool_) vkDestroyDescriptorPool(dev_, descPool_, nullptr);
  if (sampler_) vkDestroySampler(dev_, sampler_, nullptr);
  if (samplerMip_) vkDestroySampler(dev_, samplerMip_, nullptr);
  if (cmdPool_) vkDestroyCommandPool(dev_, cmdPool_, nullptr);
  for (auto& slot : slots_) {
    if (slot.semImageAvailable) vkDestroySemaphore(dev_, slot.semImageAvailable, nullptr);
    if (slot.semRenderFinished) vkDestroySemaphore(dev_, slot.semRenderFinished, nullptr);
    if (slot.fence) vkDestroyFence(dev_, slot.fence, nullptr);
  }
  slots_.clear();
  vkDestroyDevice(dev_, nullptr);
  if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
  if (instance_) vkDestroyInstance(instance_, nullptr);
  dev_ = VK_NULL_HANDLE;
  instance_ = VK_NULL_HANDLE;
}

} // namespace gf
