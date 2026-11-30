#ifndef CHUNK_MESH_GENERATOR_HPP
#define CHUNK_MESH_GENERATOR_HPP

#include <core/chunk_mesh.hpp>
#include <core/chunk.hpp>
#include <core/world.hpp>

struct Heightmap;

using BinaryGrid = std::array<std::array<uint32_t, CHUNK_SIZE + 2>, CHUNK_SIZE + 2>;

enum Axis
{
  X,
  Y,
  Z
};

enum AxisDirection
{
  Positive,
  Negative
};

enum ChunkFace : uint32_t
{
  FACE_POS_X = 0,
  FACE_NEG_X = 1,
  FACE_POS_Y = 2,
  FACE_NEG_Y = 3,
  FACE_POS_Z = 4,
  FACE_NEG_Z = 5,
};

using BorderFace = std::array<uint16_t, CHUNK_SIZE>;

struct ChunkBorders
{
  std::array<BorderFace, CHUNK_FACE_COUNT> faces{};
};

struct BinaryGrids
{
  BinaryGrid xy{};
  BinaryGrid xz{};
  BinaryGrid yz{};
};

glm::ivec2 terrainGradient(const Heightmap &heights, int cornerX, int cornerZ);
glm::vec3 smoothTerrainNormal(const Heightmap &heights, int cornerX, int cornerZ);

class ChunkMeshGenerator
{
  World *world = nullptr;

  BinaryGrids getBinaryGrids(Chunk &chunk, uint32_t material);
  void applyBorders(BinaryGrids &grids, const ChunkBorders &borders);
  BinaryGrid getAxisFaces(BinaryGrid &material, BinaryGrid &solid, bool positive);
  BinaryGrid swizzleFaces(BinaryGrid &axisFaces);
  void emitQuad(
      Axis axis,
      AxisDirection axisDirection,
      int slice,
      int row,
      int bit,
      int width,
      int height,
      std::vector<ChunkVertex> &vertices,
      std::vector<uint32_t> &indices,
      uint32_t material,
      const Heightmap *smoothHeights = nullptr);
  void emitSmoothFaces(
      BinaryGrid &swizzledFaces,
      Axis axis,
      AxisDirection axisDirection,
      std::vector<ChunkVertex> &vertices,
      std::vector<uint32_t> &indices,
      uint32_t material,
      const Heightmap &heights,
      int chunkBottom);
  void greedyMeshFaces(
      BinaryGrid &swizzledFaces,
      Axis axis,
      AxisDirection axisDirection,
      std::vector<ChunkVertex> &vertices,
      std::vector<uint32_t> &indices,
      uint32_t material);

public:
  ChunkMeshGenerator() = default;
  explicit ChunkMeshGenerator(World &w);

  ChunkBorders getWorldBorders(const Chunk &chunk);
  ChunkMesh getChunkMesh(Chunk &chunk);
  ChunkMesh getChunkMesh(Chunk &chunk, const ChunkBorders &borders, const Heightmap *smoothHeights = nullptr);
};

#endif // CHUNK_MESH_GENERATOR_HPP
