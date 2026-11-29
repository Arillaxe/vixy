#ifndef CHUNK_MESH_HPP
#define CHUNK_MESH_HPP

#include <renderer/vertex.hpp>
#include <core/chunk.hpp>

constexpr uint32_t CHUNK_FACE_COUNT = 6;

using ChunkMeshKey = glm::ivec4;

inline ChunkMeshKey makeChunkMeshKey(const glm::ivec3 &pos, int level)
{
  return {pos, level};
}

struct ChunkMesh
{
  std::vector<ChunkVertex> vertices;
  std::vector<uint32_t> indices;
  std::array<uint32_t, CHUNK_FACE_COUNT> faceIndexCounts{};
};

#endif // CHUNK_MESH_HPP
