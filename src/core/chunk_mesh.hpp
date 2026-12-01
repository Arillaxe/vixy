#ifndef CHUNK_MESH_HPP
#define CHUNK_MESH_HPP

#include <renderer/vertex.hpp>
#include <core/chunk.hpp>

constexpr uint32_t CHUNK_FACE_COUNT = 6;

using ChunkIndex = uint16_t;

constexpr size_t MAX_CHUNK_MESH_VERTICES = size_t{1} << (8 * sizeof(ChunkIndex));

using ChunkMeshKey = glm::ivec4;

inline ChunkMeshKey makeChunkMeshKey(const glm::ivec3 &pos, int level)
{
  return {pos, level};
}

constexpr uint32_t voxelAo(bool side1, bool side2, bool corner)
{
  return side1 && side2 ? 0 : ChunkVertex::AO_OPEN - (static_cast<uint32_t>(side1) + static_cast<uint32_t>(side2) + static_cast<uint32_t>(corner));
}

constexpr uint32_t aoKeyShift(bool rowPositive, bool bitPositive)
{
  return (rowPositive ? 4u : 0u) + (bitPositive ? 2u : 0u);
}

constexpr uint32_t packAoKeyCorner(uint32_t ao, bool rowPositive, bool bitPositive)
{
  return ao << aoKeyShift(rowPositive, bitPositive);
}

constexpr uint32_t aoKeyCorner(uint32_t key, bool rowPositive, bool bitPositive)
{
  return (key >> aoKeyShift(rowPositive, bitPositive)) & ChunkVertex::AO_MASK;
}

constexpr uint32_t OPEN_AO_KEY = 0xff;
constexpr uint32_t LOWERED_WATER_KEY = 1u << 8;

constexpr bool flipsQuadDiagonal(uint32_t ao0, uint32_t ao1, uint32_t ao2, uint32_t ao3)
{
  return ao0 + ao3 > ao1 + ao2;
}

struct ChunkMesh
{
  std::vector<ChunkVertex> vertices;
  std::vector<uint32_t> indices;
  std::array<uint32_t, CHUNK_FACE_COUNT> faceIndexCounts{};
  uint32_t waterIndexCount = 0;
  uint32_t iceIndexCount = 0;
  float minY = 0.0f;
  float maxY = 0.0f;
};

#endif // CHUNK_MESH_HPP
