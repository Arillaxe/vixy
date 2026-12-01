#ifndef RENDERER_HPP
#define RENDERER_HPP

#include <core/window.hpp>
#include <renderer/gpu/gpu_context.hpp>
#include <renderer/gpu/gpu_command.hpp>
#include <renderer/gpu/gpu_resource.hpp>
#include <renderer/gpu/gpu_synchronization.hpp>
#include <renderer/gpu/gpu_swapchain.hpp>
#include <renderer/pipelines/main_pipeline.hpp>
#include <renderer/pipelines/cull_pipeline.hpp>
#include <core/scene.hpp>
#include <core/camera.hpp>
#include <core/thread_queue.hpp>
#include <core/chunk_mesh.hpp>
#include <core/chunk_generator.hpp>
#include <unordered_map>
#include <renderer/gui.hpp>
#include <renderer/mesh_allocator.hpp>
#include <renderer/texture_manager.hpp>
#include <renderer/shadow_map.hpp>
#include <renderer/ubo.hpp>
#include <core/sky.hpp>
#include <core/shadow_cascades.hpp>
#include <core/frame_stats.hpp>

constexpr float DEFAULT_CLOUD_COVERAGE = 0.3f;
constexpr float DEFAULT_CLOUD_ALTITUDE_VOXELS = 180.0f;
constexpr float DEFAULT_CLOUD_WIND_SPEED = 1.5f;

struct ChunkDrawEntry
{
  MeshAllocation allocation;
  uint32_t slot;
  ChunkCullData cull;
  std::chrono::steady_clock::time_point fadeStart;
  bool fadingIn;
};

struct FadingOutEntry
{
  MeshAllocation allocation;
  uint32_t slot;
  ChunkCullData cull;
  std::chrono::steady_clock::time_point fadeStart;
};

class Renderer
{
private:
  Window &window;
  GpuContext gpuContext;
  GpuCommand gpuCommand;
  GpuResource gpuResource;
  std::vector<GpuSynchronization> gpuSynchronization;
  GpuSwapchain gpuSwapchain;
  Scene &scene;
  vk::raii::CommandBuffers commandBuffers;
  ShadowMap shadowMap;
  MainPipeline mainPipeline;
  CullPipeline cullPipeline;
  Camera &camera;
  vk::raii::QueryPool queryPool;
  std::unordered_map<ChunkMeshKey, ChunkDrawEntry> chunkMeshesAllocations;
  std::vector<uint32_t> freeSlots;
  uint32_t slotCount = 0;
  std::unordered_map<uint32_t, ChunkCullData> dirtySlots;
  std::vector<ChunkMeshKey> fadingInKeys;
  std::vector<FadingOutEntry> fadingOut;
  ThreadQueue<ChunkMeshMessage> &meshQueue;
  ThreadQueue<MeshAllocation> &freeQueue;
  std::array<std::vector<MeshAllocation>, MAX_FRAMES_IN_FLIGHT> pendingFrees;
  std::vector<MeshAllocation> unsubmittedFrees;
  GUI gui;
  uint32_t meshQueueSize = 0;
  uint32_t totalIndices = 0;
  MeshMemoryStats meshMemoryStats;
  Climate viewerClimate{};
  double cpuMs = 0.0;
  double gpuMs = 0.0;
  FrameTimeHistory frameHistory{FRAME_HISTORY_SECONDS};
  FrameSample lastFrameSample;
  FrameTimeSnapshot frameSnapshot;
  double frameSnapshotTime = -1.0;
  std::optional<std::chrono::steady_clock::time_point> lastRenderStart;
  uint32_t frameIndex = 0;
  vk::raii::Buffer vertexBuffer;
  vk::raii::DeviceMemory vertexBufferMemory;
  vk::raii::Buffer indexBuffer;
  vk::raii::DeviceMemory indexBufferMemory;
  vk::raii::Buffer indirectBuffer;
  vk::raii::DeviceMemory indirectBufferMemory;
  vk::raii::Buffer instanceBuffer;
  vk::raii::DeviceMemory instanceBufferMemory;
  vk::raii::Buffer drawCountBuffer;
  vk::raii::DeviceMemory drawCountBufferMemory;
  vk::raii::Buffer chunkTableBuffer;
  vk::raii::DeviceMemory chunkTableBufferMemory;
  vk::raii::Buffer chunkStagingBuffer;
  vk::raii::DeviceMemory chunkStagingBufferMemory;
  ChunkCullData *chunkStaging = nullptr;
  TextureManager textureManager;
  vk::raii::Sampler sampler;
  DayCycle dayCycle;
  bool shadowsEnabled = true;
  ShadowCascadeSchedule shadowSchedule;
  ShadowCascades renderedCascades{};
  bool underwater = false;
  bool cloudsEnabled = true;
  bool cloudShadowsEnabled = true;
  float cloudCoverage = DEFAULT_CLOUD_COVERAGE;
  float cloudAltitude = DEFAULT_CLOUD_ALTITUDE_VOXELS;
  float cloudWindSpeed = DEFAULT_CLOUD_WIND_SPEED;
  glm::dvec2 cloudOffset{0.0};
  std::chrono::steady_clock::time_point lastFrameTime = std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();

  void transitionImageLayout(
      vk::raii::CommandBuffer &commandBuffer,
      vk::Image image,
      vk::ImageLayout oldLayout,
      vk::ImageLayout newLayout,
      vk::AccessFlags2 srcAccessMask,
      vk::AccessFlags2 dstAccessMask,
      vk::PipelineStageFlags2 srcStageMask,
      vk::PipelineStageFlags2 dstStageMask,
      vk::ImageAspectFlags imageAspectFlags);
  void applyMeshMessages();
  void updateFades();
  void releaseSlot(uint32_t slot, const MeshAllocation &allocation);
  void recordCulling(vk::raii::CommandBuffer &commandBuffer, const ShadowCascades &cascades, uint32_t cascadeMask);
  void recordShadows(vk::raii::CommandBuffer &commandBuffer, const ShadowCascades &cascades, uint32_t cascadeMask);
  void bindShadowMap();
  UniformBufferObject buildUniforms(const SkyState &sky, const ShadowCascades &cascades, float deltaSeconds);
  void advanceClouds(float deltaSeconds);
  void drawTimeGUI();
  void drawCloudGUI();
  void drawFrameTimeGraph();
  void memoryBarrier(
      vk::raii::CommandBuffer &commandBuffer,
      vk::PipelineStageFlags2 srcStageMask,
      vk::AccessFlags2 srcAccessMask,
      vk::PipelineStageFlags2 dstStageMask,
      vk::AccessFlags2 dstAccessMask);

public:
  Renderer(Window &win, Scene &_scene, Camera &cam, ThreadQueue<ChunkMeshMessage> &mQueue, ThreadQueue<MeshAllocation> &fQueue);

  GpuResource &getGpuResource() { return gpuResource; }
  std::pair<vk::raii::Buffer &, vk::raii::Buffer &> getBuffers() { return {vertexBuffer, indexBuffer}; }
  vk::raii::Buffer &getVertexBuffer() { return vertexBuffer; }
  vk::raii::Buffer &getIndexBuffer() { return indexBuffer; }
  vk::raii::Sampler createSampler();

  uint32_t loadTexture(const std::string &filename);
  void render();
  void waitIdle();
  void drawGUI();
  void setMeshMemoryStats(const MeshMemoryStats &stats) { meshMemoryStats = stats; }
  void setUnderwater(bool value) { underwater = value; }
  void setViewerClimate(const Climate &climate) { viewerClimate = climate; }
  void setShadowsEnabled(bool value) { shadowsEnabled = value; }
  const FrameSample &getLastFrameSample() const { return lastFrameSample; }
  uint32_t getMeshQueueSize() const { return meshQueueSize; }
  size_t getLoadedMeshCount() const { return chunkMeshesAllocations.size(); }
};

#endif // RENDERER_HPP
