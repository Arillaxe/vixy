#include <renderer/texture_manager.hpp>
#include <stb_image.h>
#include <core/mipmap.hpp>

TextureManager::TextureManager(GpuResource &resource) : gpuResource(resource) {}

Texture &TextureManager::loadTexture(const std::string &filename)
{
  int width, height, channels;

  stbi_uc *data = stbi_load(filename.c_str(), &width, &height, &channels, STBI_rgb_alpha);

  if (!data)
  {
    throw std::runtime_error("Failed to load image: " + filename);
  }

  std::vector<std::vector<MipLevel>> frames = buildFrameMipChains(width, height, data);

  stbi_image_free(data);

  const uint32_t layerCount = static_cast<uint32_t>(frames.size());
  const uint32_t mipLevels = static_cast<uint32_t>(frames.front().size());
  std::vector<vk::Extent2D> mipExtents;
  size_t size = 0;

  for (const MipLevel &mip : frames.front())
    mipExtents.push_back({static_cast<uint32_t>(mip.width), static_cast<uint32_t>(mip.height)});

  for (const std::vector<MipLevel> &frame : frames)
  {
    for (const MipLevel &mip : frame)
      size += mip.pixels.size();
  }

  vk::raii::Image image = gpuResource.createImage(
      mipExtents.front().width,
      mipExtents.front().height,
      mipLevels,
      vk::SampleCountFlagBits::e1,
      vk::Format::eR8G8B8A8Srgb,
      vk::ImageTiling::eOptimal,
      vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled,
      layerCount);
  vk::raii::DeviceMemory memory = gpuResource.getImageMemory(image, vk::MemoryPropertyFlagBits::eDeviceLocal);

  vk::raii::Buffer stagingBuffer = gpuResource.createBuffer(size, vk::BufferUsageFlagBits::eTransferSrc);
  vk::raii::DeviceMemory stagingMemory = gpuResource.getBufferMemory(
      stagingBuffer,
      vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);

  auto *mapped = static_cast<uint8_t *>(stagingMemory.mapMemory(0, size));
  size_t offset = 0;

  for (const std::vector<MipLevel> &frame : frames)
  {
    for (const MipLevel &mip : frame)
    {
      memcpy(mapped + offset, mip.pixels.data(), mip.pixels.size());
      offset += mip.pixels.size();
    }
  }

  stagingMemory.unmapMemory();

  gpuResource.uploadImage(stagingBuffer, image, mipExtents, layerCount);

  vk::raii::ImageView view = gpuResource.createImageView(image, vk::Format::eR8G8B8A8Srgb, vk::ImageAspectFlagBits::eColor, mipLevels, layerCount, vk::ImageViewType::e2DArray);

  uint32_t id = static_cast<uint32_t>(textures.size());

  return textures.emplace_back(Texture{
      std::move(image),
      std::move(memory),
      std::move(view),
      id,
  });
}
