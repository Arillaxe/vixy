#include <renderer/pipelines/cull_pipeline.hpp>

#include <array>
#include <cassert>
#include <cstring>

CullPipeline::CullPipeline(GpuContext &context, GpuResource &resource)
    : gpuContext(context),
      gpuResource(resource),
      shader(context, "cull.spv"),
      descriptorSetLayout(createDescriptorSetLayout()),
      pipelineLayout(createPipelineLayout()),
      pipeline(createPipeline()),
      descriptorSet(createDescriptorSet()),
      occlusionStride(computeOcclusionStride()),
      occlusionBuffer(gpuResource.createBuffer(occlusionStride * MAX_FRAMES_IN_FLIGHT, vk::BufferUsageFlagBits::eUniformBuffer)),
      occlusionBufferMemory(gpuResource.getBufferMemory(occlusionBuffer, vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent)),
      occlusionMapped(occlusionBufferMemory.mapMemory(0, occlusionStride * MAX_FRAMES_IN_FLIGHT))
{
  vk::DescriptorBufferInfo bufferInfo{
      .buffer = *occlusionBuffer,
      .offset = 0,
      .range = sizeof(CullOcclusionData),
  };

  vk::WriteDescriptorSet write{
      .dstSet = *descriptorSet,
      .dstBinding = 4,
      .dstArrayElement = 0,
      .descriptorCount = 1,
      .descriptorType = vk::DescriptorType::eUniformBufferDynamic,
      .pBufferInfo = &bufferInfo,
  };

  gpuContext.getDevice().updateDescriptorSets(write, {});
}

vk::DeviceSize CullPipeline::computeOcclusionStride()
{
  vk::DeviceSize alignment = gpuContext.getPhysicalDevice().getProperties().limits.minUniformBufferOffsetAlignment;
  vk::DeviceSize size = sizeof(CullOcclusionData);

  return (size + alignment - 1) / alignment * alignment;
}

vk::raii::DescriptorSetLayout CullPipeline::createDescriptorSetLayout()
{
  std::array<vk::DescriptorSetLayoutBinding, 6> bindings{};

  for (uint32_t i = 0; i < 4; i++)
  {
    bindings[i] = vk::DescriptorSetLayoutBinding{
        .binding = i,
        .descriptorType = vk::DescriptorType::eStorageBuffer,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eCompute,
    };
  }

  bindings[4] = vk::DescriptorSetLayoutBinding{
      .binding = 4,
      .descriptorType = vk::DescriptorType::eUniformBufferDynamic,
      .descriptorCount = 1,
      .stageFlags = vk::ShaderStageFlagBits::eCompute,
  };

  bindings[5] = vk::DescriptorSetLayoutBinding{
      .binding = 5,
      .descriptorType = vk::DescriptorType::eSampledImage,
      .descriptorCount = 1,
      .stageFlags = vk::ShaderStageFlagBits::eCompute,
  };

  vk::DescriptorSetLayoutCreateInfo layoutInfo{
      .bindingCount = static_cast<uint32_t>(bindings.size()),
      .pBindings = bindings.data(),
  };

  return vk::raii::DescriptorSetLayout(gpuContext.getDevice(), layoutInfo);
}

vk::raii::PipelineLayout CullPipeline::createPipelineLayout()
{
  vk::PushConstantRange pushRange{
      .stageFlags = vk::ShaderStageFlagBits::eCompute,
      .offset = 0,
      .size = sizeof(CullPushConstants),
  };

  vk::PipelineLayoutCreateInfo pipelineLayoutInfo{
      .setLayoutCount = 1,
      .pSetLayouts = &*descriptorSetLayout,
      .pushConstantRangeCount = 1,
      .pPushConstantRanges = &pushRange,
  };

  return vk::raii::PipelineLayout(gpuContext.getDevice(), pipelineLayoutInfo);
}

vk::raii::Pipeline CullPipeline::createPipeline()
{
  vk::ComputePipelineCreateInfo pipelineInfo{
      .stage = {
          .stage = vk::ShaderStageFlagBits::eCompute,
          .module = shader.getShaderModule(),
          .pName = "cullMain",
      },
      .layout = pipelineLayout,
  };

  return vk::raii::Pipeline(gpuContext.getDevice(), nullptr, pipelineInfo);
}

vk::raii::DescriptorSet CullPipeline::createDescriptorSet()
{
  vk::DescriptorSetAllocateInfo allocInfo{
      .descriptorPool = gpuResource.getDescriptorPool(),
      .descriptorSetCount = 1,
      .pSetLayouts = &*descriptorSetLayout,
  };

  return std::move(gpuContext.getDevice().allocateDescriptorSets(allocInfo).front());
}

void CullPipeline::bindBuffers(vk::Buffer chunks, vk::Buffer commands, vk::Buffer instances, vk::Buffer counts)
{
  std::array<vk::Buffer, 4> buffers{chunks, commands, instances, counts};
  std::array<vk::DescriptorBufferInfo, 4> bufferInfos{};
  std::array<vk::WriteDescriptorSet, 4> writes{};

  for (uint32_t i = 0; i < buffers.size(); i++)
  {
    bufferInfos[i] = vk::DescriptorBufferInfo{
        .buffer = buffers[i],
        .offset = 0,
        .range = vk::WholeSize,
    };

    writes[i] = vk::WriteDescriptorSet{
        .dstSet = *descriptorSet,
        .dstBinding = i,
        .dstArrayElement = 0,
        .descriptorCount = 1,
        .descriptorType = vk::DescriptorType::eStorageBuffer,
        .pBufferInfo = &bufferInfos[i],
    };
  }

  gpuContext.getDevice().updateDescriptorSets(writes, {});
}

void CullPipeline::bindPyramid(vk::ImageView pyramidView)
{
  vk::DescriptorImageInfo imageInfo{
      .imageView = pyramidView,
      .imageLayout = vk::ImageLayout::eGeneral,
  };

  vk::WriteDescriptorSet write{
      .dstSet = *descriptorSet,
      .dstBinding = 5,
      .dstArrayElement = 0,
      .descriptorCount = 1,
      .descriptorType = vk::DescriptorType::eSampledImage,
      .pImageInfo = &imageInfo,
  };

  gpuContext.getDevice().updateDescriptorSets(write, {});
}

void CullPipeline::updateOcclusion(const CullOcclusionData &data, uint32_t frameIndex)
{
  assert(frameIndex < MAX_FRAMES_IN_FLIGHT);

  memcpy(static_cast<char *>(occlusionMapped) + occlusionStride * frameIndex, &data, sizeof(data));
}

void CullPipeline::dispatch(vk::raii::CommandBuffer &commandBuffer, const CullPushConstants &pushConstants, uint32_t frameIndex)
{
  if (pushConstants.slotCount == 0)
    return;

  uint32_t dynamicOffset = static_cast<uint32_t>(occlusionStride * frameIndex);

  commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, *pipeline);
  commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute, *pipelineLayout, 0, *descriptorSet, dynamicOffset);
  commandBuffer.pushConstants<CullPushConstants>(*pipelineLayout, vk::ShaderStageFlagBits::eCompute, 0, pushConstants);
  commandBuffer.dispatch((pushConstants.slotCount + CULL_WORKGROUP_SIZE - 1) / CULL_WORKGROUP_SIZE, 1, 1);
}
