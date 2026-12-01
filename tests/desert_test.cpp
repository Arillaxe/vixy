#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/biome_tint.hpp>
#include <core/math.hpp>
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace
{
constexpr uint32_t WORLD_SEED = 123456u;
constexpr int COVERAGE_RADIUS = 20000;
constexpr int COVERAGE_STEP = 64;
constexpr int SPAWN_SEARCH_RADIUS = 4000;
constexpr int WINDOW_HALF_WIDTH = 120;
constexpr int MAX_WINDOWS = 8;
constexpr int DIRT_DEPTH = 3;

struct Window
{
  int x;
  int z;
};

int maxStep(const ChunkGenerator &generator, const Window &window)
{
  int result = 0;
  int previous = generator.getWorldHeight(window.x - WINDOW_HALF_WIDTH, window.z);

  for (int x = window.x - WINDOW_HALF_WIDTH + 1; x <= window.x + WINDOW_HALF_WIDTH; ++x)
  {
    const int height = generator.getWorldHeight(x, window.z);

    result = std::max(result, std::abs(height - previous));
    previous = height;
  }

  return result;
}

bool findDeepDesert(const ChunkGenerator &generator, int &foundX, int &foundZ)
{
  for (int x = -SPAWN_SEARCH_RADIUS; x <= SPAWN_SEARCH_RADIUS; x += COVERAGE_STEP)
  {
    for (int z = -SPAWN_SEARCH_RADIUS; z <= SPAWN_SEARCH_RADIUS; z += COVERAGE_STEP)
    {
      if (generator.getClimate(x, z).desertWeight > 0.95 && generator.getWorldHeight(x, z) > WATER_LEVEL + 3)
      {
        foundX = x;
        foundZ = z;
        return true;
      }
    }
  }

  return false;
}

int checkGround(const ChunkGenerator &generator, int chunkX, int chunkZ, int step)
{
  const Heightmap heightmap = step == 1 ? generator.getHeightmap(chunkX, chunkZ) : generator.getCoarseHeightmap(chunkX, chunkZ, step);
  std::vector<Chunk> chunks;

  for (int y : generator.getRenderChunksYs(heightmap, {}, step))
    chunks.push_back(generator.generateChunk(chunkX, y, chunkZ, heightmap, step));

  auto blockAt = [&](int localX, int worldY, int localZ)
  {
    for (const Chunk &chunk : chunks)
    {
      const int localY = worldY - chunk.pos.y * CHUNK_SIZE;

      if (localY >= 0 && localY < CHUNK_SIZE)
        return std::optional<BlockType>(static_cast<BlockType>(chunk.voxels[localX * CHUNK_SIZE * CHUNK_SIZE + localY * CHUNK_SIZE + localZ].type));
    }

    return std::optional<BlockType>();
  };

  int desertColumns = 0;

  for (int localX = 0; localX < CHUNK_SIZE; ++localX)
  {
    for (int localZ = 0; localZ < CHUNK_SIZE; ++localZ)
    {
      const int height = heightmap.at(localX, localZ);
      const int drop = std::max({
          height - heightmap.at(localX - 1, localZ),
          height - heightmap.at(localX + 1, localZ),
          height - heightmap.at(localX, localZ - 1),
          height - heightmap.at(localX, localZ + 1),
      });

      if (isRockyColumn(height, drop, step))
        continue;

      const int worldX = chunkX * CHUNK_SIZE * step + step / 2 + localX * step;
      const int worldZ = chunkZ * CHUNK_SIZE * step + step / 2 + localZ * step;

      if (!generator.isDesertColumn(worldX, worldZ))
        continue;

      ++desertColumns;

      for (int depth = 0; depth <= 6; ++depth)
      {
        const std::optional<BlockType> type = blockAt(localX, height - depth, localZ);

        if (!type)
          continue;

        CAPTURE(step);
        CAPTURE(depth);

        if (depth * step < DIRT_DEPTH)
          CHECK(*type == BLOCK_SAND);
        else
          CHECK(*type == BLOCK_STONE);
      }
    }
  }

  return desertColumns;
}
}

TEST_CASE("desert weight is deterministic, in range and smooth")
{
  ChunkGenerator a(WORLD_SEED);
  ChunkGenerator b(WORLD_SEED);

  for (int x = -5000; x <= 5000; x += 250)
  {
    for (int z = -5000; z <= 5000; z += 250)
    {
      const double weight = a.getClimate(x, z).desertWeight;

      CHECK(weight == b.getClimate(x, z).desertWeight);
      CHECK(weight >= 0.0);
      CHECK(weight <= 1.0);
    }
  }

  constexpr double MAX_STEP = 0.03;

  for (int z : {-9000, -37, 0, 4100})
  {
    double previous = a.getClimate(-12000, z).desertWeight;

    for (int x = -11999; x <= 12000; ++x)
    {
      const double weight = a.getClimate(x, z).desertWeight;

      CHECK(std::abs(weight - previous) <= MAX_STEP);
      previous = weight;
    }
  }
}

TEST_CASE("desert covers a share of the land, lies near the spawn and never overlaps the jungle")
{
  ChunkGenerator generator(WORLD_SEED);
  int land = 0;
  int desert = 0;

  for (int x = -COVERAGE_RADIUS; x <= COVERAGE_RADIUS; x += COVERAGE_STEP)
  {
    for (int z = -COVERAGE_RADIUS; z <= COVERAGE_RADIUS; z += COVERAGE_STEP)
    {
      const Climate climate = generator.getClimate(x, z);

      if (climate.jungleWeight > 0.0)
        CHECK(climate.desertWeight == 0.0);

      if (generator.getWorldHeight(x, z) <= WATER_LEVEL)
        continue;

      ++land;

      if (climate.desertWeight > BIOME_DESERT_WEIGHT)
      {
        ++desert;
        CHECK(biomeOf(climate) == Biome::Desert);
      }
    }
  }

  REQUIRE(land > 0);

  const double fraction = static_cast<double>(desert) / land;

  MESSAGE("desert fraction of land: ", fraction);
  CHECK(fraction >= 0.10);
  CHECK(fraction <= 0.25);

  int x = 0;
  int z = 0;

  CHECK(findDeepDesert(generator, x, z));
}

TEST_CASE("desert terrain is flat land and does not add steps at the border")
{
  ChunkGenerator generator(WORLD_SEED);
  std::vector<Window> borders;
  std::vector<Window> others;

  for (int z = -6000; z <= 6000 && borders.size() < MAX_WINDOWS; z += 500)
  {
    bool inside = false;

    for (int x = -12000; x <= 12000 && borders.size() < MAX_WINDOWS; x += 16)
    {
      const double weight = generator.getClimate(x, z).desertWeight;
      const bool nowInside = weight > BIOME_DESERT_WEIGHT;

      if (nowInside != inside)
        borders.push_back({x, z});

      inside = nowInside;

      if (weight == 0.0 && others.size() < MAX_WINDOWS && x % 1600 == 0 &&
          generator.getClimate(x - WINDOW_HALF_WIDTH, z).desertWeight == 0.0 &&
          generator.getClimate(x + WINDOW_HALF_WIDTH, z).desertWeight == 0.0)
        others.push_back({x, z});
    }
  }

  REQUIRE(!borders.empty());
  REQUIRE(!others.empty());

  int borderMax = 0;
  int otherMax = 0;

  for (const Window &window : borders)
    borderMax = std::max(borderMax, maxStep(generator, window));

  for (const Window &window : others)
    otherMax = std::max(otherMax, maxStep(generator, window));

  MESSAGE("max step at borders: ", borderMax, ", elsewhere: ", otherMax);
  CHECK(borderMax <= std::max(otherMax, 4));

  int x = 0;
  int z = 0;

  REQUIRE(findDeepDesert(generator, x, z));

  int lowest = 1000;
  int highest = 0;

  for (int offset = 0; offset < 400; ++offset)
  {
    const int height = generator.getWorldHeight(x + offset, z);

    lowest = std::min(lowest, height);
    highest = std::max(highest, height);
  }

  CHECK(lowest > WATER_LEVEL);
  CHECK(highest <= WATER_LEVEL + 30);
}

TEST_CASE("rivers fade inside deserts")
{
  ChunkGenerator generator(WORLD_SEED);
  int desertColumns = 0;
  int desertLow = 0;
  int plainColumns = 0;
  int plainLow = 0;

  for (int z = -9000; z <= 9000; z += 1000)
  {
    for (int x = -20000; x <= 20000; x += 2)
    {
      if (generator.getRiverDistance(x, z) >= 3.0)
        continue;

      const Climate climate = generator.getClimate(x, z);
      const bool desert = climate.desertWeight > 0.95;

      if (!desert && (climate.desertWeight > 0.0 || climate.jungleWeight > 0.0))
        continue;

      const bool low = generator.getWorldHeight(x, z) <= WATER_LEVEL;

      (desert ? desertColumns : plainColumns) += 1;
      (desert ? desertLow : plainLow) += low ? 1 : 0;
    }
  }

  REQUIRE(desertColumns > 50);
  REQUIRE(plainColumns > 50);

  const double desertShare = static_cast<double>(desertLow) / desertColumns;
  const double plainShare = static_cast<double>(plainLow) / plainColumns;

  MESSAGE("river columns under water, desert: ", desertShare, ", plains: ", plainShare);
  CHECK(desertShare < plainShare * 0.5);
}

TEST_CASE("desert columns are sand over stone at every level of detail")
{
  ChunkGenerator generator(WORLD_SEED);
  int x = 0;
  int z = 0;

  REQUIRE(findDeepDesert(generator, x, z));

  for (int step : {1, 2, 4})
  {
    const int extent = CHUNK_SIZE * step;
    int desertColumns = 0;

    for (int offsetX = 0; offsetX < 3; ++offsetX)
    {
      for (int offsetZ = 0; offsetZ < 3; ++offsetZ)
        desertColumns += checkGround(generator, floorDiv(x, extent) + offsetX, floorDiv(z, extent) + offsetZ, step);
    }

    CAPTURE(step);
    CHECK(desertColumns > 100);
  }
}

TEST_CASE("heightfield cells flag desert columns like generateChunk and draw them as sand")
{
  ChunkGenerator generator(WORLD_SEED);
  constexpr int STEP = 8;
  const int size = CHUNK_SIZE * STEP;
  int x = 0;
  int z = 0;

  REQUIRE(findDeepDesert(generator, x, z));

  bool checkedMesh = false;

  for (int offsetX = -4; offsetX <= 4; ++offsetX)
  {
    for (int offsetZ = -4; offsetZ <= 4; ++offsetZ)
    {
      const int cellX = floorDiv(x, size) + offsetX;
      const int cellZ = floorDiv(z, size) + offsetZ;
      const HeightfieldCell cell = generator.getHeightfieldCell(cellX, cellZ, STEP);
      int flagged = 0;

      for (int columnX = -1; columnX <= HEIGHTFIELD_COLUMNS; ++columnX)
      {
        for (int columnZ = -1; columnZ <= HEIGHTFIELD_COLUMNS; ++columnZ)
        {
          const bool desert = generator.isDesertColumn(
              cellX * size + columnX * cell.columnWidth + HEIGHTFIELD_SAMPLE_OFFSET,
              cellZ * size + columnZ * cell.columnWidth + HEIGHTFIELD_SAMPLE_OFFSET);

          CHECK(cell.isDesert(columnX, columnZ) == desert);
          flagged += desert ? 1 : 0;
        }
      }

      if (flagged != HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE || checkedMesh)
        continue;

      bool rocky = false;

      for (int columnX = 0; columnX < HEIGHTFIELD_COLUMNS; ++columnX)
      {
        for (int columnZ = 0; columnZ < HEIGHTFIELD_COLUMNS; ++columnZ)
          rocky = rocky || isRockyHeightfieldColumn(cell, columnX, columnZ);
      }

      const ChunkMesh mesh = generateHeightfieldMesh(cell, STEP, {cellX * size, cellZ * size});
      const uint32_t sandTop = BLOCK_FACE_TEXTURES[BLOCK_SAND].top;
      const uint32_t grassTop = BLOCK_FACE_TEXTURES[BLOCK_GRASS].top;
      int sand = 0;
      int grass = 0;

      for (const ChunkVertex &vertex : mesh.vertices)
      {
        const uint32_t texture = vertex.textureId & ChunkVertex::TEXTURE_MASK;

        sand += texture == sandTop ? 1 : 0;
        grass += texture == grassTop ? 1 : 0;
      }

      CHECK(grass == 0);

      if (!rocky)
        CHECK(sand > 0);

      checkedMesh = true;
    }
  }

  CHECK(checkedMesh);
}

TEST_CASE("only cacti grow on desert columns")
{
  ChunkGenerator generator(WORLD_SEED);
  int x = 0;
  int z = 0;

  REQUIRE(findDeepDesert(generator, x, z));

  int trees = 0;

  for (int chunkX = floorDiv(x, CHUNK_SIZE) - 6; chunkX <= floorDiv(x, CHUNK_SIZE) + 6; ++chunkX)
  {
    for (int chunkZ = floorDiv(z, CHUNK_SIZE) - 6; chunkZ <= floorDiv(z, CHUNK_SIZE) + 6; ++chunkZ)
    {
      for (const Tree &tree : generator.getTrees(chunkX, chunkZ))
      {
        ++trees;
        CHECK(generator.isDesertColumn(tree.x, tree.z) == (tree.type == TREE_CACTUS));
      }
    }
  }

  MESSAGE("trees around the desert: ", trees);
}

TEST_CASE("biome tint corners carry the desert weight in channel 1")
{
  ChunkGenerator generator(WORLD_SEED);
  int x = 0;
  int z = 0;

  REQUIRE(findDeepDesert(generator, x, z));

  const BiomeCorners corners = biomeCornersForKey(generator, makeChunkMeshKey({floorDiv(x, CHUNK_SIZE), 0, floorDiv(z, CHUNK_SIZE)}, 0));

  CHECK(unpackBiomeCorner(corners[BIOME_CHANNEL_DESERT], 0) > 0.9f);
  CHECK(corners[BIOME_CHANNEL_JUNGLE] == 0u);
}
