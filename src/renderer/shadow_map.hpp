#ifndef SHADOW_MAP_HPP
#define SHADOW_MAP_HPP

#include <renderer/vk.hpp>
#include <renderer/gpu/gpu_context.hpp>
#include <renderer/gpu/gpu_resource.hpp>
#include <core/shadow_cascades.hpp>
#include <vector>

class ShadowMap
{
private:
  GpuContext &gpuContext;
  vk::Format format;
  vk::raii::Image image;
  vk::raii::DeviceMemory memory;
  vk::raii::ImageView arrayView;
  std::vector<vk::raii::ImageView> layerViews;
  vk::raii::Sampler sampler;

  vk::Format findFormat();
  vk::raii::Image createImage();
  vk::raii::ImageView createView(uint32_t baseLayer, uint32_t layerCount, vk::ImageViewType type);
  std::vector<vk::raii::ImageView> createLayerViews();
  vk::raii::Sampler createSampler();

public:
  ShadowMap(GpuContext &context, GpuResource &resource);

  vk::Format getFormat() const { return format; }
  vk::Image getImage() const { return *image; }
  vk::ImageView getArrayView() const { return *arrayView; }
  vk::ImageView getLayerView(uint32_t layer) const { return *layerViews[layer]; }
  vk::Sampler getSampler() const { return *sampler; }
  vk::Extent2D getExtent() const { return {SHADOW_MAP_RESOLUTION, SHADOW_MAP_RESOLUTION}; }
};

#endif // SHADOW_MAP_HPP
