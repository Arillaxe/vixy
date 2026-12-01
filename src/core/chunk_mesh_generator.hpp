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

constexpr int PADDED_CHUNK_SIZE = CHUNK_SIZE + 2;

using PaddedGrid = std::array<uint32_t, PADDED_CHUNK_SIZE * PADDED_CHUNK_SIZE>;

constexpr int paddedIndex(int x, int y)
{
  return (x + 1) * PADDED_CHUNK_SIZE + (y + 1);
}

struct ChunkBorders
{
  std::array<BorderFace, CHUNK_FACE_COUNT> faces{};
  std::array<BorderFace, CHUNK_FACE_COUNT> filled{};
  std::array<BorderFace, CHUNK_FACE_COUNT> ice{};
  BorderFace liquidAbove{};
  bool lowerWater = true;
  PaddedGrid occluders{};

  void setOccluder(int x, int y, int z) { occluders[paddedIndex(x, y)] |= 1u << (z + 1); }
  bool isOccluder(int x, int y, int z) const { return (occluders[paddedIndex(x, y)] >> (z + 1)) & 1u; }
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
  PaddedGrid occluders{};
  std::array<uint16_t, CHUNK_SIZE * CHUNK_SIZE> liquidAbove{};
  bool lowerWater = false;

  void buildLiquidAbove(Chunk &chunk, const ChunkBorders &borders);
  bool isLoweredWater(Axis axis, bool positive, int slice, int row, int bit) const;
  BinaryGrids getBinaryGrids(Chunk &chunk, uint32_t material);
  BinaryGrids getFilledGrids(Chunk &chunk);
  void buildOccluders(Chunk &chunk, const ChunkBorders &borders);
  uint32_t aoKey(Axis axis, bool positive, int slice, int row, int bit) const;
  uint32_t quadAoKey(bool openAo, uint32_t material, Axis axis, bool positive, int slice, int row, int bit) const;
  void applyBorders(BinaryGrids &grids, const std::array<BorderFace, CHUNK_FACE_COUNT> &faces);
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
      uint32_t aoKey,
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
      uint32_t material,
      bool openAo = false);

public:
  ChunkMeshGenerator() = default;
  explicit ChunkMeshGenerator(World &w);

  ChunkBorders getWorldBorders(const Chunk &chunk);
  ChunkMesh getChunkMesh(Chunk &chunk);
  ChunkMesh getChunkMesh(Chunk &chunk, const ChunkBorders &borders, const Heightmap *smoothHeights = nullptr);
};

#endif // CHUNK_MESH_GENERATOR_HPP
