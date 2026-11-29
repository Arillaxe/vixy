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

  std::vector<MipLevel> mips = buildMipChain(width, height, data);

  stbi_image_free(data);

  const uint32_t mipLevels = static_cast<uint32_t>(mips.size());
  std::vector<vk::Extent2D> mipExtents;
  size_t size = 0;

  for (const MipLevel &mip : mips)
  {
    mipExtents.push_back({static_cast<uint32_t>(mip.width), static_cast<uint32_t>(mip.height)});
    size += mip.pixels.size();
  }

  vk::raii::Image image = gpuResource.createImage(
      width,
      height,
      mipLevels,
      vk::SampleCountFlagBits::e1,
      vk::Format::eR8G8B8A8Srgb,
      vk::ImageTiling::eOptimal,
      vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled);
  vk::raii::DeviceMemory memory = gpuResource.getImageMemory(image, vk::MemoryPropertyFlagBits::eDeviceLocal);

  vk::raii::Buffer stagingBuffer = gpuResource.createBuffer(size, vk::BufferUsageFlagBits::eTransferSrc);
  vk::raii::DeviceMemory stagingMemory = gpuResource.getBufferMemory(
      stagingBuffer,
      vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);

  auto *mapped = static_cast<uint8_t *>(stagingMemory.mapMemory(0, size));
  size_t offset = 0;

  for (const MipLevel &mip : mips)
  {
    memcpy(mapped + offset, mip.pixels.data(), mip.pixels.size());
    offset += mip.pixels.size();
  }

  stagingMemory.unmapMemory();

  gpuResource.uploadImage(stagingBuffer, image, mipExtents);

  vk::raii::ImageView view = gpuResource.createImageView(image, vk::Format::eR8G8B8A8Srgb, vk::ImageAspectFlagBits::eColor, mipLevels);

  uint32_t id = static_cast<uint32_t>(textures.size());

  return textures.emplace_back(Texture{
      std::move(image),
      std::move(memory),
      std::move(view),
      id,
  });
}
