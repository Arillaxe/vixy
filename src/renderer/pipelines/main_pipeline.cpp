#include <renderer/pipelines/main_pipeline.hpp>

#include <renderer/vertex.hpp>
#include <renderer/ubo.hpp>
#include <renderer/push.hpp>
#include <renderer/texture.hpp>
#include <array>
#include <vector>

namespace
{
  constexpr float SHADOW_DEPTH_BIAS_CONSTANT = 1.0f;
  constexpr float SHADOW_DEPTH_BIAS_SLOPE = 1.75f;

  constexpr std::array<vk::VertexInputBindingDescription, 2> CHUNK_BINDINGS{{
      {
          .binding = 0,
          .stride = sizeof(ChunkVertex),
          .inputRate = vk::VertexInputRate::eVertex,
      },
      {
          .binding = 1,
          .stride = sizeof(ChunkInstance),
          .inputRate = vk::VertexInputRate::eInstance,
      },
  }};

  constexpr std::array<vk::VertexInputAttributeDescription, 5> CHUNK_ATTRIBUTES{{
      {
          .location = 0,
          .binding = 0,
          .format = vk::Format::eR32Uint,
          .offset = offsetof(ChunkVertex, data),
      },
      {
          .location = 1,
          .binding = 0,
          .format = vk::Format::eR32Uint,
          .offset = offsetof(ChunkVertex, textureId),
      },
      {
          .location = 2,
          .binding = 1,
          .format = vk::Format::eR32G32B32A32Sfloat,
          .offset = offsetof(ChunkInstance, origin),
      },
      {
          .location = 3,
          .binding = 1,
          .format = vk::Format::eR32Sfloat,
          .offset = offsetof(ChunkInstance, dither),
      },
      {
          .location = 4,
          .binding = 1,
          .format = vk::Format::eR32G32B32Uint,
          .offset = offsetof(ChunkInstance, biomeCorners),
      },
  }};
} // namespace

MainPipeline::MainPipeline(GpuContext &context, GpuSwapchain &swapchain, GpuResource &resource, vk::Format shadowDepthFormat)
    : GpuPipeline(context, swapchain, resource, "slang.spv"),
      shadowFormat(shadowDepthFormat)
{
  initialize();
  entityPipeline = createEntityPipeline();
  skyPipeline = createSkyPipeline();
  shadowPipeline = createShadowPipeline();
  waterPipeline = createWaterPipeline();
  icePipeline = createIcePipeline();
  cloudPipeline = createCloudPipeline();
}

vk::PipelineVertexInputStateCreateInfo MainPipeline::chunkVertexInput(bool withBiome)
{
  return {
      .vertexBindingDescriptionCount = static_cast<uint32_t>(CHUNK_BINDINGS.size()),
      .pVertexBindingDescriptions = CHUNK_BINDINGS.data(),
      .vertexAttributeDescriptionCount = static_cast<uint32_t>(withBiome ? CHUNK_ATTRIBUTES.size() : CHUNK_ATTRIBUTES.size() - 1),
      .pVertexAttributeDescriptions = CHUNK_ATTRIBUTES.data(),
  };
}

vk::raii::PipelineLayout MainPipeline::createPipelineLayout()
{
  vk::PushConstantRange pushRange{
      .stageFlags = vk::ShaderStageFlagBits::eVertex,
      .offset = 0,
      .size = sizeof(PushConstants),
  };

  vk::PipelineLayoutCreateInfo pipelineLayoutInfo{
      .setLayoutCount = 1,
      .pSetLayouts = &*descriptorSetLayout,
      .pushConstantRangeCount = 1,
      .pPushConstantRanges = &pushRange,
  };

  return vk::raii::PipelineLayout(gpuContext.getDevice(), pipelineLayoutInfo);
}

vk::raii::Pipeline MainPipeline::createPipeline()
{
  return buildPipeline(chunkVertexInput(true), {.vertexEntry = "vertMain", .fragmentEntry = "fragMain"});
}

vk::raii::Pipeline MainPipeline::createSkyPipeline()
{
  vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};

  return buildPipeline(vertexInputInfo, {
                                            .vertexEntry = "skyVertMain",
                                            .fragmentEntry = "skyFragMain",
                                            .depthTest = false,
                                            .depthWrite = false,
                                            .cullMode = vk::CullModeFlagBits::eNone,
                                        });
}

vk::raii::Pipeline MainPipeline::createShadowPipeline()
{
  return buildPipeline(chunkVertexInput(false), {
                                               .vertexEntry = "shadowVertMain",
                                               .fragmentEntry = "shadowFragMain",
                                               .cullMode = vk::CullModeFlagBits::eNone,
                                               .shadow = true,
                                           });
}

vk::raii::Pipeline MainPipeline::createWaterPipeline()
{
  return buildPipeline(chunkVertexInput(false), {
                                               .vertexEntry = "waterVertMain",
                                               .fragmentEntry = "waterFragMain",
                                               .depthWrite = false,
                                               .cullMode = vk::CullModeFlagBits::eNone,
                                               .blend = true,
                                           });
}

vk::raii::Pipeline MainPipeline::createIcePipeline()
{
  return buildPipeline(chunkVertexInput(false), {
                                               .vertexEntry = "iceVertMain",
                                               .fragmentEntry = "iceFragMain",
                                               .depthWrite = false,
                                               .cullMode = vk::CullModeFlagBits::eNone,
                                               .blend = true,
                                           });
}

vk::raii::Pipeline MainPipeline::createCloudPipeline()
{
  vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};

  return buildPipeline(vertexInputInfo, {
                                            .vertexEntry = "skyVertMain",
                                            .fragmentEntry = "cloudFragMain",
                                            .depthWrite = false,
                                            .cullMode = vk::CullModeFlagBits::eNone,
                                            .blend = true,
                                            .sampleShading = false,
                                        });
}

vk::raii::Pipeline MainPipeline::createEntityPipeline()
{
  vk::VertexInputBindingDescription binding{
      .binding = 0,
      .stride = sizeof(Vertex),
      .inputRate = vk::VertexInputRate::eVertex,
  };

  std::array<vk::VertexInputAttributeDescription, 4> attributes{{
      {
          .location = 0,
          .binding = 0,
          .format = vk::Format::eR32G32B32Sfloat,
          .offset = offsetof(Vertex, position),
      },
      {
          .location = 1,
          .binding = 0,
          .format = vk::Format::eR32G32Sfloat,
          .offset = offsetof(Vertex, texCoord),
      },
      {
          .location = 2,
          .binding = 0,
          .format = vk::Format::eR32G32B32Sfloat,
          .offset = offsetof(Vertex, normal),
      },
      {
          .location = 3,
          .binding = 0,
          .format = vk::Format::eR32Uint,
          .offset = offsetof(Vertex, textureId),
      },
  }};

  vk::PipelineVertexInputStateCreateInfo vertexInputInfo{
      .vertexBindingDescriptionCount = 1,
      .pVertexBindingDescriptions = &binding,
      .vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size()),
      .pVertexAttributeDescriptions = attributes.data(),
  };

  return buildPipeline(vertexInputInfo, {.vertexEntry = "entityVertMain", .fragmentEntry = "fragMain"});
}

vk::raii::Pipeline MainPipeline::buildPipeline(const vk::PipelineVertexInputStateCreateInfo &vertexInputInfo, const PipelineVariant &variant)
{
  vk::PipelineShaderStageCreateInfo vertShaderStageInfo{
      .stage = vk::ShaderStageFlagBits::eVertex,
      .module = shader.getShaderModule(),
      .pName = variant.vertexEntry,
  };

  vk::PipelineShaderStageCreateInfo fragShaderStageInfo{
      .stage = vk::ShaderStageFlagBits::eFragment,
      .module = shader.getShaderModule(),
      .pName = variant.fragmentEntry,
  };

  vk::PipelineShaderStageCreateInfo shaderStages[] = {vertShaderStageInfo, fragShaderStageInfo};

  vk::PipelineInputAssemblyStateCreateInfo inputAssembly{
      .topology = vk::PrimitiveTopology::eTriangleList,
  };

  std::vector<vk::DynamicState> dynamicStates = {vk::DynamicState::eViewport, vk::DynamicState::eScissor, vk::DynamicState::ePrimitiveTopology};
  vk::PipelineDynamicStateCreateInfo dynamicState{
      .dynamicStateCount = static_cast<uint32_t>(dynamicStates.size()),
      .pDynamicStates = dynamicStates.data(),
  };

  vk::PipelineViewportStateCreateInfo viewportState{
      .viewportCount = 1,
      .scissorCount = 1,
  };

  vk::PipelineRasterizationStateCreateInfo rasterizer{
      .depthClampEnable = vk::False,
      .rasterizerDiscardEnable = vk::False,
      .polygonMode = vk::PolygonMode::eFill,
      .cullMode = variant.cullMode,
      .frontFace = vk::FrontFace::eCounterClockwise,
      .depthBiasEnable = variant.shadow ? vk::True : vk::False,
      .depthBiasConstantFactor = variant.shadow ? SHADOW_DEPTH_BIAS_CONSTANT : 0.0f,
      .depthBiasClamp = 0.0f,
      .depthBiasSlopeFactor = variant.shadow ? SHADOW_DEPTH_BIAS_SLOPE : 0.0f,
      .lineWidth = 1.0f,
  };

  vk::PipelineMultisampleStateCreateInfo multisampling{
      .rasterizationSamples = variant.shadow ? vk::SampleCountFlagBits::e1 : gpuContext.getMsaaSamples(),
      .sampleShadingEnable = variant.shadow || !variant.sampleShading ? vk::False : vk::True,
      .minSampleShading = variant.shadow || !variant.sampleShading ? 0.0f : 0.2f,
  };

  vk::PipelineColorBlendAttachmentState colorBlendAttachment{
      .blendEnable = variant.blend ? vk::True : vk::False,
      .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
      .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
      .colorBlendOp = vk::BlendOp::eAdd,
      .srcAlphaBlendFactor = vk::BlendFactor::eOne,
      .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
      .alphaBlendOp = vk::BlendOp::eAdd,
      .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
  };

  vk::PipelineColorBlendStateCreateInfo colorBlending{
      .logicOpEnable = vk::False,
      .logicOp = vk::LogicOp::eCopy,
      .attachmentCount = variant.shadow ? 0u : 1u,
      .pAttachments = variant.shadow ? nullptr : &colorBlendAttachment,
  };

  vk::PipelineDepthStencilStateCreateInfo depthStencil{
      .depthTestEnable = variant.depthTest ? vk::True : vk::False,
      .depthWriteEnable = variant.depthWrite ? vk::True : vk::False,
      .depthCompareOp = variant.shadow ? vk::CompareOp::eLess : vk::CompareOp::eGreater,
      .depthBoundsTestEnable = vk::False,
      .stencilTestEnable = vk::False,
  };

  vk::StructureChain<
      vk::GraphicsPipelineCreateInfo,
      vk::PipelineRenderingCreateInfo>
      pipelineCreateInfoChain = {
          {
              .stageCount = 2,
              .pStages = shaderStages,
              .pVertexInputState = &vertexInputInfo,
              .pInputAssemblyState = &inputAssembly,
              .pViewportState = &viewportState,
              .pRasterizationState = &rasterizer,
              .pMultisampleState = &multisampling,
              .pDepthStencilState = &depthStencil,
              .pColorBlendState = &colorBlending,
              .pDynamicState = &dynamicState,
              .layout = pipelineLayout,
              .renderPass = nullptr,
          },
          {.colorAttachmentCount = variant.shadow ? 0u : 1u,
           .pColorAttachmentFormats = variant.shadow ? nullptr : &gpuSwapchain.getSurfaceFormat().format,
           .depthAttachmentFormat = variant.shadow ? shadowFormat : findDepthFormat()},
      };

  return vk::raii::Pipeline(gpuContext.getDevice(), nullptr, pipelineCreateInfoChain.get<vk::GraphicsPipelineCreateInfo>());
}

vk::raii::DescriptorSetLayout MainPipeline::createDescriptorSetLayout()
{
  std::array<vk::DescriptorSetLayoutBinding, 3> bindings{{
      {
          .binding = 0,
          .descriptorType = vk::DescriptorType::eUniformBufferDynamic,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
      },
      {
          .binding = 1,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .descriptorCount = MAX_TEXTURES,
          .stageFlags = vk::ShaderStageFlagBits::eFragment,
      },
      {
          .binding = 2,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eFragment,
      },
  }};

  std::array<vk::DescriptorBindingFlags, 3> flags = {{
      {},
      vk::DescriptorBindingFlagBits::ePartiallyBound,
      {},
  }};

  vk::DescriptorSetLayoutBindingFlagsCreateInfo flagsInfo{
      .bindingCount = static_cast<uint32_t>(flags.size()),
      .pBindingFlags = flags.data(),
  };

  vk::DescriptorSetLayoutCreateInfo layoutInfo{
      .pNext = &flagsInfo,
      .bindingCount = static_cast<uint32_t>(bindings.size()),
      .pBindings = bindings.data(),
  };

  return vk::raii::DescriptorSetLayout(gpuContext.getDevice(), layoutInfo);
}

vk::raii::DescriptorSet MainPipeline::createDescriptorSet()
{
  vk::DescriptorSetAllocateInfo allocInfo{
      .descriptorPool = gpuResource.getDescriptorPool(),
      .descriptorSetCount = 1,
      .pSetLayouts = &*descriptorSetLayout,
  };

  auto set = std::move(gpuContext.getDevice().allocateDescriptorSets(allocInfo).front());

  vk::DescriptorBufferInfo bufferInfo{
      .buffer = gpuUbo.getUniformBuffer(),
      .offset = 0,
      .range = sizeof(UniformBufferObject),
  };

  std::array<vk::WriteDescriptorSet, 1> descriptorWrite{{
      {
          .dstSet = set,
          .dstBinding = 0,
          .dstArrayElement = 0,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eUniformBufferDynamic,
          .pBufferInfo = &bufferInfo,
      },
  }};

  gpuContext.getDevice().updateDescriptorSets(descriptorWrite, {});

  return set;
}
