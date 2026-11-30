#include <renderer/gpu/gpu_ubo.hpp>

#include <cassert>
#include <cstring>

GpuUbo::GpuUbo(GpuContext &context, GpuResource &resource, GpuSwapchain &swapchain)
    : gpuContext(context),
      gpuResource(resource),
      gpuSwapchain(swapchain),
      frameStride(computeFrameStride()),
      uniformBuffer(gpuResource.createBuffer(frameStride * MAX_FRAMES_IN_FLIGHT, vk::BufferUsageFlagBits::eUniformBuffer)),
      uniformBufferMemory(gpuResource.getBufferMemory(uniformBuffer, vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent)),
      uniformBufferMapped(uniformBufferMemory.mapMemory(0, frameStride * MAX_FRAMES_IN_FLIGHT)) {}

vk::DeviceSize GpuUbo::computeFrameStride()
{
  vk::DeviceSize alignment = gpuContext.getPhysicalDevice().getProperties().limits.minUniformBufferOffsetAlignment;
  vk::DeviceSize size = sizeof(UniformBufferObject);

  return (size + alignment - 1) / alignment * alignment;
}

void GpuUbo::updateUniformBuffer(const UniformBufferObject &ubo, uint32_t frameIndex)
{
  assert(frameIndex < MAX_FRAMES_IN_FLIGHT);

  memcpy(static_cast<char *>(uniformBufferMapped) + frameStride * frameIndex, &ubo, sizeof(ubo));
}
