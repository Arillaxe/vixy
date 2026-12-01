#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/chunk_mesh_generator.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <core/raycast.hpp>
#include <core/water_flow.hpp>
#include <world_fixture.hpp>
#include <optional>

namespace
{
constexpr uint32_t WORLD_SEED = 123456u;
constexpr int SEARCH_RADIUS = 24000;
constexpr int SEARCH_STEP = 64;
constexpr int DEEP_WATER = 4;

struct Spot
{
  int x;
  int z;
};

std::optional<Spot> findColdWater(const ChunkGenerator &generator, bool frozen)
{
  for (int x = -SEARCH_RADIUS; x <= SEARCH_RADIUS; x += SEARCH_STEP)
  {
    for (int z = -SEARCH_RADIUS; z <= SEARCH_RADIUS; z += SEARCH_STEP)
    {
      const double cold = generator.getClimate(x, z).coldWeight;

      if (frozen ? cold < 0.85 : cold > 0.3)
        continue;

      if (generator.getWorldHeight(x, z) < WATER_LEVEL - DEEP_WATER && generator.isIceColumn(x, z) == frozen)
        return Spot{x, z};
    }
  }

  return std::nullopt;
}

struct SteppedChunk
{
  Chunk chunk;
  Heightmap heightmap;
  int chunkX;
  int chunkZ;
};

SteppedChunk generateTopWaterChunk(const ChunkGenerator &generator, int x, int z, int step)
{
  const int size = CHUNK_SIZE * step;
  const int chunkX = floorDiv(x, size);
  const int chunkZ = floorDiv(z, size);
  const Heightmap heightmap = step == 1 ? generator.getHeightmap(chunkX, chunkZ) : generator.getCoarseHeightmap(chunkX, chunkZ, step);
  const int chunkY = floorDiv(waterTopCell(step), CHUNK_SIZE);

  return {generator.generateChunk(chunkX, chunkY, chunkZ, heightmap, step), heightmap, chunkX, chunkZ};
}

Chunk makeChunk(auto &&type)
{
  Chunk chunk;
  chunk.pos = {0, 0, 0};

  for (int x = 0; x < CHUNK_SIZE; ++x)
  {
    for (int y = 0; y < CHUNK_SIZE; ++y)
    {
      for (int z = 0; z < CHUNK_SIZE; ++z)
        chunk.getVoxel(x, y, z).type = static_cast<uint8_t>(type(x, y, z));
    }
  }

  return chunk;
}

uint32_t faceOf(const ChunkVertex &vertex)
{
  return (vertex.data >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK;
}

int xOf(const ChunkVertex &vertex)
{
  return static_cast<int>(vertex.data & 31u);
}

size_t iceStart(const ChunkMesh &mesh)
{
  return mesh.indices.size() - mesh.iceIndexCount;
}

size_t waterStart(const ChunkMesh &mesh)
{
  return iceStart(mesh) - mesh.waterIndexCount;
}

int quadsFacing(const ChunkMesh &mesh, size_t begin, size_t end, uint32_t face)
{
  int quads = 0;

  for (size_t i = begin; i < end; i += 6)
  {
    if (faceOf(mesh.vertices[mesh.indices[i]]) == face)
      ++quads;
  }

  return quads;
}

uint32_t blockAt(World &world, glm::ivec3 voxel)
{
  Voxel *v = world.getVoxel(voxel.x, voxel.y, voxel.z);
  return v ? v->type : static_cast<uint32_t>(BLOCK_AIR);
}

constexpr int SLAB_Y = 8;

Chunk makeFrozenPond()
{
  return makeChunk([](int, int y, int)
                   { return y < SLAB_Y ? BLOCK_WATER : y == SLAB_Y ? BLOCK_ICE
                                                                   : BLOCK_AIR; });
}
}

TEST_CASE("ice is a solid, translucent block that never occludes and uses the ice texture")
{
  CHECK(isSolidBlock(BLOCK_ICE));
  CHECK_FALSE(isOpaqueBlock(BLOCK_ICE));
  CHECK_FALSE(isAoOccluderBlock(BLOCK_ICE));
  CHECK_FALSE(isLeafBlock(BLOCK_ICE));
  CHECK_FALSE(isTerrainBlock(BLOCK_ICE));
  CHECK_FALSE(isCutoutTexture(BLOCK_TEXTURE_ICE));
  CHECK(isAoOccluderBlock(BLOCK_STONE));
  CHECK(isAoOccluderBlock(BLOCK_OAK_LEAVES));

  const BlockFaceTextures &faces = BLOCK_FACE_TEXTURES[BLOCK_ICE];

  CHECK(faces.top == BLOCK_TEXTURE_ICE);
  CHECK(faces.bottom == BLOCK_TEXTURE_ICE);
  CHECK(faces.side == BLOCK_TEXTURE_ICE);
  CHECK(faces.sideBelow == BLOCK_TEXTURE_ICE);
  CHECK(std::string(BLOCK_TEXTURE_PATHS[BLOCK_TEXTURE_ICE]) == "textures/ice.png");
}

TEST_CASE("ice columns are deterministic, need a deep cold and fade out raggedly")
{
  ChunkGenerator generator(WORLD_SEED);
  int ice = 0;
  int coldNoIce = 0;

  for (int x = -6000; x <= 6000; x += 37)
  {
    for (int z = -6000; z <= 6000; z += 41)
    {
      const bool column = generator.isIceColumn(x, z);
      const double cold = generator.getClimate(x, z).coldWeight;

      CHECK(column == generator.isIceColumn(x, z));

      if (cold <= 0.4)
        CHECK_FALSE(column);

      if (cold > 0.8)
        CHECK(column);

      ice += column ? 1 : 0;
      coldNoIce += cold > 0.5 && !column ? 1 : 0;
    }
  }

  MESSAGE("ice columns: ", ice);
  CHECK(ice > 0);
  CHECK(coldNoIce > 0);
}

TEST_CASE("only the top water cell freezes at every step and only in ice columns")
{
  ChunkGenerator generator(WORLD_SEED);
  const std::optional<Spot> spot = findColdWater(generator, true);

  REQUIRE(spot);

  for (int step : {1, 2, 4})
  {
    CAPTURE(step);
    const SteppedChunk generated = generateTopWaterChunk(generator, spot->x, spot->z, step);
    const int iceCell = waterTopCell(step);
    int iceColumns = 0;

    for (int localX = 0; localX < CHUNK_SIZE; ++localX)
    {
      for (int localZ = 0; localZ < CHUNK_SIZE; ++localZ)
      {
        const int height = generated.heightmap.at(localX, localZ);
        const int worldX = generated.chunkX * CHUNK_SIZE * step + step / 2 + localX * step;
        const int worldZ = generated.chunkZ * CHUNK_SIZE * step + step / 2 + localZ * step;
        const bool frozen = height < iceCell && generator.isIceColumn(worldX, worldZ);

        for (int localY = 0; localY < CHUNK_SIZE; ++localY)
        {
          const int worldY = generated.chunk.pos.y * CHUNK_SIZE + localY;
          const uint32_t type = generated.chunk.voxels[localX * CHUNK_SIZE * CHUNK_SIZE + localY * CHUNK_SIZE + localZ].type;

          if (worldY > height && isWaterCell(worldY, step))
            CHECK(type == (frozen && worldY == iceCell ? BLOCK_ICE : BLOCK_WATER));
          else
            CHECK(type != BLOCK_ICE);
        }

        iceColumns += frozen ? 1 : 0;
      }
    }

    CHECK(iceColumns > 0);
  }
}

TEST_CASE("warm water and shallow cold land never freeze")
{
  ChunkGenerator generator(WORLD_SEED);
  const std::optional<Spot> spot = findColdWater(generator, false);

  REQUIRE(spot);

  for (int step : {1, 2, 4})
  {
    CAPTURE(step);
    const SteppedChunk generated = generateTopWaterChunk(generator, spot->x, spot->z, step);
    int water = 0;

    for (const Voxel &voxel : generated.chunk.voxels)
    {
      CHECK(voxel.type != BLOCK_ICE);
      water += voxel.type == BLOCK_WATER ? 1 : 0;
    }

    CHECK(water > 0);
  }
}

TEST_CASE("ice faces go into their own range after water, against air and water")
{
  ChunkMeshGenerator generator;
  Chunk chunk = makeFrozenPond();
  const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});

  uint32_t faceTotal = 0;

  for (uint32_t count : mesh.faceIndexCounts)
    faceTotal += count;

  CHECK(faceTotal == 0);
  CHECK(faceTotal + mesh.waterIndexCount + mesh.iceIndexCount == mesh.indices.size());
  CHECK(mesh.iceIndexCount == 6 * 6);

  const size_t begin = iceStart(mesh);
  const size_t end = mesh.indices.size();

  CHECK(quadsFacing(mesh, begin, end, FACE_POS_Y) == 1);
  CHECK(quadsFacing(mesh, begin, end, FACE_NEG_Y) == 1);

  for (size_t i = begin; i < end; ++i)
  {
    const ChunkVertex &vertex = mesh.vertices[mesh.indices[i]];

    CHECK(ChunkVertex::texture(vertex.textureId) == BLOCK_TEXTURE_ICE);
    CHECK(ChunkVertex::ao(vertex.textureId) == ChunkVertex::AO_OPEN);
  }
}

TEST_CASE("water has no surface under ice and keeps its other faces")
{
  ChunkMeshGenerator generator;
  Chunk chunk = makeFrozenPond();
  const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});
  const size_t begin = waterStart(mesh);
  const size_t end = iceStart(mesh);

  CHECK(mesh.waterIndexCount == 5 * 6);
  CHECK(quadsFacing(mesh, begin, end, FACE_POS_Y) == 0);
  CHECK(quadsFacing(mesh, begin, end, FACE_NEG_Y) == 1);

  Chunk open = makeChunk([](int, int y, int)
                         { return y < SLAB_Y ? BLOCK_WATER : BLOCK_AIR; });
  const ChunkMesh unfrozen = generator.getChunkMesh(open, ChunkBorders{});

  CHECK(unfrozen.iceIndexCount == 0);
  CHECK(unfrozen.waterIndexCount == (2 + 4 * 2) * 6);
}

TEST_CASE("ice to ice faces are culled")
{
  ChunkMeshGenerator generator;
  Chunk chunk = makeChunk([](int x, int y, int z)
                          { return y == SLAB_Y && z == 4 && (x == 4 || x == 5) ? BLOCK_ICE : BLOCK_AIR; });
  const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});

  CHECK(mesh.iceIndexCount == 6 * 6);

  for (size_t i = iceStart(mesh); i < mesh.indices.size(); ++i)
  {
    const ChunkVertex &vertex = mesh.vertices[mesh.indices[i]];
    const uint32_t face = faceOf(vertex);

    if (face == FACE_POS_X || face == FACE_NEG_X)
      CHECK(xOf(vertex) != 5);
  }
}

TEST_CASE("an opaque block next to ice keeps its face and hides the ice face")
{
  ChunkMeshGenerator generator;
  Chunk chunk = makeChunk([](int x, int y, int z)
                          { return y != SLAB_Y || z != 4 ? BLOCK_AIR : x == 4 ? BLOCK_STONE
                                                                : x == 5       ? BLOCK_ICE
                                                                               : BLOCK_AIR; });
  const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});

  CHECK(mesh.faceIndexCounts[FACE_POS_X] == 6);
  CHECK(mesh.iceIndexCount == 5 * 6);
  CHECK(quadsFacing(mesh, iceStart(mesh), mesh.indices.size(), FACE_NEG_X) == 0);
}

TEST_CASE("ice faces are hidden toward ice and opaque blocks in neighbouring chunks")
{
  World world(0);

  setBlock(world, {CHUNK_SIZE - 1, SLAB_Y, 4}, BLOCK_ICE);
  setBlock(world, {CHUNK_SIZE, SLAB_Y, 4}, BLOCK_ICE);
  setBlock(world, {4, SLAB_Y, CHUNK_SIZE - 1}, BLOCK_ICE);
  setBlock(world, {4, SLAB_Y, CHUNK_SIZE}, BLOCK_STONE);
  setBlock(world, {10, SLAB_Y, 10}, BLOCK_ICE);

  Chunk *chunk = world.getChunk(0, 0, 0);

  REQUIRE(chunk);

  ChunkMeshGenerator generator(world);
  const ChunkBorders borders = generator.getWorldBorders(*chunk);

  CHECK(((borders.ice[FACE_POS_X][SLAB_Y] >> 4) & 1u) == 1u);
  CHECK(((borders.faces[FACE_POS_Z][4] >> SLAB_Y) & 1u) == 1u);
  CHECK(((borders.ice[FACE_POS_Z][4] >> SLAB_Y) & 1u) == 0u);

  const ChunkMesh mesh = generator.getChunkMesh(*chunk, borders);

  CHECK(mesh.iceIndexCount == (5 + 5 + 6) * 6);
}

TEST_CASE("ice never darkens its neighbours")
{
  ChunkMeshGenerator generator;

  auto topAo = [&](BlockType neighbour)
  {
    Chunk chunk = makeChunk([&](int x, int y, int z)
                            { return x == 4 && y == 4 && z == 4 ? BLOCK_STONE : x == 5 && y == 5 && z == 4 ? neighbour
                                                                                                           : BLOCK_AIR; });
    const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});
    uint32_t lowest = ChunkVertex::AO_OPEN;

    for (uint32_t i = 0; i < mesh.faceIndexCounts[FACE_POS_Y]; ++i)
    {
      const size_t index = mesh.faceIndexCounts[FACE_POS_X] + mesh.faceIndexCounts[FACE_NEG_X] + i;
      lowest = std::min(lowest, ChunkVertex::ao(mesh.vertices[mesh.indices[index]].textureId));
    }

    return lowest;
  };

  CHECK(topAo(BLOCK_STONE) < ChunkVertex::AO_OPEN);
  CHECK(topAo(BLOCK_ICE) == ChunkVertex::AO_OPEN);
}

TEST_CASE("the raycast hits ice")
{
  World world(0);

  setBlock(world, {3, WATER_LEVEL - 1, 3}, BLOCK_ICE);
  setBlock(world, {3, WATER_LEVEL - 2, 3}, BLOCK_WATER);

  const RaycastHit hit = raycast(world, glm::vec3(3.5f, WATER_LEVEL + 3.5f, 3.5f) * static_cast<float>(VOXEL_SIZE), {0.0f, -1.0f, 0.0f}, 8.0f);

  REQUIRE(hit.hit);
  CHECK(hit.voxel == glm::ivec3(3, WATER_LEVEL - 1, 3));
  CHECK(hit.previousVoxel == glm::ivec3(3, WATER_LEVEL, 3));
  CHECK(world.isSolid(3, WATER_LEVEL - 1, 3));
}

TEST_CASE("water flow never replaces ice and refills a broken ice cell")
{
  World world(0);
  constexpr int Y = WATER_LEVEL - 1;

  for (int x = 0; x <= 4; ++x)
  {
    setBlock(world, {x, Y - 1, 0}, BLOCK_WATER);
    setBlock(world, {x, Y, 0}, x == 0 ? BLOCK_WATER : BLOCK_ICE);
  }

  setBlock(world, {2, Y, 0}, BLOCK_AIR);

  WaterFlow flow;

  flow.notifyChanged({2, Y, 0});

  const std::vector<glm::ivec3> filled = flow.step(world);

  REQUIRE(filled.size() == 1);
  CHECK(filled[0] == glm::ivec3(2, Y, 0));
  CHECK(blockAt(world, {2, Y, 0}) == BLOCK_WATER);
  CHECK(blockAt(world, {1, Y, 0}) == BLOCK_ICE);
  CHECK(blockAt(world, {3, Y, 0}) == BLOCK_ICE);
  CHECK(blockAt(world, {4, Y, 0}) == BLOCK_ICE);

  for (int i = 0; i < 10 && !flow.empty(); ++i)
    flow.step(world);

  CHECK(blockAt(world, {1, Y, 0}) == BLOCK_ICE);
  CHECK(blockAt(world, {3, Y, 0}) == BLOCK_ICE);
}

TEST_CASE("a broken ice cell next to open water fills from the side")
{
  World world(0);
  constexpr int Y = WATER_LEVEL - 1;

  setBlock(world, {0, Y, 0}, BLOCK_WATER);
  setBlock(world, {1, Y, 0}, BLOCK_ICE);
  setBlock(world, {2, Y, 0}, BLOCK_ICE);
  setBlock(world, {1, Y, 0}, BLOCK_AIR);

  WaterFlow flow;

  flow.notifyChanged({1, Y, 0});

  CHECK(flow.step(world).size() == 1);
  CHECK(blockAt(world, {1, Y, 0}) == BLOCK_WATER);
  CHECK(blockAt(world, {2, Y, 0}) == BLOCK_ICE);
}

TEST_CASE("heightfield ice columns draw an ice top instead of water")
{
  const int step = 8;
  HeightfieldCell cell;

  cell.columnWidth = heightfieldColumnWidth(step);
  cell.tops.assign(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE, WATER_LEVEL - 6);
  cell.ice.assign(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE, 0);

  ChunkMesh water = generateHeightfieldMesh(cell, step, {0, 0});

  CHECK(water.iceIndexCount == 0);
  CHECK(water.waterIndexCount == 6);

  cell.ice.assign(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE, 1);

  ChunkMesh frozen = generateHeightfieldMesh(cell, step, {0, 0});

  CHECK(frozen.waterIndexCount == 0);
  CHECK(frozen.iceIndexCount == 6);
  CHECK(frozen.indices.size() == water.indices.size());

  for (size_t i = frozen.indices.size() - frozen.iceIndexCount; i < frozen.indices.size(); ++i)
    CHECK(ChunkVertex::texture(frozen.vertices[frozen.indices[i]].textureId) == BLOCK_TEXTURE_ICE);

  for (int x = -1; x <= HEIGHTFIELD_COLUMNS; ++x)
  {
    for (int z = -1; z <= HEIGHTFIELD_COLUMNS; ++z)
      cell.ice[HeightfieldCell::index(x, z)] = x < HEIGHTFIELD_COLUMNS / 2 ? 1 : 0;
  }

  ChunkMesh mixed = generateHeightfieldMesh(cell, step, {0, 0});

  CHECK(mixed.iceIndexCount == 6);
  CHECK(mixed.waterIndexCount == 6);

  uint32_t faceTotal = 0;

  for (uint32_t count : mixed.faceIndexCounts)
    faceTotal += count;

  CHECK(faceTotal + mixed.waterIndexCount + mixed.iceIndexCount == mixed.indices.size());
}

TEST_CASE("heightfield cells flag ice only on water columns and emit an ice top in a frozen sea")
{
  ChunkGenerator generator(WORLD_SEED);
  const std::optional<Spot> spot = findColdWater(generator, true);

  REQUIRE(spot);

  const int step = 8;
  const int size = CHUNK_SIZE * step;
  const int cellX = floorDiv(spot->x, size);
  const int cellZ = floorDiv(spot->z, size);
  const HeightfieldCell cell = generator.getHeightfieldCell(cellX, cellZ, step);
  const int width = heightfieldColumnWidth(step);
  int flagged = 0;

  for (int x = -1; x <= HEIGHTFIELD_COLUMNS; ++x)
  {
    for (int z = -1; z <= HEIGHTFIELD_COLUMNS; ++z)
    {
      const int sampleX = cellX * size + x * width + HEIGHTFIELD_SAMPLE_OFFSET;
      const int sampleZ = cellZ * size + z * width + HEIGHTFIELD_SAMPLE_OFFSET;

      CHECK(cell.isIce(x, z) == (cell.top(x, z) < WATER_LEVEL && generator.isIceColumn(sampleX, sampleZ)));
      flagged += cell.isIce(x, z) ? 1 : 0;
    }
  }

  CHECK(flagged > 0);

  const ChunkMesh mesh = generateHeightfieldMesh(cell, step, glm::ivec2(cellX, cellZ) * size);

  CHECK(mesh.iceIndexCount > 0);
}
