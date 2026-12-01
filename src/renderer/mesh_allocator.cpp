#include <renderer/mesh_allocator.hpp>
#include <stdexcept>
#include <cassert>

namespace
{
  constexpr uint32_t STAGING_ALIGNMENT = 16;

  uint32_t alignUp(uint32_t value)
  {
    return (value + STAGING_ALIGNMENT - 1) & ~(STAGING_ALIGNMENT - 1);
  }
} // namespace

MeshAllocator::MeshAllocator(GpuResource &resource, vk::raii::Buffer &vBuffer, vk::raii::Buffer &iBuffer)
    : gpuContext(resource.getContext()),
      vertexBuffer(vBuffer),
      indexBuffer(iBuffer),
      vertexAllocator(VERTEX_BUFFER_SIZE),
      indexAllocator(INDEX_BUFFER_SIZE),
      stagingBuffer(resource.createBuffer(STAGING_BUFFER_SIZE, vk::BufferUsageFlagBits::eTransferSrc)),
      stagingMemory(resource.getBufferMemory(stagingBuffer, vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent)),
      stagingData(static_cast<uint8_t *>(stagingMemory.mapMemory(0, STAGING_BUFFER_SIZE))),
      commandPool(createCommandPool()),
      commandBuffer(createCommandBuffer()),
      fence(gpuContext.getDevice(), vk::FenceCreateInfo{}) {}

MeshAllocator::~MeshAllocator()
{
  if (!inFlight)
    return;

  try
  {
    (void)gpuContext.getDevice().waitForFences(*fence, vk::True, UINT64_MAX);
  }
  catch (...)
  {
  }
}

vk::raii::CommandPool MeshAllocator::createCommandPool()
{
  vk::CommandPoolCreateInfo poolInfo{
      .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
      .queueFamilyIndex = gpuContext.getTransferQueueFamilyIndex(),
  };

  return vk::raii::CommandPool(gpuContext.getDevice(), poolInfo);
}

vk::raii::CommandBuffer MeshAllocator::createCommandBuffer()
{
  vk::CommandBufferAllocateInfo allocInfo{
      .commandPool = *commandPool,
      .level = vk::CommandBufferLevel::ePrimary,
      .commandBufferCount = 1,
  };

  return std::move(vk::raii::CommandBuffers(gpuContext.getDevice(), allocInfo).front());
}

uint8_t *MeshAllocator::stage(uint32_t size, vk::raii::Buffer &dstBuffer, uint32_t dstOffset)
{
  if (!recording)
  {
    vk::CommandBufferBeginInfo beginInfo{
        .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit,
    };
    commandBuffer.begin(beginInfo);
    recording = true;
  }

  uint8_t *data = stagingData + stagingOffset;

  vk::BufferCopy copyParams{
      .srcOffset = stagingOffset,
      .dstOffset = dstOffset,
      .size = size,
  };
  commandBuffer.copyBuffer(*stagingBuffer, *dstBuffer, copyParams);

  stagingOffset += alignUp(size);

  return data;
}

void MeshAllocator::flush()
{
  if (!recording)
    return;

  commandBuffer.end();
  recording = false;

  vk::SubmitInfo submitInfo{
      .commandBufferCount = 1,
      .pCommandBuffers = &*commandBuffer,
  };

  {
    std::lock_guard lock(gpuContext.getTransferQueueMutex());
    gpuContext.getTransferQueue().submit(submitInfo, *fence);
  }
  inFlight = true;

  if (gpuContext.getDevice().waitForFences(*fence, vk::True, UINT64_MAX) != vk::Result::eSuccess)
    throw std::runtime_error("Chunk upload fence wait failed");

  inFlight = false;
  gpuContext.getDevice().resetFences(*fence);
  stagingOffset = 0;
}

bool MeshAllocator::needsFlush(size_t vertexCount, size_t indexCount) const
{
  uint32_t stagingSize = alignUp(sizeof(ChunkVertex) * vertexCount) + alignUp(sizeof(ChunkIndex) * indexCount);

  return stagingOffset + stagingSize > STAGING_BUFFER_SIZE;
}

std::optional<MeshAllocation> MeshAllocator::allocate(const ChunkMesh &mesh)
{
  const std::vector<ChunkVertex> &vertices = mesh.vertices;
  const std::vector<uint32_t> &indices = mesh.indices;

  if (vertices.size() > MAX_CHUNK_MESH_VERTICES)
  {
    throw std::runtime_error("Mesh has too many vertices for 16-bit indices");
  }

  uint32_t verticesAllocationSize = sizeof(ChunkVertex) * vertices.size();
  uint32_t indicesAllocationSize = sizeof(ChunkIndex) * indices.size();
  uint32_t stagingSize = alignUp(verticesAllocationSize) + alignUp(indicesAllocationSize);

  if (stagingSize > STAGING_BUFFER_SIZE)
  {
    throw std::runtime_error("Mesh too large for staging buffer");
  }

  uint32_t verticesOffset;

  if (!vertexAllocator.allocate(verticesAllocationSize, verticesOffset))
    return std::nullopt;

  uint32_t indicesOffset;

  if (!indexAllocator.allocate(indicesAllocationSize, indicesOffset))
  {
    vertexAllocator.free(verticesOffset, verticesAllocationSize);
    return std::nullopt;
  }

  if (needsFlush(vertices.size(), indices.size()))
  {
    flush();
  }

  memcpy(stage(verticesAllocationSize, vertexBuffer, verticesOffset), vertices.data(), verticesAllocationSize);

  ChunkIndex *stagedIndices = reinterpret_cast<ChunkIndex *>(stage(indicesAllocationSize, indexBuffer, indicesOffset));

  for (size_t i = 0; i < indices.size(); i++)
  {
    assert(indices[i] < vertices.size());
    stagedIndices[i] = static_cast<ChunkIndex>(indices[i]);
  }

  return MeshAllocation{
      {0, 0, 0, 0},
      verticesOffset,
      static_cast<uint32_t>(vertices.size()),
      indicesOffset,
      static_cast<uint32_t>(indices.size()),
      mesh.faceIndexCounts,
      mesh.waterIndexCount,
      mesh.iceIndexCount,
      mesh.minY,
      mesh.maxY,
  };
}

void MeshAllocator::free(MeshAllocation &allocation)
{
  vertexAllocator.free(allocation.vertexOffset, sizeof(ChunkVertex) * allocation.vertexCount);
  indexAllocator.free(allocation.indexOffset, sizeof(ChunkIndex) * allocation.indexCount);
}

MeshMemoryStats MeshAllocator::getStats() const
{
  return MeshMemoryStats{
      .vertexUsed = vertexAllocator.getUsedBytes(),
      .vertexLargestFree = vertexAllocator.getLargestFreeRange(),
      .indexUsed = indexAllocator.getUsedBytes(),
      .indexLargestFree = indexAllocator.getLargestFreeRange(),
  };
}
