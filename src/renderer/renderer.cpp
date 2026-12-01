#include <renderer/renderer.hpp>

#include <ecs/components/mesh_component.hpp>
#include <ecs/components/transform_component.hpp>
#include <renderer/push.hpp>
#include <cassert>
#include <core/chunk.hpp>
#include <core/block.hpp>
#include <iostream>
#include <algorithm>
#include <core/frustum_culler.hpp>
#include <renderer/mesh_allocator.hpp>
#include <renderer/ubo.hpp>

static_assert(BLOCK_TEXTURE_COUNT <= MAX_TEXTURES);

constexpr uint32_t MAX_CHUNK_SLOTS = 100000;
constexpr uint32_t MAX_DRAW_COUNT = MAX_CHUNK_SLOTS * MAX_DRAWS_PER_CHUNK;
constexpr uint32_t SHADOW_MAX_DRAW_COUNT = 65536;
constexpr uint32_t WATER_MAX_DRAW_COUNT = MAX_CHUNK_SLOTS;
constexpr uint32_t ICE_MAX_DRAW_COUNT = MAX_CHUNK_SLOTS;
constexpr uint32_t CAMERA_PASS = 0;
constexpr uint32_t WATER_PASS = 1;
constexpr uint32_t ICE_PASS = 2;
constexpr uint32_t SHADOW_PASS_BASE = 3;
constexpr uint32_t CULL_PASS_COUNT = SHADOW_PASS_BASE + SHADOW_CASCADE_COUNT;
constexpr uint32_t FRAME_DRAW_COUNT = MAX_DRAW_COUNT + WATER_MAX_DRAW_COUNT + ICE_MAX_DRAW_COUNT + SHADOW_MAX_DRAW_COUNT * SHADOW_CASCADE_COUNT;
constexpr uint32_t NO_SLOT = UINT32_MAX;
constexpr float LOD_FADE_SECONDS = 0.6f;
constexpr float MAX_DAY_STEP_SECONDS = 0.25f;
constexpr float TIME_WINDOW_MARGIN = 10.0f;
constexpr float FRAME_GRAPH_MIN_SCALE_MS = 33.3f;
constexpr float FRAME_GRAPH_WIDTH = 360.0f;
constexpr float FRAME_GRAPH_HEIGHT = 60.0f;
constexpr size_t FRAME_GRAPH_BUCKETS = 360;
constexpr double FRAME_GRAPH_REFRESH_SECONDS = 0.1;
constexpr float ANIMATION_TIME_WRAP = 3600.0f;
constexpr glm::vec3 UNDERWATER_FOG_COLOR{0.04f, 0.17f, 0.30f};
constexpr float UNDERWATER_FOG_MIN_BRIGHTNESS = 0.08f;
constexpr float UNDERWATER_FOG_START = 0.0f;
constexpr float UNDERWATER_FOG_END = 28.0f * VOXEL_SIZE;
constexpr double CLOUD_CELL_SIZE = 12.0 * VOXEL_SIZE;
constexpr float CLOUD_THICKNESS_VOXELS = 4.0f;
constexpr double CLOUD_PERIOD = 1024.0;
constexpr glm::dvec2 CLOUD_WIND_DIRECTION{1.0, 0.0};
constexpr float CLOUD_MIN_ALTITUDE_VOXELS = 100.0f;
constexpr float CLOUD_MAX_ALTITUDE_VOXELS = 320.0f;
constexpr float CLOUD_MAX_WIND_SPEED = 10.0f;
constexpr float CLOUD_SHADOW_FADE_LOW = 0.02f;
constexpr float CLOUD_SHADOW_FADE_HIGH = 0.25f;
constexpr vk::DeviceSize DRAW_COMMAND_SIZE = sizeof(vk::DrawIndexedIndirectCommand);
constexpr vk::DeviceSize MAX_DRAW_SIZE = DRAW_COMMAND_SIZE * FRAME_DRAW_COUNT;
constexpr vk::DeviceSize MAX_INSTANCE_SIZE = sizeof(ChunkInstance) * FRAME_DRAW_COUNT;
constexpr vk::DeviceSize CHUNK_TABLE_SIZE = sizeof(ChunkCullData) * MAX_CHUNK_SLOTS;
constexpr vk::DeviceSize DRAW_COUNT_SIZE = sizeof(uint32_t) * MAX_FRAMES_IN_FLIGHT * CULL_PASS_COUNT;

static_assert(sizeof(vk::DrawIndexedIndirectCommand) == 20);
static_assert(BLOCK_TEXTURE_COUNT <= 32, "cutoutTextureMask has one bit per texture");

namespace
{
	uint32_t passDrawBase(uint32_t frameIndex, uint32_t pass)
	{
		uint32_t base = 0;

		if (pass >= WATER_PASS)
			base += MAX_DRAW_COUNT;

		if (pass >= ICE_PASS)
			base += WATER_MAX_DRAW_COUNT;

		if (pass >= SHADOW_PASS_BASE)
			base += ICE_MAX_DRAW_COUNT + (pass - SHADOW_PASS_BASE) * SHADOW_MAX_DRAW_COUNT;

		return FRAME_DRAW_COUNT * frameIndex + base;
	}

	uint32_t passMaxDraws(uint32_t pass)
	{
		if (pass == CAMERA_PASS)
			return MAX_DRAW_COUNT;

		if (pass == WATER_PASS)
			return WATER_MAX_DRAW_COUNT;

		return pass == ICE_PASS ? ICE_MAX_DRAW_COUNT : SHADOW_MAX_DRAW_COUNT;
	}

	uint32_t passCountIndex(uint32_t frameIndex, uint32_t pass)
	{
		return frameIndex * CULL_PASS_COUNT + pass;
	}

	uint32_t cutoutTextureMask()
	{
		uint32_t mask = 0;

		for (uint32_t texture = 0; texture < BLOCK_TEXTURE_COUNT; texture++)
		{
			if (isCutoutTexture(texture))
				mask |= 1u << texture;
		}

		return mask;
	}
} // namespace

Renderer::Renderer(Window &win, Scene &_scene, Camera &cam, ThreadQueue<ChunkMeshMessage> &mQueue, ThreadQueue<MeshAllocation> &fQueue)
		: window(win),
			gpuContext(win),
			gpuCommand(gpuContext),
			gpuResource(gpuContext, gpuCommand),
			gpuSwapchain(gpuContext, win, gpuResource, gpuSynchronization),
			scene(_scene),
			commandBuffers(gpuCommand.createCommandBuffers(MAX_FRAMES_IN_FLIGHT)),
			shadowMap(gpuContext, gpuResource),
			mainPipeline(gpuContext, gpuSwapchain, gpuResource, shadowMap.getFormat()),
			cullPipeline(gpuContext, gpuResource),
			camera(cam),
			queryPool(
					gpuContext.getDevice(),
					vk::QueryPoolCreateInfo{}
							.setQueryType(vk::QueryType::eTimestamp)
							.setQueryCount(MAX_FRAMES_IN_FLIGHT * 2)),
			meshQueue(mQueue),
			freeQueue(fQueue),
			gui(window, gpuContext, gpuResource, gpuSwapchain),
			vertexBuffer(gpuResource.createBuffer(VERTEX_BUFFER_SIZE, vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst, true)),
			vertexBufferMemory(gpuResource.getBufferMemory(vertexBuffer, vk::MemoryPropertyFlagBits::eDeviceLocal)),
			indexBuffer(gpuResource.createBuffer(INDEX_BUFFER_SIZE, vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst, true)),
			indexBufferMemory(gpuResource.getBufferMemory(indexBuffer, vk::MemoryPropertyFlagBits::eDeviceLocal)),
			indirectBuffer(gpuResource.createBuffer(MAX_DRAW_SIZE * MAX_FRAMES_IN_FLIGHT, vk::BufferUsageFlagBits::eIndirectBuffer | vk::BufferUsageFlagBits::eStorageBuffer)),
			indirectBufferMemory(gpuResource.getBufferMemory(indirectBuffer, vk::MemoryPropertyFlagBits::eDeviceLocal)),
			instanceBuffer(gpuResource.createBuffer(MAX_INSTANCE_SIZE * MAX_FRAMES_IN_FLIGHT, vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eStorageBuffer)),
			instanceBufferMemory(gpuResource.getBufferMemory(instanceBuffer, vk::MemoryPropertyFlagBits::eDeviceLocal)),
			drawCountBuffer(gpuResource.createBuffer(DRAW_COUNT_SIZE, vk::BufferUsageFlagBits::eIndirectBuffer | vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eTransferDst)),
			drawCountBufferMemory(gpuResource.getBufferMemory(drawCountBuffer, vk::MemoryPropertyFlagBits::eDeviceLocal)),
			chunkTableBuffer(gpuResource.createBuffer(CHUNK_TABLE_SIZE, vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eTransferDst)),
			chunkTableBufferMemory(gpuResource.getBufferMemory(chunkTableBuffer, vk::MemoryPropertyFlagBits::eDeviceLocal)),
			chunkStagingBuffer(gpuResource.createBuffer(CHUNK_TABLE_SIZE * MAX_FRAMES_IN_FLIGHT, vk::BufferUsageFlagBits::eTransferSrc)),
			chunkStagingBufferMemory(gpuResource.getBufferMemory(chunkStagingBuffer, vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent)),
			textureManager(gpuResource),
			sampler(createSampler())
{
	for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++)
	{
		gpuSynchronization.emplace_back(gpuContext);
	}

	chunkStaging = static_cast<ChunkCullData *>(chunkStagingBufferMemory.mapMemory(0, CHUNK_TABLE_SIZE * MAX_FRAMES_IN_FLIGHT));
	cullPipeline.bindBuffers(*chunkTableBuffer, *indirectBuffer, *instanceBuffer, *drawCountBuffer);

	for (uint32_t slot = 0; slot < BLOCK_TEXTURE_COUNT; slot++)
	{
		[[maybe_unused]] uint32_t id = loadTexture(BLOCK_TEXTURE_PATHS[slot]);
		assert(id == slot);
	}

	bindShadowMap();
}

void Renderer::bindShadowMap()
{
	vk::DescriptorImageInfo imageInfo{
			.sampler = shadowMap.getSampler(),
			.imageView = shadowMap.getArrayView(),
			.imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
	};

	vk::WriteDescriptorSet write{
			.dstSet = *mainPipeline.getDescriptorSet(),
			.dstBinding = 2,
			.dstArrayElement = 0,
			.descriptorCount = 1,
			.descriptorType = vk::DescriptorType::eCombinedImageSampler,
			.pImageInfo = &imageInfo,
	};

	gpuContext.getDevice().updateDescriptorSets(write, {});
}

uint32_t Renderer::loadTexture(const std::string &filename)
{
	auto &texture = textureManager.loadTexture(filename);
	auto &descriptorSet = mainPipeline.getDescriptorSet();

	vk::DescriptorImageInfo descriptorInfo{
			.sampler = *sampler,
			.imageView = *texture.view,
			.imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
	};

	vk::WriteDescriptorSet write{
			.dstSet = *descriptorSet,
			.dstBinding = 1,
			.dstArrayElement = texture.id,
			.descriptorCount = 1,
			.descriptorType =
					vk::DescriptorType::eCombinedImageSampler,
			.pImageInfo = &descriptorInfo,
	};

	gpuContext.getDevice().updateDescriptorSets(write, {});

	return texture.id;
}

vk::raii::Sampler Renderer::createSampler()
{
	vk::SamplerCreateInfo samplerInfo{
			.magFilter = vk::Filter::eNearest,
			.minFilter = vk::Filter::eNearest,

			.mipmapMode = vk::SamplerMipmapMode::eLinear,

			.addressModeU = vk::SamplerAddressMode::eRepeat,
			.addressModeV = vk::SamplerAddressMode::eRepeat,
			.addressModeW = vk::SamplerAddressMode::eRepeat,

			.mipLodBias = 0.0f,

			.anisotropyEnable = VK_FALSE,
			.maxAnisotropy = 1.0f,

			.compareEnable = VK_FALSE,

			.minLod = 0.0f,
			.maxLod = VK_LOD_CLAMP_NONE,

			.borderColor = vk::BorderColor::eIntOpaqueBlack,

			.unnormalizedCoordinates = VK_FALSE,
	};

	return vk::raii::Sampler{
			gpuContext.getDevice(),
			samplerInfo,
	};
}

void Renderer::transitionImageLayout(
		vk::raii::CommandBuffer &commandBuffer,
		vk::Image image,
		vk::ImageLayout oldLayout,
		vk::ImageLayout newLayout,
		vk::AccessFlags2 srcAccessMask,
		vk::AccessFlags2 dstAccessMask,
		vk::PipelineStageFlags2 srcStageMask,
		vk::PipelineStageFlags2 dstStageMask,
		vk::ImageAspectFlags imageAspectFlags)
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
					.levelCount = 1,
					.baseArrayLayer = 0,
					.layerCount = 1,
			},
	};

	vk::DependencyInfo dependencyInfo = {
			.dependencyFlags = {},
			.imageMemoryBarrierCount = 1,
			.pImageMemoryBarriers = &barrier,
	};

	commandBuffer.pipelineBarrier2(dependencyInfo);
}

void Renderer::memoryBarrier(
		vk::raii::CommandBuffer &commandBuffer,
		vk::PipelineStageFlags2 srcStageMask,
		vk::AccessFlags2 srcAccessMask,
		vk::PipelineStageFlags2 dstStageMask,
		vk::AccessFlags2 dstAccessMask)
{
	vk::MemoryBarrier2 barrier = {
			.srcStageMask = srcStageMask,
			.srcAccessMask = srcAccessMask,
			.dstStageMask = dstStageMask,
			.dstAccessMask = dstAccessMask,
	};

	vk::DependencyInfo dependencyInfo = {
			.dependencyFlags = {},
			.memoryBarrierCount = 1,
			.pMemoryBarriers = &barrier,
	};

	commandBuffer.pipelineBarrier2(dependencyInfo);
}

void Renderer::releaseSlot(uint32_t slot, const MeshAllocation &allocation)
{
	if (slot != NO_SLOT)
	{
		dirtySlots[slot] = ChunkCullData{};
		freeSlots.push_back(slot);
	}

	totalIndices -= allocation.indexCount;
	unsubmittedFrees.push_back(allocation);
}

void Renderer::applyMeshMessages()
{
	meshQueueSize = meshQueue.getSize();

	const auto now = std::chrono::steady_clock::now();
	ChunkMeshMessage message;

	while (meshQueue.tryPop(message))
	{
		auto *load = std::get_if<ChunkMeshLoad>(&message);
		auto *unload = std::get_if<ChunkMeshUnload>(&message);
		ChunkMeshKey key = load ? load->allocation.key : unload->key;

		auto it = chunkMeshesAllocations.find(key);
		bool existed = it != chunkMeshesAllocations.end();
		bool inheritFade = false;
		auto inheritedStart = now;

		if (existed)
		{
			ChunkDrawEntry &entry = it->second;

			if (unload && unload->fade && entry.slot != NO_SLOT)
			{
				auto fadeStart = now;

				if (entry.fadingIn)
				{
					float visible = std::min(std::chrono::duration<float>(now - entry.fadeStart).count() / LOD_FADE_SECONDS, 1.0f);
					fadeStart = now - std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<float>((1.0f - visible) * LOD_FADE_SECONDS));
				}

				fadingOut.push_back(FadingOutEntry{
						.allocation = entry.allocation,
						.slot = entry.slot,
						.cull = entry.cull,
						.fadeStart = fadeStart,
				});
			}
			else
			{
				releaseSlot(entry.slot, entry.allocation);
			}

			inheritFade = entry.fadingIn;
			inheritedStart = entry.fadeStart;
			chunkMeshesAllocations.erase(it);
		}

		if (!load)
			continue;

		const MeshAllocation &allocation = load->allocation;
		uint32_t slot = NO_SLOT;

		if (!freeSlots.empty())
		{
			slot = freeSlots.back();
			freeSlots.pop_back();
		}
		else if (slotCount < MAX_CHUNK_SLOTS)
		{
			slot = slotCount++;
		}

		assert(allocation.vertexOffset % sizeof(ChunkVertex) == 0);
		assert(allocation.indexOffset % sizeof(ChunkIndex) == 0);

		float scale = static_cast<float>(VOXEL_SIZE * (1 << key.w));
		glm::vec3 origin = glm::vec3(key) * (CHUNK_SIZE * scale);
		bool hasRange = allocation.maxY > allocation.minY;
		bool fadeIn = existed ? inheritFade : load->fade;

		ChunkCullData cull{
				.originScale = glm::vec4(origin, scale),
				.firstIndex = static_cast<uint32_t>(allocation.indexOffset / sizeof(ChunkIndex)),
				.vertexOffset = static_cast<int32_t>(allocation.vertexOffset / sizeof(ChunkVertex)),
				.faceIndexCounts = allocation.faceIndexCounts,
				.minY = hasRange ? allocation.minY : origin.y,
				.maxY = hasRange ? allocation.maxY : origin.y + CHUNK_SIZE * scale,
				.dither = fadeIn ? 0.0f : 1.0f,
				.waterIndexCount = allocation.waterIndexCount,
				.biomeCorners = {load->biomeCorners[0], load->biomeCorners[1], load->biomeCorners[2]},
				.iceIndexCount = allocation.iceIndexCount,
		};

		if (slot != NO_SLOT)
			dirtySlots[slot] = cull;

		if (fadeIn && !existed)
			fadingInKeys.push_back(key);

		totalIndices += allocation.indexCount;
		chunkMeshesAllocations.emplace(key, ChunkDrawEntry{
				.allocation = allocation,
				.slot = slot,
				.cull = cull,
				.fadeStart = existed && inheritFade ? inheritedStart : now,
				.fadingIn = fadeIn,
		});
	}
}

void Renderer::updateFades()
{
	const auto now = std::chrono::steady_clock::now();

	auto progress = [now](std::chrono::steady_clock::time_point start)
	{
		return std::chrono::duration<float>(now - start).count() / LOD_FADE_SECONDS;
	};

	auto advanceFadeIn = [&](const ChunkMeshKey &key)
	{
		auto it = chunkMeshesAllocations.find(key);

		if (it == chunkMeshesAllocations.end() || !it->second.fadingIn)
			return true;

		ChunkDrawEntry &entry = it->second;
		float t = progress(entry.fadeStart);
		bool done = t >= 1.0f;

		entry.cull.dither = done ? 1.0f : t;
		entry.fadingIn = !done;

		if (entry.slot != NO_SLOT)
			dirtySlots[entry.slot] = entry.cull;

		return done;
	};

	auto advanceFadeOut = [&](FadingOutEntry &entry)
	{
		float t = progress(entry.fadeStart);

		if (t >= 1.0f)
		{
			releaseSlot(entry.slot, entry.allocation);
			return true;
		}

		entry.cull.dither = t - 1.0f;
		dirtySlots[entry.slot] = entry.cull;

		return false;
	};

	std::erase_if(fadingInKeys, advanceFadeIn);
	std::erase_if(fadingOut, advanceFadeOut);
}

void Renderer::recordCulling(vk::raii::CommandBuffer &commandBuffer, const ShadowCascades &cascades, uint32_t cascadeMask)
{
	memoryBarrier(
			commandBuffer,
			vk::PipelineStageFlagBits2::eComputeShader | vk::PipelineStageFlagBits2::eDrawIndirect | vk::PipelineStageFlagBits2::eTransfer,
			vk::AccessFlagBits2::eShaderStorageWrite | vk::AccessFlagBits2::eTransferWrite,
			vk::PipelineStageFlagBits2::eTransfer,
			vk::AccessFlagBits2::eTransferWrite);

	if (!dirtySlots.empty())
	{
		uint32_t stagingBase = MAX_CHUNK_SLOTS * frameIndex;
		std::vector<vk::BufferCopy> regions;
		regions.reserve(dirtySlots.size());

		for (auto &[slot, data] : dirtySlots)
		{
			uint32_t stagingIndex = stagingBase + static_cast<uint32_t>(regions.size());
			chunkStaging[stagingIndex] = data;

			regions.push_back(vk::BufferCopy{
					.srcOffset = sizeof(ChunkCullData) * stagingIndex,
					.dstOffset = sizeof(ChunkCullData) * slot,
					.size = sizeof(ChunkCullData),
			});
		}

		commandBuffer.copyBuffer(*chunkStagingBuffer, *chunkTableBuffer, regions);
		dirtySlots.clear();
	}

	commandBuffer.fillBuffer(*drawCountBuffer, sizeof(uint32_t) * passCountIndex(frameIndex, 0), sizeof(uint32_t) * CULL_PASS_COUNT, 0);

	memoryBarrier(
			commandBuffer,
			vk::PipelineStageFlagBits2::eTransfer,
			vk::AccessFlagBits2::eTransferWrite,
			vk::PipelineStageFlagBits2::eComputeShader,
			vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite);

	auto dispatchPass = [&](uint32_t pass, const FrustumCuller &culler, const glm::vec3 &viewPoint, CullMode mode)
	{
		CullPushConstants pushConstants{
				.viewPoint = viewPoint,
				.mode = mode,
				.slotCount = slotCount,
				.outputBase = passDrawBase(frameIndex, pass),
				.countIndex = passCountIndex(frameIndex, pass),
				.maxDraws = passMaxDraws(pass),
		};

		const auto &planes = culler.getPlanes();

		for (uint32_t i = 0; i < 6; i++)
			pushConstants.planes[i] = glm::vec4(planes[i].normal, planes[i].d);

		cullPipeline.dispatch(commandBuffer, pushConstants);
	};

	float aspectRatio = static_cast<float>(gpuSwapchain.getExtent().width) / static_cast<float>(gpuSwapchain.getExtent().height);

	const FrustumCuller cameraCuller(camera, aspectRatio);

	dispatchPass(CAMERA_PASS, cameraCuller, camera.position, CULL_MODE_CAMERA);
	dispatchPass(WATER_PASS, cameraCuller, camera.position, CULL_MODE_WATER);
	dispatchPass(ICE_PASS, cameraCuller, camera.position, CULL_MODE_ICE);

	for (uint32_t cascade = 0; cascade < SHADOW_CASCADE_COUNT; cascade++)
	{
		if (cascadeMask & (1u << cascade))
			dispatchPass(SHADOW_PASS_BASE + cascade, FrustumCuller(cascades.cascades[cascade].viewProjection), cascades.lightDirection, CULL_MODE_DIRECTIONAL);
	}

	memoryBarrier(
			commandBuffer,
			vk::PipelineStageFlagBits2::eComputeShader,
			vk::AccessFlagBits2::eShaderStorageWrite,
			vk::PipelineStageFlagBits2::eDrawIndirect | vk::PipelineStageFlagBits2::eVertexAttributeInput,
			vk::AccessFlagBits2::eIndirectCommandRead | vk::AccessFlagBits2::eVertexAttributeRead);
}

void Renderer::recordShadows(vk::raii::CommandBuffer &commandBuffer, const ShadowCascades &cascades, uint32_t cascadeMask)
{
	const vk::ImageSubresourceRange allLayers{
			.aspectMask = vk::ImageAspectFlagBits::eDepth,
			.baseMipLevel = 0,
			.levelCount = 1,
			.baseArrayLayer = 0,
			.layerCount = SHADOW_CASCADE_COUNT,
	};

	if (!shadowsEnabled)
	{
		vk::ImageMemoryBarrier2 toSampledOnly{
				.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
				.srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
				.dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
				.dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
				.oldLayout = vk::ImageLayout::eUndefined,
				.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
				.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
				.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
				.image = shadowMap.getImage(),
				.subresourceRange = allLayers,
		};

		commandBuffer.pipelineBarrier2(vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &toSampledOnly});
		return;
	}

	if (cascadeMask == 0)
		return;

	std::array<vk::ImageMemoryBarrier2, SHADOW_CASCADE_COUNT> toAttachment{};
	std::array<vk::ImageMemoryBarrier2, SHADOW_CASCADE_COUNT> toSampled{};
	uint32_t barrierCount = 0;

	for (uint32_t cascade = 0; cascade < SHADOW_CASCADE_COUNT; cascade++)
	{
		if (!(cascadeMask & (1u << cascade)))
			continue;

		vk::ImageSubresourceRange layer = allLayers;
		layer.baseArrayLayer = cascade;
		layer.layerCount = 1;

		toAttachment[barrierCount] = vk::ImageMemoryBarrier2{
				.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
				.srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
				.dstStageMask = vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
				.dstAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentRead | vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
				.oldLayout = vk::ImageLayout::eUndefined,
				.newLayout = vk::ImageLayout::eDepthAttachmentOptimal,
				.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
				.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
				.image = shadowMap.getImage(),
				.subresourceRange = layer,
		};
		toSampled[barrierCount] = vk::ImageMemoryBarrier2{
				.srcStageMask = vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
				.srcAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
				.dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
				.dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
				.oldLayout = vk::ImageLayout::eDepthAttachmentOptimal,
				.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
				.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
				.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
				.image = shadowMap.getImage(),
				.subresourceRange = layer,
		};
		barrierCount++;
	}

	commandBuffer.pipelineBarrier2(vk::DependencyInfo{
			.imageMemoryBarrierCount = barrierCount,
			.pImageMemoryBarriers = toAttachment.data(),
	});

	const vk::Extent2D extent = shadowMap.getExtent();
	const vk::Viewport viewport{
			.x = 0.0f,
			.y = 0.0f,
			.width = static_cast<float>(extent.width),
			.height = static_cast<float>(extent.height),
			.minDepth = 0.0f,
			.maxDepth = 1.0f,
	};
	const vk::Rect2D scissor{.offset = {0, 0}, .extent = extent};
	std::array<vk::Buffer, 2> chunkVertexBuffers{*vertexBuffer, *instanceBuffer};
	std::array<vk::DeviceSize, 2> chunkVertexOffsets{0, 0};

	for (uint32_t cascade = 0; cascade < SHADOW_CASCADE_COUNT; cascade++)
	{
		if (!(cascadeMask & (1u << cascade)))
			continue;

		vk::RenderingAttachmentInfo depthAttachment{
				.imageView = shadowMap.getLayerView(cascade),
				.imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
				.loadOp = vk::AttachmentLoadOp::eClear,
				.storeOp = vk::AttachmentStoreOp::eStore,
				.clearValue = vk::ClearDepthStencilValue(1.0f, 0),
		};

		vk::RenderingInfo renderingInfo{
				.renderArea = scissor,
				.layerCount = 1,
				.colorAttachmentCount = 0,
				.pDepthAttachment = &depthAttachment,
		};

		commandBuffer.beginRendering(renderingInfo);
		commandBuffer.setViewport(0, viewport);
		commandBuffer.setScissor(0, scissor);
		commandBuffer.setPrimitiveTopology(vk::PrimitiveTopology::eTriangleList);
		commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, mainPipeline.getShadowPipeline());
		commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, mainPipeline.getPipelineLayout(), 0, *mainPipeline.getDescriptorSet(), mainPipeline.getGpuUbo().getDynamicOffset(frameIndex));

		PushConstants pushConstants{.model = cascades.cascades[cascade].viewProjection};

		commandBuffer.pushConstants<PushConstants>(mainPipeline.getPipelineLayout(), vk::ShaderStageFlagBits::eVertex, 0, pushConstants);
		commandBuffer.bindVertexBuffers(0, chunkVertexBuffers, chunkVertexOffsets);
		commandBuffer.bindIndexBuffer(*indexBuffer, 0, vk::IndexTypeValue<ChunkIndex>::value);
		commandBuffer.drawIndexedIndirectCount(
				*indirectBuffer,
				DRAW_COMMAND_SIZE * passDrawBase(frameIndex, SHADOW_PASS_BASE + cascade),
				*drawCountBuffer,
				sizeof(uint32_t) * passCountIndex(frameIndex, SHADOW_PASS_BASE + cascade),
				SHADOW_MAX_DRAW_COUNT,
				sizeof(vk::DrawIndexedIndirectCommand));
		commandBuffer.endRendering();
	}

	commandBuffer.pipelineBarrier2(vk::DependencyInfo{
			.imageMemoryBarrierCount = barrierCount,
			.pImageMemoryBarriers = toSampled.data(),
	});
}

UniformBufferObject Renderer::buildUniforms(const SkyState &sky, const ShadowCascades &cascades, float deltaSeconds)
{
	const float aspectRatio = static_cast<float>(gpuSwapchain.getExtent().width) / static_cast<float>(gpuSwapchain.getExtent().height);
	const glm::mat4 view = camera.viewMatrix();
	glm::mat4 projection = camera.projectionMatrix(aspectRatio);
	projection[1][1] *= -1;

	UniformBufferObject ubo{};

	ubo.view = view;
	ubo.projection = projection;
	ubo.skyMatrix = glm::inverse(projection * glm::mat4(glm::mat3(view)));

	for (uint32_t i = 0; i < SHADOW_CASCADE_COUNT; i++)
	{
		ubo.shadowMatrices[i] = cascades.cascades[i].viewProjection;
		ubo.cascadeSplits[i] = cascades.cascades[i].splitFar;
		ubo.cascadeTexelSizes[i] = cascades.cascades[i].texelSize;
	}

	ubo.cameraPosition = camera.position;
	ubo.deltaTime = deltaSeconds * 1000.0f;
	ubo.cameraForward = camera.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
	ubo.shadowDistance = SHADOW_DISTANCE;
	ubo.fogColor = sky.horizonColor;
	ubo.fogStart = FOG_START;
	ubo.zenithColor = sky.zenithColor;
	ubo.fogEnd = FOG_END;
	ubo.lightDirection = cascades.lightDirection;
	ubo.detailFadeStart = DETAIL_FADE_START;
	ubo.lightColor = sky.lightColor;
	ubo.detailFadeEnd = DETAIL_FADE_END;
	ubo.skyAmbient = sky.skyAmbient;
	ubo.starVisibility = sky.starVisibility;
	ubo.groundAmbient = sky.groundAmbient;
	ubo.starRotation = sky.starRotation;
	ubo.sunDirection = sky.sunDirection;
	ubo.shadowsEnabled = shadowsEnabled ? 1.0f : 0.0f;
	ubo.moonDirection = sky.moonDirection;
	ubo.cutoutTextureMask = cutoutTextureMask();
	ubo.sunColor = sky.sunColor;
	ubo.time = std::fmod(std::chrono::duration<float>(std::chrono::steady_clock::now() - startTime).count(), ANIMATION_TIME_WRAP);
	ubo.underwater = underwater ? 1.0f : 0.0f;

	const glm::dvec2 cloudGrid = (glm::dvec2(camera.position.x, camera.position.z) - cloudOffset) / CLOUD_CELL_SIZE;
	const glm::dvec2 cloudCell = glm::floor(cloudGrid);

	ubo.cloudCoverage = cloudCoverage;
	ubo.cloudBottom = cloudAltitude * VOXEL_SIZE;
	ubo.cloudTop = (cloudAltitude + CLOUD_THICKNESS_VOXELS) * VOXEL_SIZE;
	ubo.cloudCameraCell = glm::vec2(glm::mod(cloudCell, CLOUD_PERIOD));
	ubo.cloudCameraFraction = glm::min(glm::vec2(cloudGrid - cloudCell), glm::vec2(std::nextafter(1.0f, 0.0f)));
	ubo.cloudLightDirection = glm::normalize(sky.lightDirection);
	ubo.cloudsEnabled = cloudsEnabled ? 1.0f : 0.0f;
	ubo.cloudShadowStrength = cloudsEnabled && cloudShadowsEnabled ? glm::smoothstep(CLOUD_SHADOW_FADE_LOW, CLOUD_SHADOW_FADE_HIGH, sky.lightDirection.y) : 0.0f;

	if (underwater)
	{
		const float brightness = std::max(glm::dot(sky.horizonColor, glm::vec3(0.3f, 0.6f, 0.1f)), UNDERWATER_FOG_MIN_BRIGHTNESS);

		ubo.fogColor = UNDERWATER_FOG_COLOR * brightness;
		ubo.fogStart = UNDERWATER_FOG_START;
		ubo.fogEnd = UNDERWATER_FOG_END;
	}

	return ubo;
}

void Renderer::advanceClouds(float deltaSeconds)
{
	const glm::dvec2 step = glm::normalize(CLOUD_WIND_DIRECTION) * static_cast<double>(cloudWindSpeed * VOXEL_SIZE * deltaSeconds);

	cloudOffset = glm::mod(cloudOffset + step, CLOUD_PERIOD * CLOUD_CELL_SIZE);
}

void Renderer::render()
{
	static bool first[MAX_FRAMES_IN_FLIGHT] = {true, true};
	const auto start = std::chrono::steady_clock::now();
	const float frameMs = lastRenderStart ? std::chrono::duration<float, std::milli>(start - *lastRenderStart).count() : 0.0f;
	lastRenderStart = start;

	gpuSynchronization[frameIndex].waitDrawFence();

	for (auto &allocation : pendingFrees[frameIndex])
		freeQueue.push(std::move(allocation));

	pendingFrees[frameIndex].clear();

	std::array<uint64_t, 2> timestamps{};

	if (!first[frameIndex])
	{
		auto queryPoolResult = (*gpuContext.getDevice()).getQueryPoolResults(*queryPool, frameIndex * 2, 2, sizeof(timestamps), timestamps.data(), sizeof(uint64_t), vk::QueryResultFlagBits::e64);

		if (queryPoolResult == vk::Result::eSuccess)
		{
			gpuMs =
					(timestamps[1] - timestamps[0]) *
					gpuContext.getPhysicalDevice().getProperties().limits.timestampPeriod /
					1'000'000.0;
		}
	}

	uint32_t imageIndex = gpuSwapchain.acquireNextImage(frameIndex);
	const auto workStart = std::chrono::steady_clock::now();
	auto &commandBuffer = commandBuffers[frameIndex];

	commandBuffer.reset();

	auto &entities = scene.getEntities();

	commandBuffer.begin({});

	commandBuffer.resetQueryPool(*queryPool, frameIndex * 2, 2);
	commandBuffer.writeTimestamp(vk::PipelineStageFlagBits::eTopOfPipe, *queryPool, frameIndex * 2);

	applyMeshMessages();
	updateFades();

	const auto frameTime = std::chrono::steady_clock::now();
	const float deltaSeconds = std::min(std::chrono::duration<float>(frameTime - lastFrameTime).count(), MAX_DAY_STEP_SECONDS);
	lastFrameTime = frameTime;
	dayCycle.advance(deltaSeconds);
	advanceClouds(deltaSeconds);

	const float aspectRatio = static_cast<float>(gpuSwapchain.getExtent().width) / static_cast<float>(gpuSwapchain.getExtent().height);
	const SkyState sky = skyStateAt(dayCycle.getTimeOfDay());
	const ShadowCascades cascades = computeShadowCascades(camera, aspectRatio, sky.lightDirection);
	uint32_t cascadeMask = 0;
	renderedCascades.lightDirection = cascades.lightDirection;

	if (shadowsEnabled)
	{
		cascadeMask = shadowSchedule.next(cascades.lightDirection);

		for (uint32_t cascade = 0; cascade < SHADOW_CASCADE_COUNT; cascade++)
		{
			if (cascadeMask & (1u << cascade))
				renderedCascades.cascades[cascade] = cascades.cascades[cascade];
		}
	}
	else
	{
		shadowSchedule.invalidate();
	}

	const UniformBufferObject uniforms = buildUniforms(sky, renderedCascades, deltaSeconds);

	recordCulling(commandBuffer, renderedCascades, cascadeMask);
	recordShadows(commandBuffer, renderedCascades, cascadeMask);

	transitionImageLayout(
			commandBuffer,
			gpuSwapchain.getImages()[imageIndex],
			vk::ImageLayout::eUndefined,
			vk::ImageLayout::eColorAttachmentOptimal,
			{},
			vk::AccessFlagBits2::eColorAttachmentWrite,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::ImageAspectFlagBits::eColor);

	transitionImageLayout(
			commandBuffer,
			*gpuSwapchain.getColorImage(),
			vk::ImageLayout::eUndefined,
			vk::ImageLayout::eColorAttachmentOptimal,
			vk::AccessFlagBits2::eColorAttachmentWrite,
			vk::AccessFlagBits2::eColorAttachmentWrite,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::ImageAspectFlagBits::eColor);

	transitionImageLayout(
			commandBuffer,
			*gpuSwapchain.getDepthImage(),
			vk::ImageLayout::eUndefined,
			vk::ImageLayout::eDepthAttachmentOptimal,
			vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
			vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
			vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
			vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
			vk::ImageAspectFlagBits::eDepth);

	vk::ClearValue clearColor = vk::ClearColorValue(uniforms.fogColor.r, uniforms.fogColor.g, uniforms.fogColor.b, 1.0f);
	vk::ClearValue clearDepth = vk::ClearDepthStencilValue(0.0f, 0);

	vk::RenderingAttachmentInfo attachmentInfo = {
			.imageView = gpuSwapchain.getColorImageView(),
			.imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
			.resolveMode = vk::ResolveModeFlagBits::eAverage,
			.resolveImageView = gpuSwapchain.getImageViews()[imageIndex],
			.resolveImageLayout = vk::ImageLayout::eColorAttachmentOptimal,
			.loadOp = vk::AttachmentLoadOp::eClear,
			.storeOp = vk::AttachmentStoreOp::eStore,
			.clearValue = clearColor,
	};

	vk::RenderingAttachmentInfo depthAttachmentInfo = {
			.imageView = gpuSwapchain.getDepthImageView(),
			.imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
			.loadOp = vk::AttachmentLoadOp::eClear,
			.storeOp = vk::AttachmentStoreOp::eDontCare,
			.clearValue = clearDepth,
	};

	vk::RenderingInfo renderingInfo = {
			.renderArea = {.offset = {0, 0}, .extent = gpuSwapchain.getExtent()},
			.layerCount = 1,
			.colorAttachmentCount = 1,
			.pColorAttachments = &attachmentInfo,
			.pDepthAttachment = &depthAttachmentInfo,
	};

	commandBuffer.beginRendering(renderingInfo);

	vk::Viewport viewport{
			0.0f,
			0.0f,
			static_cast<float>(gpuSwapchain.getExtent().width),
			static_cast<float>(gpuSwapchain.getExtent().height),
			0.0f,
			1.0f,
	};
	vk::Rect2D scissor{vk::Offset2D{0, 0}, gpuSwapchain.getExtent()};

	commandBuffer.setViewport(0, viewport);
	commandBuffer.setScissor(0, scissor);
	commandBuffer.setPrimitiveTopology(vk::PrimitiveTopology::eTriangleList);

	commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, mainPipeline.getSkyPipeline());
	commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, mainPipeline.getPipelineLayout(), 0, *mainPipeline.getDescriptorSet(), mainPipeline.getGpuUbo().getDynamicOffset(frameIndex));
	commandBuffer.draw(3, 1, 0, 0);

	commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, mainPipeline.getEntityPipeline());

	for (auto &entity : entities)
	{
		if (!entity->isActive())
			continue;

		auto meshComponent = entity->getComponent<MeshComponent>();
		auto transformComponent = entity->getComponent<TransformComponent>();

		if (!meshComponent || !transformComponent)
			continue;

		auto &mesh = meshComponent->getMesh();

		if (mesh.isEmpty())
			continue;

		auto &indices = mesh.getIndices();

		vk::DeviceSize vertexOffset = 0;
		commandBuffer.bindVertexBuffers(0, *mesh.getVertexBuffer(), vertexOffset);
		commandBuffer.bindIndexBuffer(*mesh.getIndexBuffer(), 0, vk::IndexTypeValue<uint32_t>::value);
		PushConstants pushConstants;

		pushConstants.model = transformComponent->getTransformMatrix();

		commandBuffer.pushConstants<PushConstants>(mainPipeline.getPipelineLayout(), vk::ShaderStageFlagBits::eVertex, 0, pushConstants);
		commandBuffer.drawIndexed(static_cast<uint32_t>(indices.size()), 1, 0, 0, 0);
	}

	commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, mainPipeline.getPipeline());
	std::array<vk::Buffer, 2> chunkVertexBuffers{*vertexBuffer, *instanceBuffer};
	std::array<vk::DeviceSize, 2> chunkVertexOffsets{0, 0};
	commandBuffer.bindVertexBuffers(0, chunkVertexBuffers, chunkVertexOffsets);
	commandBuffer.bindIndexBuffer(*indexBuffer, 0, vk::IndexTypeValue<ChunkIndex>::value);
	commandBuffer.drawIndexedIndirectCount(
			*indirectBuffer,
			DRAW_COMMAND_SIZE * passDrawBase(frameIndex, CAMERA_PASS),
			*drawCountBuffer,
			sizeof(uint32_t) * passCountIndex(frameIndex, CAMERA_PASS),
			MAX_DRAW_COUNT,
			sizeof(vk::DrawIndexedIndirectCommand));

	commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, mainPipeline.getWaterPipeline());
	commandBuffer.drawIndexedIndirectCount(
			*indirectBuffer,
			DRAW_COMMAND_SIZE * passDrawBase(frameIndex, WATER_PASS),
			*drawCountBuffer,
			sizeof(uint32_t) * passCountIndex(frameIndex, WATER_PASS),
			WATER_MAX_DRAW_COUNT,
			sizeof(vk::DrawIndexedIndirectCommand));

	commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, mainPipeline.getIcePipeline());
	commandBuffer.drawIndexedIndirectCount(
			*indirectBuffer,
			DRAW_COMMAND_SIZE * passDrawBase(frameIndex, ICE_PASS),
			*drawCountBuffer,
			sizeof(uint32_t) * passCountIndex(frameIndex, ICE_PASS),
			ICE_MAX_DRAW_COUNT,
			sizeof(vk::DrawIndexedIndirectCommand));

	if (cloudsEnabled && !underwater)
	{
		commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, mainPipeline.getCloudPipeline());
		commandBuffer.draw(3, 1, 0, 0);
	}

	// GUI

	gui.beginFrame();

	drawGUI();

	{
		std::lock_guard lock(gpuContext.getQueueMutex());
		gui.endFrame(commandBuffer);
	}

	// end GUI

	commandBuffer.endRendering();

	transitionImageLayout(
			commandBuffer,
			gpuSwapchain.getImages()[imageIndex],
			vk::ImageLayout::eColorAttachmentOptimal,
			vk::ImageLayout::ePresentSrcKHR,
			vk::AccessFlagBits2::eColorAttachmentWrite,
			{},
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::PipelineStageFlagBits2::eBottomOfPipe,
			vk::ImageAspectFlagBits::eColor);

	commandBuffer.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe, *queryPool, frameIndex * 2 + 1);

	commandBuffer.end();


	mainPipeline.getGpuUbo().updateUniformBuffer(uniforms, frameIndex);

	vk::PipelineStageFlags waitDestinationStageMask(vk::PipelineStageFlagBits::eColorAttachmentOutput);
	const vk::SubmitInfo submitInfo{
			.waitSemaphoreCount = 1,
			.pWaitSemaphores = &*gpuSynchronization[frameIndex].getPresentCompleteSemaphore(),
			.pWaitDstStageMask = &waitDestinationStageMask,
			.commandBufferCount = 1,
			.pCommandBuffers = &*commandBuffer,
			.signalSemaphoreCount = 1,
			.pSignalSemaphores = &*gpuSwapchain.getRenderFinishedSemaphore(imageIndex),
	};

	const vk::PresentInfoKHR presentInfoKHR{
			.waitSemaphoreCount = 1,
			.pWaitSemaphores = &*gpuSwapchain.getRenderFinishedSemaphore(imageIndex),
			.swapchainCount = 1,
			.pSwapchains = &*gpuSwapchain.getSwapchain(),
			.pImageIndices = &imageIndex,
	};

	vk::Result result;
	{
		gpuSynchronization[frameIndex].resetDrawFence();
		std::lock_guard lock(gpuContext.getQueueMutex());
		gpuContext.getQueue().submit(submitInfo, *gpuSynchronization[frameIndex].getDrawFence());

		auto &frees = pendingFrees[frameIndex];
		frees.insert(frees.end(), std::make_move_iterator(unsubmittedFrees.begin()), std::make_move_iterator(unsubmittedFrees.end()));
		unsubmittedFrees.clear();

		result = gpuContext.getQueue().presentKHR(presentInfoKHR);
	}

	if (result == vk::Result::eSuboptimalKHR || result == vk::Result::eErrorOutOfDateKHR || window.framebufferResized)
	{
		window.framebufferResized = false;

		gpuSwapchain.recreateSwapchain();
	}
	else
	{
		assert(result == vk::Result::eSuccess);
	}

	first[frameIndex] = false;
	frameIndex = (frameIndex + 1) % MAX_FRAMES_IN_FLIGHT;

	const auto end = std::chrono::steady_clock::now();

	cpuMs = std::chrono::duration<double, std::milli>(end - workStart).count();

	if (frameMs > 0.0f)
	{
		lastFrameSample = FrameSample{
				.time = std::chrono::duration<double>(start - startTime).count(),
				.frameMs = frameMs,
				.cpuMs = static_cast<float>(cpuMs),
				.gpuMs = static_cast<float>(gpuMs),
		};
		frameHistory.push(lastFrameSample);
	}
}

void Renderer::waitIdle()
{
	gpuContext.waitIdle();
}

void Renderer::drawGUI()
{
	ImGui::Begin("Stats", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
	ImGui::Text("CPU work: %.2fms", cpuMs);
	ImGui::Text("GPU frame: %.2fms", gpuMs);
	drawFrameTimeGraph();
	ImGui::Text("Chunks loaded: %zu", chunkMeshesAllocations.size());
	ImGui::Text("Mesh queue size: %u", meshQueueSize);
	ImGui::Text("Triangles: %u", totalIndices / 3);
	ImGui::Text("Biome: %s", biomeName(biomeOf(viewerClimate)));
	ImGui::Text("Temperature: %.2f  Humidity: %.2f  Jungle: %.2f  Desert: %.2f  Cold: %.2f", viewerClimate.temperature, viewerClimate.humidity, viewerClimate.jungleWeight, viewerClimate.desertWeight, viewerClimate.coldWeight);

	constexpr double MIB = 1024.0 * 1024.0;
	ImGui::Text("Vertex memory: %.1f / %.0f MiB, %.0f%% (largest free %.1f MiB)", meshMemoryStats.vertexUsed / MIB, VERTEX_BUFFER_SIZE / MIB, 100.0 * meshMemoryStats.vertexUsed / VERTEX_BUFFER_SIZE, meshMemoryStats.vertexLargestFree / MIB);
	ImGui::Text("Index memory: %.1f / %.0f MiB, %.0f%% (largest free %.1f MiB)", meshMemoryStats.indexUsed / MIB, INDEX_BUFFER_SIZE / MIB, 100.0 * meshMemoryStats.indexUsed / INDEX_BUFFER_SIZE, meshMemoryStats.indexLargestFree / MIB);
	ImGui::End();

	drawTimeGUI();
}

void Renderer::drawFrameTimeGraph()
{
	const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime).count();

	if (now - frameSnapshotTime >= FRAME_GRAPH_REFRESH_SECONDS)
	{
		frameSnapshot = frameHistory.snapshot(FRAME_GRAPH_BUCKETS);
		frameSnapshotTime = now;
	}

	const FrameSummary &frame = frameSnapshot.frame;
	const FrameSummary &cpu = frameSnapshot.cpu;
	const FrameSummary &gpu = frameSnapshot.gpu;
	const float scale = std::max(frame.worstMs, FRAME_GRAPH_MIN_SCALE_MS);
	const ImVec2 size(FRAME_GRAPH_WIDTH, FRAME_GRAPH_HEIGHT);

	ImGui::Text("Last %.0f s: frame median %.2f ms, worst %.2f ms (%.0f fps)", FRAME_HISTORY_SECONDS, frame.medianMs, frame.worstMs, frame.medianMs > 0.0f ? 1000.0f / frame.medianMs : 0.0f);
	ImGui::Text("CPU work median %.2f ms, worst %.2f ms; GPU median %.2f ms, worst %.2f ms", cpu.medianMs, cpu.worstMs, gpu.medianMs, gpu.worstMs);
	ImGui::PlotLines("Frame", frameSnapshot.frameMax.data(), static_cast<int>(frameSnapshot.frameMax.size()), 0, nullptr, 0.0f, scale, size);
	ImGui::PlotLines("GPU", frameSnapshot.gpuMax.data(), static_cast<int>(frameSnapshot.gpuMax.size()), 0, nullptr, 0.0f, scale, size);
}

void Renderer::drawTimeGUI()
{
	ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - TIME_WINDOW_MARGIN, TIME_WINDOW_MARGIN), ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
	ImGui::Begin("Time", nullptr, ImGuiWindowFlags_AlwaysAutoResize);

	float hours = dayCycle.getTimeOfDay() * 24.0f;

	if (ImGui::SliderFloat("Time of day", &hours, 0.0f, 24.0f, "%.2f h"))
		dayCycle.setTimeOfDay(hours / 24.0f);

	float minutes = dayCycle.getDayLength() / 60.0f;

	if (ImGui::SliderFloat("Day length", &minutes, MIN_DAY_LENGTH_SECONDS / 60.0f, MAX_DAY_LENGTH_SECONDS / 60.0f, "%.1f min", ImGuiSliderFlags_Logarithmic))
		dayCycle.setDayLength(minutes * 60.0f);

	bool paused = dayCycle.isPaused();

	if (ImGui::Checkbox("Pause", &paused))
		dayCycle.setPaused(paused);

	ImGui::Checkbox("Shadows", &shadowsEnabled);
	drawCloudGUI();
	ImGui::End();
}

void Renderer::drawCloudGUI()
{
	ImGui::SeparatorText("Clouds");
	ImGui::Checkbox("Enable clouds", &cloudsEnabled);
	ImGui::SliderFloat("Coverage", &cloudCoverage, 0.0f, 1.0f, "%.2f");
	ImGui::SliderFloat("Altitude", &cloudAltitude, CLOUD_MIN_ALTITUDE_VOXELS, CLOUD_MAX_ALTITUDE_VOXELS, "%.0f voxels");
	ImGui::SliderFloat("Wind speed", &cloudWindSpeed, 0.0f, CLOUD_MAX_WIND_SPEED, "%.1f voxels/s");
	ImGui::Checkbox("Cloud shadows", &cloudShadowsEnabled);
}
