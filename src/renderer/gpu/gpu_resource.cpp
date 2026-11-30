#include <renderer/gpu/gpu_resource.hpp>

#include <array>
#include <stdexcept>
#include <iostream>
#include <imgui/imgui_impl_vulkan.h>
#include <renderer/texture.hpp>

GpuResource::GpuResource(GpuContext &context, GpuCommand &command)
    : gpuContext(context),
      gpuCommand(command),
      descriptorPool(createDescriptorPool()) {}

uint32_t GpuResource::findMemoryType(uint32_t typeFilter, vk::MemoryPropertyFlags properties)
{
  vk::PhysicalDeviceMemoryProperties memProperties =
      gpuContext
          .getPhysicalDevice()
          .getMemoryProperties();

  for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++)
  {
    if (typeFilter & (1 << i) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties)
    {
      return i;
    }
  }

  throw std::runtime_error("failed to fuind suitable memory type!");
}

vk::raii::DescriptorPool GpuResource::createDescriptorPool()
{
  std::array<vk::DescriptorPoolSize, 5> poolSize{{
      {
          .type = vk::DescriptorType::eUniformBufferDynamic,
          .descriptorCount = 1,
      },
      {
          .type = vk::DescriptorType::eSampledImage,
          .descriptorCount = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE,
      },
      {
          .type = vk::DescriptorType::eSampler,
          .descriptorCount = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE,
      },
      {
          .type = vk::DescriptorType::eCombinedImageSampler,
          .descriptorCount = MAX_TEXTURES + 1,
      },
      {
          .type = vk::DescriptorType::eStorageBuffer,
          .descriptorCount = 4,
      },
  }};
  vk::DescriptorPoolCreateInfo poolInfo{
      .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
      .maxSets = 100,
      .poolSizeCount = static_cast<uint32_t>(poolSize.size()),
      .pPoolSizes = poolSize.data(),
  };

  return vk::raii::DescriptorPool(gpuContext.getDevice(), poolInfo);
}

vk::raii::ImageView GpuResource::createImageView(vk::Image const &image, vk::Format format, vk::ImageAspectFlagBits aspectFlags, uint32_t mipLevels, uint32_t layerCount, vk::ImageViewType viewType) const
{
  vk::ImageViewCreateInfo viewInfo{
      .image = image,
      .viewType = viewType,
      .format = format,
      .subresourceRange = {.aspectMask = aspectFlags, .baseMipLevel = 0, .levelCount = mipLevels, .baseArrayLayer = 0, .layerCount = layerCount},
  };

  return vk::raii::ImageView(gpuContext.getDevice(), viewInfo);
}

vk::raii::Buffer GpuResource::createBuffer(vk::DeviceSize size, vk::BufferUsageFlags usage, bool shared)
{
  std::array<uint32_t, 2> queueFamilyIndices{
      gpuContext.getQueueFamilyIndex(),
      gpuContext.getTransferQueueFamilyIndex(),
  };

  shared = shared && gpuContext.hasSeparateTransferFamily();

  vk::BufferCreateInfo bufferInfo{
      .size = size,
      .usage = usage,
      .sharingMode = shared ? vk::SharingMode::eConcurrent : vk::SharingMode::eExclusive,
      .queueFamilyIndexCount = shared ? static_cast<uint32_t>(queueFamilyIndices.size()) : 0u,
      .pQueueFamilyIndices = shared ? queueFamilyIndices.data() : nullptr,
  };

  return vk::raii::Buffer(gpuContext.getDevice(), bufferInfo);
}

vk::raii::DeviceMemory GpuResource::getBufferMemory(vk::raii::Buffer &buffer, vk::MemoryPropertyFlags properties)
{
  vk::MemoryRequirements memRequirements = buffer.getMemoryRequirements();
  vk::MemoryAllocateInfo memoryAllocateInfo{
      .allocationSize = memRequirements.size,
      .memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, properties),
  };
  vk::raii::DeviceMemory deviceMemory = vk::raii::DeviceMemory(gpuContext.getDevice(), memoryAllocateInfo);
  buffer.bindMemory(*deviceMemory, 0);

  return deviceMemory;
}

vk::raii::DeviceMemory GpuResource::getImageMemory(vk::raii::Image &image, vk::MemoryPropertyFlags properties)
{
  vk::MemoryRequirements memRequirements = image.getMemoryRequirements();
  vk::MemoryAllocateInfo memoryAllocateInfo{
      .allocationSize = memRequirements.size,
      .memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, properties),
  };
  vk::raii::DeviceMemory deviceMemory = vk::raii::DeviceMemory(gpuContext.getDevice(), memoryAllocateInfo);
  image.bindMemory(*deviceMemory, 0);

  return deviceMemory;
}

void GpuResource::copyBuffer(vk::raii::Buffer &srcBuffer, vk::raii::Buffer &dstBuffer, vk::DeviceSize size)
{
  copyBufferEx(srcBuffer, dstBuffer, vk::BufferCopy{.size = size});
}

void GpuResource::copyBufferEx(vk::raii::Buffer &srcBuffer, vk::raii::Buffer &dstBuffer, vk::BufferCopy copyParams)
{
  gpuCommand.submitSingleTimeCommands([&](vk::raii::CommandBuffer &commandBuffer)
                                     { commandBuffer.copyBuffer(*srcBuffer, *dstBuffer, copyParams); });
}

vk::raii::Image GpuResource::createImage(
    uint32_t width,
    uint32_t height,
    uint32_t mipLevels,
    vk::SampleCountFlagBits numSamples,
    vk::Format format,
    vk::ImageTiling tiling,
    vk::ImageUsageFlags usage,
    uint32_t arrayLayers)
{
  vk::ImageCreateInfo imageInfo{
      .imageType = vk::ImageType::e2D,
      .format = format,
      .extent = {width, height, 1},
      .mipLevels = mipLevels,
      .arrayLayers = arrayLayers,
      .samples = numSamples,
      .tiling = tiling,
      .usage = usage,
      .sharingMode = vk::SharingMode::eExclusive,
  };

  return vk::raii::Image(gpuContext.getDevice(), imageInfo);
}

void GpuResource::transitionImageLayout(
    vk::raii::CommandBuffer &commandBuffer,
    vk::Image image,
    vk::ImageLayout oldLayout,
    vk::ImageLayout newLayout,
    vk::AccessFlags2 srcAccessMask,
    vk::AccessFlags2 dstAccessMask,
    vk::PipelineStageFlags2 srcStageMask,
    vk::PipelineStageFlags2 dstStageMask,
    vk::ImageAspectFlags imageAspectFlags,
    uint32_t mipLevels,
    uint32_t layerCount)
{
  vk::ImageMemoryBarrier2 barrier = {
      .srcStageMask = srcStageMask,
      .srcAccessMask = srcAccessMask,
      .dstStageMask = dstStageMask,
      .dstAccessMask = dstAccessMask,
      .oldLayout = oldLayout,
      .newLayout = newLayout,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = image,
      .subresourceRange = {
          .aspectMask = imageAspectFlags,
          .baseMipLevel = 0,
          .levelCount = mipLevels,
          .baseArrayLayer = 0,
          .layerCount = layerCount,
      },
  };

  vk::DependencyInfo dependencyInfo = {
      .dependencyFlags = {},
      .imageMemoryBarrierCount = 1,
      .pImageMemoryBarriers = &barrier,
  };

  commandBuffer.pipelineBarrier2(dependencyInfo);
}

void GpuResource::uploadImage(vk::raii::Buffer &stagingBuffer, vk::raii::Image &image, const std::vector<vk::Extent2D> &mipExtents, uint32_t layerCount)
{
  const uint32_t mipLevels = static_cast<uint32_t>(mipExtents.size());
  std::vector<vk::BufferImageCopy> regions;
  vk::DeviceSize offset = 0;

  for (uint32_t layer = 0; layer < layerCount; ++layer)
  {
    for (uint32_t level = 0; level < mipLevels; ++level)
    {
      const vk::Extent2D &extent = mipExtents[level];

      regions.push_back(vk::BufferImageCopy{
          .bufferOffset = offset,
          .bufferRowLength = 0,
          .bufferImageHeight = 0,

          .imageSubresource = {
              .aspectMask = vk::ImageAspectFlagBits::eColor,
              .mipLevel = level,
              .baseArrayLayer = layer,
              .layerCount = 1,
          },

          .imageOffset = {0, 0, 0},

          .imageExtent = {extent.width, extent.height, 1},
      });

      offset += static_cast<vk::DeviceSize>(extent.width) * extent.height * 4;
    }
  }

  auto record = [&](vk::raii::CommandBuffer &commandBuffer)
  {
    transitionImageLayout(
        commandBuffer,
        image,
        vk::ImageLayout::eUndefined,
        vk::ImageLayout::eTransferDstOptimal,
        {},
        vk::AccessFlagBits2::eTransferWrite,
        vk::PipelineStageFlagBits2::eTopOfPipe,
        vk::PipelineStageFlagBits2::eTransfer,
        vk::ImageAspectFlagBits::eColor,
        mipLevels,
        layerCount);

    commandBuffer.copyBufferToImage(
        *stagingBuffer,
        *image,
        vk::ImageLayout::eTransferDstOptimal,
        regions);

    transitionImageLayout(
        commandBuffer,
        image,
        vk::ImageLayout::eTransferDstOptimal,
        vk::ImageLayout::eShaderReadOnlyOptimal,
        vk::AccessFlagBits2::eTransferWrite,
        vk::AccessFlagBits2::eShaderSampledRead,
        vk::PipelineStageFlagBits2::eTransfer,
        vk::PipelineStageFlagBits2::eFragmentShader,
        vk::ImageAspectFlagBits::eColor,
        mipLevels,
        layerCount);
  };

  gpuCommand.submitSingleTimeCommands(record, true);
}
