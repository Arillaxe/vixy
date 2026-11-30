#include <renderer/shadow_map.hpp>

#include <stdexcept>

ShadowMap::ShadowMap(GpuContext &context, GpuResource &resource)
    : gpuContext(context),
      format(findFormat()),
      image(createImage()),
      memory(resource.getImageMemory(image, vk::MemoryPropertyFlagBits::eDeviceLocal)),
      arrayView(createView(0, SHADOW_CASCADE_COUNT, vk::ImageViewType::e2DArray)),
      layerViews(createLayerViews()),
      sampler(createSampler()) {}

vk::Format ShadowMap::findFormat()
{
  constexpr vk::FormatFeatureFlags required = vk::FormatFeatureFlagBits::eDepthStencilAttachment | vk::FormatFeatureFlagBits::eSampledImage | vk::FormatFeatureFlagBits::eSampledImageFilterLinear;

  for (vk::Format candidate : {vk::Format::eD32Sfloat, vk::Format::eD16Unorm})
  {
    if ((gpuContext.getPhysicalDevice().getFormatProperties(candidate).optimalTilingFeatures & required) == required)
      return candidate;
  }

  throw std::runtime_error("no depth format supports filtered shadow sampling");
}

vk::raii::Image ShadowMap::createImage()
{
  vk::ImageCreateInfo imageInfo{
      .imageType = vk::ImageType::e2D,
      .format = format,
      .extent = {SHADOW_MAP_RESOLUTION, SHADOW_MAP_RESOLUTION, 1},
      .mipLevels = 1,
      .arrayLayers = SHADOW_CASCADE_COUNT,
      .samples = vk::SampleCountFlagBits::e1,
      .tiling = vk::ImageTiling::eOptimal,
      .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment | vk::ImageUsageFlagBits::eSampled,
      .sharingMode = vk::SharingMode::eExclusive,
      .initialLayout = vk::ImageLayout::eUndefined,
  };

  return vk::raii::Image(gpuContext.getDevice(), imageInfo);
}

vk::raii::ImageView ShadowMap::createView(uint32_t baseLayer, uint32_t layerCount, vk::ImageViewType type)
{
  vk::ImageViewCreateInfo viewInfo{
      .image = *image,
      .viewType = type,
      .format = format,
      .subresourceRange = {
          .aspectMask = vk::ImageAspectFlagBits::eDepth,
          .baseMipLevel = 0,
          .levelCount = 1,
          .baseArrayLayer = baseLayer,
          .layerCount = layerCount,
      },
  };

  return vk::raii::ImageView(gpuContext.getDevice(), viewInfo);
}

std::vector<vk::raii::ImageView> ShadowMap::createLayerViews()
{
  std::vector<vk::raii::ImageView> views;
  views.reserve(SHADOW_CASCADE_COUNT);

  for (uint32_t layer = 0; layer < SHADOW_CASCADE_COUNT; layer++)
    views.push_back(createView(layer, 1, vk::ImageViewType::e2D));

  return views;
}

vk::raii::Sampler ShadowMap::createSampler()
{
  vk::SamplerCreateInfo samplerInfo{
      .magFilter = vk::Filter::eLinear,
      .minFilter = vk::Filter::eLinear,
      .mipmapMode = vk::SamplerMipmapMode::eNearest,
      .addressModeU = vk::SamplerAddressMode::eClampToBorder,
      .addressModeV = vk::SamplerAddressMode::eClampToBorder,
      .addressModeW = vk::SamplerAddressMode::eClampToBorder,
      .mipLodBias = 0.0f,
      .anisotropyEnable = vk::False,
      .maxAnisotropy = 1.0f,
      .compareEnable = vk::True,
      .compareOp = vk::CompareOp::eLessOrEqual,
      .minLod = 0.0f,
      .maxLod = 0.0f,
      .borderColor = vk::BorderColor::eFloatOpaqueWhite,
      .unnormalizedCoordinates = vk::False,
  };

  return vk::raii::Sampler(gpuContext.getDevice(), samplerInfo);
}
