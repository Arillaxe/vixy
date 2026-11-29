#include <renderer/depth_pyramid.hpp>

#include <algorithm>
#include <array>
#include <bit>

DepthPyramid::DepthPyramid(GpuContext &context, GpuResource &resource)
    : gpuContext(context),
      gpuResource(resource),
      shader(context, "depth_pyramid.spv"),
      descriptorSetLayout(createDescriptorSetLayout()),
      pipelineLayout(createPipelineLayout()),
      pipeline(createPipeline()),
      descriptorSet(createDescriptorSet()) {}

vk::raii::DescriptorSetLayout DepthPyramid::createDescriptorSetLayout()
{
  std::array<vk::DescriptorSetLayoutBinding, 3> bindings{{
      {
          .binding = 0,
          .descriptorType = vk::DescriptorType::eSampledImage,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eCompute,
      },
      {
          .binding = 1,
          .descriptorType = vk::DescriptorType::eSampledImage,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eCompute,
      },
      {
          .binding = 2,
          .descriptorType = vk::DescriptorType::eStorageImage,
          .descriptorCount = MAX_PYRAMID_LEVELS,
          .stageFlags = vk::ShaderStageFlagBits::eCompute,
      },
  }};

  vk::DescriptorSetLayoutCreateInfo layoutInfo{
      .bindingCount = static_cast<uint32_t>(bindings.size()),
      .pBindings = bindings.data(),
  };

  return vk::raii::DescriptorSetLayout(gpuContext.getDevice(), layoutInfo);
}

vk::raii::PipelineLayout DepthPyramid::createPipelineLayout()
{
  vk::PushConstantRange pushRange{
      .stageFlags = vk::ShaderStageFlagBits::eCompute,
      .offset = 0,
      .size = sizeof(PyramidPushConstants),
  };

  vk::PipelineLayoutCreateInfo pipelineLayoutInfo{
      .setLayoutCount = 1,
      .pSetLayouts = &*descriptorSetLayout,
      .pushConstantRangeCount = 1,
      .pPushConstantRanges = &pushRange,
  };

  return vk::raii::PipelineLayout(gpuContext.getDevice(), pipelineLayoutInfo);
}

vk::raii::Pipeline DepthPyramid::createPipeline()
{
  vk::ComputePipelineCreateInfo pipelineInfo{
      .stage = {
          .stage = vk::ShaderStageFlagBits::eCompute,
          .module = shader.getShaderModule(),
          .pName = "pyramidMain",
      },
      .layout = pipelineLayout,
  };

  return vk::raii::Pipeline(gpuContext.getDevice(), nullptr, pipelineInfo);
}

vk::raii::DescriptorSet DepthPyramid::createDescriptorSet()
{
  vk::DescriptorSetAllocateInfo allocInfo{
      .descriptorPool = gpuResource.getDescriptorPool(),
      .descriptorSetCount = 1,
      .pSetLayouts = &*descriptorSetLayout,
  };

  return std::move(gpuContext.getDevice().allocateDescriptorSets(allocInfo).front());
}

vk::raii::ImageView DepthPyramid::createView(uint32_t baseMipLevel, uint32_t levelCount)
{
  vk::ImageViewCreateInfo viewInfo{
      .image = *image,
      .viewType = vk::ImageViewType::e2D,
      .format = vk::Format::eR32Sfloat,
      .subresourceRange = {
          .aspectMask = vk::ImageAspectFlagBits::eColor,
          .baseMipLevel = baseMipLevel,
          .levelCount = levelCount,
          .baseArrayLayer = 0,
          .layerCount = 1,
      },
  };

  return vk::raii::ImageView(gpuContext.getDevice(), viewInfo);
}

void DepthPyramid::recreate(vk::Extent2D newExtent, vk::ImageView depthView)
{
  extent = newExtent;
  mipCount = std::min(static_cast<uint32_t>(std::bit_width(std::max(extent.width, extent.height))), MAX_PYRAMID_LEVELS);

  mipViews.clear();
  view = nullptr;
  image = nullptr;
  imageMemory = nullptr;

  image = gpuResource.createImage(
      extent.width,
      extent.height,
      mipCount,
      vk::SampleCountFlagBits::e1,
      vk::Format::eR32Sfloat,
      vk::ImageTiling::eOptimal,
      vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled);
  imageMemory = gpuResource.getImageMemory(image, vk::MemoryPropertyFlagBits::eDeviceLocal);
  view = createView(0, mipCount);

  for (uint32_t level = 0; level < mipCount; level++)
    mipViews.push_back(createView(level, 1));

  vk::DescriptorImageInfo depthInfo{
      .imageView = depthView,
      .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
  };

  vk::DescriptorImageInfo pyramidInfo{
      .imageView = *view,
      .imageLayout = vk::ImageLayout::eGeneral,
  };

  std::array<vk::DescriptorImageInfo, MAX_PYRAMID_LEVELS> levelInfos{};

  for (uint32_t level = 0; level < MAX_PYRAMID_LEVELS; level++)
  {
    levelInfos[level] = vk::DescriptorImageInfo{
        .imageView = *mipViews[std::min(level, mipCount - 1)],
        .imageLayout = vk::ImageLayout::eGeneral,
    };
  }

  std::array<vk::WriteDescriptorSet, 3> writes{{
      {
          .dstSet = *descriptorSet,
          .dstBinding = 0,
          .dstArrayElement = 0,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eSampledImage,
          .pImageInfo = &depthInfo,
      },
      {
          .dstSet = *descriptorSet,
          .dstBinding = 1,
          .dstArrayElement = 0,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eSampledImage,
          .pImageInfo = &pyramidInfo,
      },
      {
          .dstSet = *descriptorSet,
          .dstBinding = 2,
          .dstArrayElement = 0,
          .descriptorCount = MAX_PYRAMID_LEVELS,
          .descriptorType = vk::DescriptorType::eStorageImage,
          .pImageInfo = levelInfos.data(),
      },
  }};

  gpuContext.getDevice().updateDescriptorSets(writes, {});

  needsLayoutInit = true;
}

void DepthPyramid::prepare(vk::raii::CommandBuffer &commandBuffer)
{
  if (!needsLayoutInit)
    return;

  vk::ImageMemoryBarrier2 barrier{
      .srcStageMask = vk::PipelineStageFlagBits2::eNone,
      .srcAccessMask = {},
      .dstStageMask = vk::PipelineStageFlagBits2::eComputeShader,
      .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead | vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite,
      .oldLayout = vk::ImageLayout::eUndefined,
      .newLayout = vk::ImageLayout::eGeneral,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = *image,
      .subresourceRange = {
          .aspectMask = vk::ImageAspectFlagBits::eColor,
          .baseMipLevel = 0,
          .levelCount = mipCount,
          .baseArrayLayer = 0,
          .layerCount = 1,
      },
  };

  commandBuffer.pipelineBarrier2(vk::DependencyInfo{
      .imageMemoryBarrierCount = 1,
      .pImageMemoryBarriers = &barrier,
  });

  needsLayoutInit = false;
}

void DepthPyramid::build(vk::raii::CommandBuffer &commandBuffer)
{
  vk::MemoryBarrier2 barrier{
      .srcStageMask = vk::PipelineStageFlagBits2::eComputeShader,
      .srcAccessMask = vk::AccessFlagBits2::eShaderStorageWrite,
      .dstStageMask = vk::PipelineStageFlagBits2::eComputeShader,
      .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead | vk::AccessFlagBits2::eShaderStorageWrite,
  };

  vk::DependencyInfo dependencyInfo{
      .memoryBarrierCount = 1,
      .pMemoryBarriers = &barrier,
  };

  commandBuffer.pipelineBarrier2(dependencyInfo);

  commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, *pipeline);
  commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute, *pipelineLayout, 0, *descriptorSet, {});

  glm::uvec2 srcSize(extent.width, extent.height);

  for (uint32_t level = 0; level < mipCount; level++)
  {
    glm::uvec2 dstSize = level == 0 ? srcSize : glm::max(srcSize >> 1u, glm::uvec2(1));

    PyramidPushConstants pushConstants{
        .srcSize = srcSize,
        .dstSize = dstSize,
        .level = level,
        .sampleCount = static_cast<uint32_t>(gpuContext.getMsaaSamples()),
    };

    commandBuffer.pushConstants<PyramidPushConstants>(*pipelineLayout, vk::ShaderStageFlagBits::eCompute, 0, pushConstants);
    commandBuffer.dispatch(
        (dstSize.x + PYRAMID_WORKGROUP_SIZE - 1) / PYRAMID_WORKGROUP_SIZE,
        (dstSize.y + PYRAMID_WORKGROUP_SIZE - 1) / PYRAMID_WORKGROUP_SIZE,
        1);

    commandBuffer.pipelineBarrier2(dependencyInfo);

    srcSize = dstSize;
  }
}
