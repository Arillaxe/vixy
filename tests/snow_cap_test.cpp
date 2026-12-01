#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/math.hpp>
#include <set>
#include <utility>

namespace
{
constexpr uint32_t WORLD_SEED = 123456u;
constexpr int MOUNTAIN_HEIGHT = 170;
constexpr int SCAN_RADIUS = 6000;
constexpr int SCAN_STEP = 16;

bool findMountain(const ChunkGenerator &generator, int &foundX, int &foundZ)
{
  for (int x = -SCAN_RADIUS; x <= SCAN_RADIUS; x += SCAN_STEP)
  {
    for (int z = -SCAN_RADIUS; z <= SCAN_RADIUS; z += SCAN_STEP)
    {
      if (generator.getWorldHeight(x, z) > MOUNTAIN_HEIGHT)
      {
        foundX = x;
        foundZ = z;
        return true;
      }
    }
  }

  return false;
}

Heightmap flatHeightmap(int height)
{
  Heightmap heightmap;

  heightmap.heights.fill(height);

  return heightmap;
}

BlockType blockAt(const ChunkGenerator &generator, const Heightmap &heightmap, int step, int worldY)
{
  Chunk chunk = generator.generateChunk(0, floorDiv(worldY, CHUNK_SIZE), 0, heightmap, step);

  return static_cast<BlockType>(chunk.getVoxel(3, floorMod(worldY, CHUNK_SIZE), 5).type);
}

std::set<std::pair<uint32_t, uint32_t>> textureBands(const ChunkMesh &mesh)
{
  std::set<std::pair<uint32_t, uint32_t>> result;

  for (const ChunkVertex &vertex : mesh.vertices)
    result.insert({vertex.textureId & ChunkVertex::TEXTURE_MASK, (vertex.data >> ChunkVertex::HEIGHTFIELD_BAND_SHIFT) & ChunkVertex::HEIGHTFIELD_BAND_MASK});

  return result;
}

HeightfieldCell plateauCell(int step, int plateau, int lowland, bool cap, bool snow)
{
  HeightfieldCell cell;
  const size_t size = HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE;

  cell.columnWidth = heightfieldColumnWidth(step);
  cell.tops.resize(size);
  cell.desert.resize(size);
  cell.snow.resize(size);
  cell.ice.resize(size);
  cell.cap.resize(size);

  for (int x = -1; x <= HEIGHTFIELD_COLUMNS; ++x)
  {
    for (int z = -1; z <= HEIGHTFIELD_COLUMNS; ++z)
    {
      const bool high = plateau == lowland || (x >= 0 && x < HEIGHTFIELD_COLUMNS / 2);
      const size_t i = HeightfieldCell::index(x, z);

      cell.tops[i] = high ? plateau : lowland;
      cell.cap[i] = high && cap ? 1 : 0;
      cell.snow[i] = snow ? 1 : 0;
    }
  }

  return cell;
}

const uint32_t SNOW_TEXTURE = BLOCK_FACE_TEXTURES[BLOCK_SNOW_CAP].side;
const uint32_t DIRT_BAND = BLOCK_FACE_TEXTURES[BLOCK_SNOW].sideBelow + 1u;
const uint32_t STONE_TEXTURE = BLOCK_FACE_TEXTURES[BLOCK_STONE].side;
}

TEST_CASE("the snow cap rule is deterministic, also at negative coordinates")
{
  ChunkGenerator generator(WORLD_SEED);
  ChunkGenerator other(WORLD_SEED);
  int capped = 0;
  int total = 0;

  for (int x = -300; x <= 300; x += 7)
  {
    for (int z = -300; z <= 300; z += 11)
    {
      const bool first = generator.isSnowCapColumn(SNOW_LINE, 0, 1, x, z);

      CHECK(first == generator.isSnowCapColumn(SNOW_LINE, 0, 1, x, z));
      CHECK(first == other.isSnowCapColumn(SNOW_LINE, 0, 1, x, z));
      capped += first ? 1 : 0;
      ++total;
    }
  }

  CHECK(capped > 0);
  CHECK(capped < total);
}

TEST_CASE("columns far above the snow line are snow unless steep and columns below it never are")
{
  ChunkGenerator generator(WORLD_SEED);

  for (int x = -100; x <= 100; x += 9)
  {
    for (int z = -100; z <= 100; z += 13)
    {
      CHECK(generator.isSnowCapColumn(SNOW_LINE + SNOW_LINE_JITTER + 1, 0, 1, x, z));
      CHECK(generator.isSnowCapColumn(200, STEEP_DROP - 1, 1, x, z));
      CHECK_FALSE(generator.isSnowCapColumn(200, STEEP_DROP, 1, x, z));
      CHECK_FALSE(generator.isSnowCapColumn(SNOW_LINE + SNOW_LINE_JITTER + 1, STEEP_DROP + 3, 1, x, z));
      CHECK_FALSE(generator.isSnowCapColumn(SNOW_LINE - SNOW_LINE_JITTER, 0, 1, x, z));
      CHECK_FALSE(generator.isSnowCapColumn(ROCK_LINE, 0, 1, x, z));
      CHECK(generator.isSnowCapColumn(100, 0, 2, x, z));
      CHECK_FALSE(generator.isSnowCapColumn(60, 0, 2, x, z));
    }
  }
}

TEST_CASE("a snow cap column is snow for SNOW_DEPTH blocks above stone at every step")
{
  ChunkGenerator generator(WORLD_SEED);

  for (int step : {1, 2, 4})
  {
    CAPTURE(step);
    const int height = 200 / step;
    const Heightmap heightmap = flatHeightmap(height);

    for (int y = height - 8; y <= height + 2; ++y)
    {
      CAPTURE(y);
      const BlockType type = blockAt(generator, heightmap, step, y);

      if (y > height)
        CHECK(type == BLOCK_AIR);
      else if ((height - y) * step < SNOW_DEPTH)
        CHECK(type == BLOCK_SNOW_CAP);
      else
        CHECK(type == BLOCK_STONE);
    }
  }
}

TEST_CASE("steep columns above the snow line stay stone and columns below it are unchanged")
{
  ChunkGenerator generator(WORLD_SEED);
  Heightmap steep = flatHeightmap(200);

  steep.at(2, 5) = 200 - STEEP_DROP;

  CHECK(blockAt(generator, steep, 1, 200) == BLOCK_STONE);

  const Heightmap grass = flatHeightmap(60);

  CHECK(blockAt(generator, grass, 1, 60) != BLOCK_SNOW_CAP);
  CHECK(blockAt(generator, grass, 1, 59) == BLOCK_DIRT);

  const Heightmap rocky = flatHeightmap(SNOW_LINE - SNOW_LINE_JITTER);

  CHECK(blockAt(generator, rocky, 1, SNOW_LINE - SNOW_LINE_JITTER) == BLOCK_STONE);
  CHECK(blockAt(generator, rocky, 1, SNOW_LINE - SNOW_LINE_JITTER - 1) == BLOCK_STONE);

  const Heightmap sandy = flatHeightmap(WATER_LEVEL + 1);

  CHECK(blockAt(generator, sandy, 1, WATER_LEVEL + 1) == BLOCK_SAND);
}

TEST_CASE("a real mountain has heightfield cap flags that follow the rule and snow-only walls")
{
  ChunkGenerator generator(WORLD_SEED);
  int x = 0;
  int z = 0;

  REQUIRE(findMountain(generator, x, z));

  constexpr int STEP = 8;
  const int size = CHUNK_SIZE * STEP;
  const int cellX = floorDiv(x, size);
  const int cellZ = floorDiv(z, size);
  const HeightfieldCell cell = generator.getHeightfieldCell(cellX, cellZ, STEP);
  const int width = cell.columnWidth;
  int capColumns = 0;

  for (int columnX = 0; columnX < HEIGHTFIELD_COLUMNS; ++columnX)
  {
    for (int columnZ = 0; columnZ < HEIGHTFIELD_COLUMNS; ++columnZ)
    {
      const int top = cell.top(columnX, columnZ);
      const int drop = std::max({
          top - cell.top(columnX - 1, columnZ),
          top - cell.top(columnX + 1, columnZ),
          top - cell.top(columnX, columnZ - 1),
          top - cell.top(columnX, columnZ + 1),
      });
      const bool expected = generator.isSnowCapColumn(top / width - 1, drop / width, width, cellX * size + columnX * width + HEIGHTFIELD_SAMPLE_OFFSET, cellZ * size + columnZ * width + HEIGHTFIELD_SAMPLE_OFFSET);

      CHECK(cell.isCap(columnX, columnZ) == expected);
      capColumns += expected ? 1 : 0;

      if (top <= SNOW_LINE - SNOW_LINE_JITTER)
        CHECK_FALSE(cell.isCap(columnX, columnZ));
    }
  }

  CHECK(capColumns > 0);

  const auto pairs = textureBands(generateHeightfieldMesh(cell, STEP, {cellX * size, cellZ * size}));

  CHECK(pairs.contains({SNOW_TEXTURE, 0u}));
  CHECK_FALSE(pairs.contains({SNOW_TEXTURE, DIRT_BAND}));
}

TEST_CASE("chunks on a real mountain get snow caps over stone and no dirt")
{
  ChunkGenerator generator(WORLD_SEED);
  int x = 0;
  int z = 0;

  REQUIRE(findMountain(generator, x, z));

  const int chunkX = floorDiv(x, CHUNK_SIZE);
  const int chunkZ = floorDiv(z, CHUNK_SIZE);
  const Heightmap heightmap = generator.getHeightmap(chunkX, chunkZ);
  int caps = 0;

  for (int y : generator.getRenderChunksYs(heightmap))
  {
    const Chunk chunk = generator.generateChunk(chunkX, y, chunkZ, heightmap);

    for (const Voxel &voxel : chunk.voxels)
    {
      CHECK(voxel.type != BLOCK_DIRT);
      CHECK(voxel.type != BLOCK_GRASS);
      caps += voxel.type == BLOCK_SNOW_CAP ? 1 : 0;
    }
  }

  CHECK(caps > 0);
}

TEST_CASE("heightfield cap columns have a snow top and snow wall above stone, taiga snow keeps its dirt band")
{
  const int step = 8;

  const auto capped = textureBands(generateHeightfieldMesh(plateauCell(step, 200, 200, true, true), step, glm::ivec2(0)));

  CHECK(capped.contains({SNOW_TEXTURE, 0u}));
  CHECK(capped.contains({STONE_TEXTURE, 0u}));
  CHECK_FALSE(capped.contains({SNOW_TEXTURE, DIRT_BAND}));
  CHECK(capped.size() == 2);

  const auto taiga = textureBands(generateHeightfieldMesh(plateauCell(step, 60, 40, false, true), step, glm::ivec2(0)));

  CHECK(taiga.contains({SNOW_TEXTURE, DIRT_BAND}));
  CHECK(taiga.contains({STONE_TEXTURE, 0u}));
}

TEST_CASE("snow cap is an opaque solid terrain block that looks like snow on every face")
{
  const BlockFaceTextures &faces = BLOCK_FACE_TEXTURES[BLOCK_SNOW_CAP];

  CHECK(faces.top == BLOCK_TEXTURE_SNOW);
  CHECK(faces.bottom == BLOCK_TEXTURE_SNOW);
  CHECK(faces.side == BLOCK_TEXTURE_SNOW);
  CHECK(faces.sideBelow == BLOCK_TEXTURE_SNOW);
  CHECK(isOpaqueBlock(BLOCK_SNOW_CAP));
  CHECK(isSolidBlock(BLOCK_SNOW_CAP));
  CHECK(isTerrainBlock(BLOCK_SNOW_CAP));
}
