#ifndef MESH_ALLOCATOR_HPP
#define MESH_ALLOCATOR_HPP

#include <array>
#include <cstdint>
#include <optional>
#include <variant>
#include <core/arena_allocator.hpp>
#include <core/chunk_mesh.hpp>
#include <renderer/vertex.hpp>
#include <renderer/gpu/gpu_resource.hpp>

constexpr uint32_t VERTEX_BUFFER_SIZE = 320 * 1024 * 1024;
constexpr uint32_t INDEX_BUFFER_SIZE = 112 * 1024 * 1024;
constexpr uint32_t STAGING_BUFFER_SIZE = 16 * 1024 * 1024;

struct MeshAllocation
{
  ChunkMeshKey key;
  uint32_t vertexOffset;
  uint32_t vertexCount;
  uint32_t indexOffset;
  uint32_t indexCount;
  std::array<uint32_t, CHUNK_FACE_COUNT> faceIndexCounts;
  uint32_t waterIndexCount;
  uint32_t iceIndexCount;
  float minY;
  float maxY;
};

// Messages from the chunk thread to the renderer. Loads and unloads share one
// queue so the renderer applies them in the order they were sent (#4).
struct ChunkMeshLoad
{
  MeshAllocation allocation;
  bool fade = false;
  std::array<uint32_t, 3> biomeCorners{};
};

struct ChunkMeshUnload
{
  ChunkMeshKey key;
  bool fade = false;
};

using ChunkMeshMessage = std::variant<ChunkMeshLoad, ChunkMeshUnload>;

struct MeshMemoryStats
{
  uint32_t vertexUsed = 0;
  uint32_t vertexLargestFree = 0;
  uint32_t indexUsed = 0;
  uint32_t indexLargestFree = 0;
};

class MeshAllocator
{
private:
  GpuContext &gpuContext;
  vk::raii::Buffer &vertexBuffer;
  vk::raii::Buffer &indexBuffer;
  ArenaAllocator vertexAllocator;
  ArenaAllocator indexAllocator;
  vk::raii::Buffer stagingBuffer;
  vk::raii::DeviceMemory stagingMemory;
  uint8_t *stagingData;
  uint32_t stagingOffset = 0;
  vk::raii::CommandPool commandPool;
  vk::raii::CommandBuffer commandBuffer;
  vk::raii::Fence fence;
  bool recording = false;
  bool inFlight = false;

  vk::raii::CommandPool createCommandPool();
  vk::raii::CommandBuffer createCommandBuffer();
  uint8_t *stage(uint32_t size, vk::raii::Buffer &dstBuffer, uint32_t dstOffset);

public:
  MeshAllocator(GpuResource &resource, vk::raii::Buffer &vertexBuffer, vk::raii::Buffer &indexBuffer);
  ~MeshAllocator();
  MeshAllocator(const MeshAllocator &) = delete;
  MeshAllocator &operator=(const MeshAllocator &) = delete;

  std::optional<MeshAllocation> allocate(const ChunkMesh &mesh);
  void free(MeshAllocation &allocation);
  bool needsFlush(size_t vertexCount, size_t indexCount) const;
  void flush();
  MeshMemoryStats getStats() const;
};

#endif // MESH_ALLOCATOR_HPP
