#ifndef MAIN_PIPELINE_HPP
#define MAIN_PIPELINE_HPP

#include <renderer/gpu/gpu_pipeline.hpp>

struct PipelineVariant
{
  const char *vertexEntry;
  const char *fragmentEntry;
  bool depthTest = true;
  bool depthWrite = true;
  vk::CullModeFlags cullMode = vk::CullModeFlagBits::eBack;
  bool shadow = false;
  bool blend = false;
  bool sampleShading = true;
};

class MainPipeline : public GpuPipeline
{
private:
  vk::Format shadowFormat;
  vk::raii::Pipeline entityPipeline = nullptr;
  vk::raii::Pipeline skyPipeline = nullptr;
  vk::raii::Pipeline shadowPipeline = nullptr;
  vk::raii::Pipeline waterPipeline = nullptr;
  vk::raii::Pipeline icePipeline = nullptr;
  vk::raii::Pipeline cloudPipeline = nullptr;

  vk::raii::Pipeline buildPipeline(const vk::PipelineVertexInputStateCreateInfo &vertexInputInfo, const PipelineVariant &variant);
  vk::PipelineVertexInputStateCreateInfo chunkVertexInput(bool withBiome);
  vk::raii::Pipeline createEntityPipeline();
  vk::raii::Pipeline createSkyPipeline();
  vk::raii::Pipeline createShadowPipeline();
  vk::raii::Pipeline createWaterPipeline();
  vk::raii::Pipeline createIcePipeline();
  vk::raii::Pipeline createCloudPipeline();

protected:
  vk::raii::PipelineLayout createPipelineLayout() override;
  vk::raii::Pipeline createPipeline() override;
  vk::raii::DescriptorSetLayout createDescriptorSetLayout() override;
  vk::raii::DescriptorSet createDescriptorSet() override;

public:
  MainPipeline(GpuContext &context, GpuSwapchain &swapchain, GpuResource &resource, vk::Format shadowFormat);

  vk::raii::Pipeline &getEntityPipeline() { return entityPipeline; }
  vk::raii::Pipeline &getSkyPipeline() { return skyPipeline; }
  vk::raii::Pipeline &getShadowPipeline() { return shadowPipeline; }
  vk::raii::Pipeline &getWaterPipeline() { return waterPipeline; }
  vk::raii::Pipeline &getIcePipeline() { return icePipeline; }
  vk::raii::Pipeline &getCloudPipeline() { return cloudPipeline; }
};

#endif // MAIN_PIPELINE_HPP
