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
  float minY;
  float maxY;
  float dither;
  uint32_t waterIndexCount;
  uint32_t biomeCorners[3];
  uint32_t iceIndexCount;
};

static_assert(sizeof(ChunkCullData) == 80 && offsetof(ChunkCullData, firstIndex) == 16 && offsetof(ChunkCullData, faceIndexCounts) == 24 && offsetof(ChunkCullData, minY) == 48 && offsetof(ChunkCullData, waterIndexCount) == 60 && offsetof(ChunkCullData, biomeCorners) == 64 && offsetof(ChunkCullData, iceIndexCount) == 76);

enum CullMode : uint32_t
{
  CULL_MODE_CAMERA = 0,
  CULL_MODE_DIRECTIONAL = 1,
  CULL_MODE_WATER = 2,
  CULL_MODE_ICE = 3,
};

struct CullPushConstants
{
  glm::vec4 planes[6];
  glm::vec3 viewPoint;
  uint32_t mode;
  uint32_t slotCount;
  uint32_t outputBase;
  uint32_t countIndex;
  uint32_t maxDraws;
};

static_assert(sizeof(CullPushConstants) == 128 && offsetof(CullPushConstants, viewPoint) == 96 && offsetof(CullPushConstants, mode) == 108 && offsetof(CullPushConstants, slotCount) == 112);
static_assert(CHUNK_SIZE == 16, "cull.slang hardcodes CHUNK_SIZE");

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

  vk::raii::DescriptorSetLayout createDescriptorSetLayout();
  vk::raii::PipelineLayout createPipelineLayout();
  vk::raii::Pipeline createPipeline();
  vk::raii::DescriptorSet createDescriptorSet();

public:
  CullPipeline(GpuContext &context, GpuResource &resource);

  void bindBuffers(vk::Buffer chunks, vk::Buffer commands, vk::Buffer instances, vk::Buffer counts);
  void dispatch(vk::raii::CommandBuffer &commandBuffer, const CullPushConstants &pushConstants);
};

#endif // CULL_PIPELINE_HPP
