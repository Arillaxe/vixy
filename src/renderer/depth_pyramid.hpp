#ifndef DEPTH_PYRAMID_HPP
#define DEPTH_PYRAMID_HPP

#include <renderer/vk.hpp>
#include <renderer/gpu/gpu_context.hpp>
#include <renderer/gpu/gpu_resource.hpp>
#include <renderer/gpu/gpu_shader.hpp>
#include <vector>

constexpr uint32_t MAX_PYRAMID_LEVELS = 16;
constexpr uint32_t PYRAMID_WORKGROUP_SIZE = 8;

struct PyramidPushConstants
{
  glm::uvec2 srcSize;
  glm::uvec2 dstSize;
  uint32_t level;
  uint32_t sampleCount;
};

static_assert(sizeof(PyramidPushConstants) == 24);

class DepthPyramid
{
private:
  GpuContext &gpuContext;
  GpuResource &gpuResource;
  GpuShader shader;
  vk::raii::DescriptorSetLayout descriptorSetLayout;
  vk::raii::PipelineLayout pipelineLayout;
  vk::raii::Pipeline pipeline;
  vk::raii::DescriptorSet descriptorSet;
  vk::Extent2D extent{};
  uint32_t mipCount = 0;
  vk::raii::Image image = nullptr;
  vk::raii::DeviceMemory imageMemory = nullptr;
  vk::raii::ImageView view = nullptr;
  std::vector<vk::raii::ImageView> mipViews;
  bool needsLayoutInit = false;

  vk::raii::DescriptorSetLayout createDescriptorSetLayout();
  vk::raii::PipelineLayout createPipelineLayout();
  vk::raii::Pipeline createPipeline();
  vk::raii::DescriptorSet createDescriptorSet();
  vk::raii::ImageView createView(uint32_t baseMipLevel, uint32_t levelCount);

public:
  DepthPyramid(GpuContext &context, GpuResource &resource);

  void recreate(vk::Extent2D newExtent, vk::ImageView depthView);
  void prepare(vk::raii::CommandBuffer &commandBuffer);
  void build(vk::raii::CommandBuffer &commandBuffer);

  vk::ImageView getView() const { return *view; }
  vk::Extent2D getExtent() const { return extent; }
  uint32_t getMipCount() const { return mipCount; }
};

#endif // DEPTH_PYRAMID_HPP
