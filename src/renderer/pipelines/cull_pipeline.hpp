#ifndef CULL_PIPELINE_HPP
#define CULL_PIPELINE_HPP

#include <renderer/vk.hpp>
#include <renderer/gpu/gpu_context.hpp>
#include <renderer/gpu/gpu_resource.hpp>
#include <renderer/gpu/gpu_shader.hpp>
#include <core/chunk_mesh.hpp>
#include <cstddef>

struct ChunkCullData
{
  glm::vec4 originScale;
  uint32_t firstIndex;
  int32_t vertexOffset;
  std::array<uint32_t, CHUNK_FACE_COUNT> faceIndexCounts;
  uint32_t flags;
  std::array<uint32_t, 3> padding;
};

static_assert(sizeof(ChunkCullData) == 64 && offsetof(ChunkCullData, firstIndex) == 16 && offsetof(ChunkCullData, faceIndexCounts) == 24 && offsetof(ChunkCullData, flags) == 48);

constexpr uint32_t CHUNK_SKIP_OCCLUSION = 1;

struct CullOcclusionData
{
  glm::mat4 viewProjection;
  glm::uvec2 pyramidSize;
  uint32_t mipCount;
  uint32_t enabled;
  float nearPlane;
};

static_assert(offsetof(CullOcclusionData, pyramidSize) == 64 && offsetof(CullOcclusionData, mipCount) == 72 && offsetof(CullOcclusionData, nearPlane) == 80);

struct CullPushConstants
{
  glm::vec4 planes[6];
  glm::vec3 cameraPosition;
  float chunkExtent;
  uint32_t slotCount;
  uint32_t outputBase;
  uint32_t countIndex;
  uint32_t maxDraws;
};

static_assert(sizeof(CullPushConstants) == 128 && offsetof(CullPushConstants, cameraPosition) == 96 && offsetof(CullPushConstants, chunkExtent) == 108 && offsetof(CullPushConstants, slotCount) == 112);

constexpr uint32_t MAX_DRAWS_PER_CHUNK = CHUNK_FACE_COUNT / 2;

constexpr uint32_t CULL_WORKGROUP_SIZE = 64;

class CullPipeline
{
private:
  GpuContext &gpuContext;
  GpuResource &gpuResource;
  GpuShader shader;
  vk::raii::DescriptorSetLayout descriptorSetLayout;
  vk::raii::PipelineLayout pipelineLayout;
  vk::raii::Pipeline pipeline;
  vk::raii::DescriptorSet descriptorSet;
  vk::DeviceSize occlusionStride;
  vk::raii::Buffer occlusionBuffer;
  vk::raii::DeviceMemory occlusionBufferMemory;
  void *occlusionMapped;

  vk::raii::DescriptorSetLayout createDescriptorSetLayout();
  vk::raii::PipelineLayout createPipelineLayout();
  vk::raii::Pipeline createPipeline();
  vk::raii::DescriptorSet createDescriptorSet();
  vk::DeviceSize computeOcclusionStride();

public:
  CullPipeline(GpuContext &context, GpuResource &resource);

  void bindBuffers(vk::Buffer chunks, vk::Buffer commands, vk::Buffer instances, vk::Buffer counts);
  void bindPyramid(vk::ImageView pyramidView);
  void updateOcclusion(const CullOcclusionData &data, uint32_t frameIndex);
  void dispatch(vk::raii::CommandBuffer &commandBuffer, const CullPushConstants &pushConstants, uint32_t frameIndex);
};

#endif // CULL_PIPELINE_HPP
