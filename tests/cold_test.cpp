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
constexpr int DIRT_DEPTH = 3;

bool findDeepCold(const ChunkGenerator &generator, int &foundX, int &foundZ)
{
  for (int x = -SPAWN_SEARCH_RADIUS; x <= SPAWN_SEARCH_RADIUS; x += COVERAGE_STEP)
  {
    for (int z = -SPAWN_SEARCH_RADIUS; z <= SPAWN_SEARCH_RADIUS; z += COVERAGE_STEP)
    {
      if (generator.getClimate(x, z).coldWeight > 0.8 && generator.getWorldHeight(x, z) > WATER_LEVEL + 3)
      {
        foundX = x;
        foundZ = z;
        return true;
      }
    }
  }

  return false;
}

int checkGround(const ChunkGenerator &generator, int chunkX, int chunkZ, int step, int &beachColumns, int &rockyColumns)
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

  int snowColumns = 0;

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
      const int worldX = chunkX * CHUNK_SIZE * step + step / 2 + localX * step;
      const int worldZ = chunkZ * CHUNK_SIZE * step + step / 2 + localZ * step;

      CAPTURE(step);

      if (isRockyColumn(height, drop, step))
      {
        if (generator.isSnowColumn(worldX, worldZ))
        {
          ++rockyColumns;

          const std::optional<BlockType> top = blockAt(localX, height, localZ);

          if (top)
            CHECK(*top == BLOCK_STONE);
        }

        continue;
      }

      if (!generator.isSnowColumn(worldX, worldZ))
        continue;

      if (isSandColumnTop((height + 1) * step))
      {
        ++beachColumns;

        const std::optional<BlockType> top = blockAt(localX, height, localZ);

        if (top)
          CHECK(*top == BLOCK_SAND);

        continue;
      }

      ++snowColumns;

      for (int depth = 0; depth <= 6; ++depth)
      {
        const std::optional<BlockType> type = blockAt(localX, height - depth, localZ);

        if (!type)
          continue;

        CAPTURE(depth);

        if (depth == 0)
          CHECK(*type == BLOCK_SNOW);
        else if (depth * step < DIRT_DEPTH)
          CHECK(*type == BLOCK_DIRT);
        else
          CHECK(*type == BLOCK_STONE);
      }
    }
  }

  return snowColumns;
}
}

TEST_CASE("cold weight is deterministic, in range and smooth")
{
  ChunkGenerator a(WORLD_SEED);
  ChunkGenerator b(WORLD_SEED);

  for (int x = -3000; x <= 3000; x += 97)
  {
    for (int z = -3000; z <= 3000; z += 89)
    {
      const double weight = a.getClimate(x, z).coldWeight;

      CHECK(weight == b.getClimate(x, z).coldWeight);
      CHECK(weight >= 0.0);
      CHECK(weight <= 1.0);
    }
  }

  for (int z = -9000; z <= -8000; z += 250)
  {
    double previous = a.getClimate(-12000, z).coldWeight;

    for (int x = -11999; x <= -9000; ++x)
    {
      const double weight = a.getClimate(x, z).coldWeight;

      CHECK(std::abs(weight - previous) < 0.01);
      previous = weight;
    }
  }
}

TEST_CASE("cold covers a share of the land, lies near the spawn and never overlaps jungle or desert")
{
  ChunkGenerator generator(WORLD_SEED);
  int land = 0;
  int cold = 0;

  for (int x = -COVERAGE_RADIUS; x <= COVERAGE_RADIUS; x += COVERAGE_STEP)
  {
    for (int z = -COVERAGE_RADIUS; z <= COVERAGE_RADIUS; z += COVERAGE_STEP)
    {
      const Climate climate = generator.getClimate(x, z);

      if (climate.jungleWeight > 0.0 || climate.desertWeight > 0.0)
        CHECK(climate.coldWeight == 0.0);

      if (generator.getWorldHeight(x, z) <= WATER_LEVEL)
        continue;

      ++land;

      if (climate.coldWeight > BIOME_COLD_WEIGHT)
      {
        ++cold;
        CHECK(biomeOf(climate) == Biome::SnowyTaiga);
      }
    }
  }

  REQUIRE(land > 0);

  const double fraction = static_cast<double>(cold) / land;

  MESSAGE("cold fraction of land: ", fraction);
  CHECK(fraction >= 0.10);
  CHECK(fraction <= 0.25);

  int x = 0;
  int z = 0;

  CHECK(findDeepCold(generator, x, z));
}

TEST_CASE("cold terrain is low rolling land and adds no steps at the border")
{
  ChunkGenerator generator(WORLD_SEED);
  long borderColumns = 0;
  long borderSteps = 0;
  long plainColumns = 0;
  long plainSteps = 0;

  for (int z = -9000; z <= 9000; z += 1000)
  {
    int previous = generator.getWorldHeight(-COVERAGE_RADIUS, z);

    for (int x = -COVERAGE_RADIUS + 1; x <= COVERAGE_RADIUS; ++x)
    {
      const int height = generator.getWorldHeight(x, z);
      const Climate climate = generator.getClimate(x, z);
      const bool steep = std::abs(height - previous) >= 4;

      previous = height;

      if (climate.coldWeight > 0.0 && climate.coldWeight < 1.0)
      {
        ++borderColumns;
        borderSteps += steep ? 1 : 0;
      }
      else if (climate.coldWeight == 0.0 && climate.jungleWeight == 0.0 && climate.desertWeight == 0.0)
      {
        ++plainColumns;
        plainSteps += steep ? 1 : 0;
      }
    }
  }

  REQUIRE(borderColumns > 1000);
  REQUIRE(plainColumns > 1000);

  const double borderRate = static_cast<double>(borderSteps) / borderColumns;
  const double plainRate = static_cast<double>(plainSteps) / plainColumns;

  MESSAGE("steep steps per column at the cold border: ", borderRate, ", in plains: ", plainRate);
  CHECK(borderRate <= plainRate);

  int x = 0;
  int z = 0;

  REQUIRE(findDeepCold(generator, x, z));

  int lowest = 1000;
  int highest = 0;

  for (int offset = 0; offset < 400; ++offset)
  {
    const int height = generator.getWorldHeight(x + offset, z);

    lowest = std::min(lowest, height);
    highest = std::max(highest, height);
  }

  CHECK(lowest > WATER_LEVEL - 4);
  CHECK(highest <= WATER_LEVEL + 30);
}

TEST_CASE("snow columns are snow over dirt over stone at every level of detail")
{
  ChunkGenerator generator(WORLD_SEED);
  int x = 0;
  int z = 0;

  REQUIRE(findDeepCold(generator, x, z));

  for (int step : {1, 2, 4})
  {
    const int extent = CHUNK_SIZE * step;
    int snowColumns = 0;
    int beachColumns = 0;
    int rockyColumns = 0;

    for (int offsetX = 0; offsetX < 3; ++offsetX)
    {
      for (int offsetZ = 0; offsetZ < 3; ++offsetZ)
        snowColumns += checkGround(generator, floorDiv(x, extent) + offsetX, floorDiv(z, extent) + offsetZ, step, beachColumns, rockyColumns);
    }

    CAPTURE(step);
    CHECK(snowColumns > 100);
  }
}

TEST_CASE("beaches stay sand and rocky columns stay stone in a cold biome")
{
  ChunkGenerator generator(WORLD_SEED);
  int beachColumns = 0;
  int rockyColumns = 0;
  int snowColumns = 0;

  for (int chunkX = -40; chunkX <= 40 && beachColumns < 20; ++chunkX)
  {
    for (int chunkZ = -40; chunkZ <= 40 && beachColumns < 20; ++chunkZ)
    {
      if (generator.getClimate(chunkX * CHUNK_SIZE + 8, chunkZ * CHUNK_SIZE + 8).coldWeight < 0.5)
        continue;

      snowColumns += checkGround(generator, chunkX, chunkZ, 1, beachColumns, rockyColumns);
    }
  }

  MESSAGE("snow columns: ", snowColumns, ", beach columns: ", beachColumns, ", rocky columns: ", rockyColumns);
  CHECK(snowColumns > 0);
  CHECK(beachColumns > 0);
}

TEST_CASE("heightfield cells flag snow columns like generateChunk and draw them with the snow texture")
{
  ChunkGenerator generator(WORLD_SEED);
  constexpr int STEP = 8;
  const int size = CHUNK_SIZE * STEP;
  int x = 0;
  int z = 0;

  REQUIRE(findDeepCold(generator, x, z));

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
          const bool snow = generator.isSnowColumn(
              cellX * size + columnX * cell.columnWidth + HEIGHTFIELD_SAMPLE_OFFSET,
              cellZ * size + columnZ * cell.columnWidth + HEIGHTFIELD_SAMPLE_OFFSET);

          CHECK(cell.isSnow(columnX, columnZ) == snow);
          flagged += snow ? 1 : 0;
        }
      }

      if (flagged != HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE || checkedMesh)
        continue;

      bool rocky = false;
      bool beach = false;

      for (int columnX = 0; columnX < HEIGHTFIELD_COLUMNS; ++columnX)
      {
        for (int columnZ = 0; columnZ < HEIGHTFIELD_COLUMNS; ++columnZ)
        {
          rocky = rocky || isRockyHeightfieldColumn(cell, columnX, columnZ);
          beach = beach || isSandColumnTop(cell.top(columnX, columnZ));
        }
      }

      const ChunkMesh mesh = generateHeightfieldMesh(cell, STEP, {cellX * size, cellZ * size});
      const uint32_t snowTop = BLOCK_FACE_TEXTURES[BLOCK_SNOW].top;
      const uint32_t grassTop = BLOCK_FACE_TEXTURES[BLOCK_GRASS].top;
      int snow = 0;
      int grass = 0;

      for (const ChunkVertex &vertex : mesh.vertices)
      {
        const uint32_t texture = vertex.textureId & ChunkVertex::TEXTURE_MASK;

        snow += texture == snowTop ? 1 : 0;
        grass += texture == grassTop ? 1 : 0;
      }

      CHECK(grass == 0);

      if (!rocky && !beach)
        CHECK(snow > 0);

      checkedMesh = true;
    }
  }

  CHECK(checkedMesh);
}

TEST_CASE("only spruces grow on snow columns and oak forests give way to spruces in the cold")
{
  ChunkGenerator generator(WORLD_SEED);
  int x = 0;
  int z = 0;

  REQUIRE(findDeepCold(generator, x, z));

  for (int chunkX = floorDiv(x, CHUNK_SIZE) - 6; chunkX <= floorDiv(x, CHUNK_SIZE) + 6; ++chunkX)
  {
    for (int chunkZ = floorDiv(z, CHUNK_SIZE) - 6; chunkZ <= floorDiv(z, CHUNK_SIZE) + 6; ++chunkZ)
    {
      for (const Tree &tree : generator.getTrees(chunkX, chunkZ))
      {
        CHECK((tree.type == TREE_SPRUCE || !generator.isSnowColumn(tree.x, tree.z)));
        CHECK((tree.type == TREE_SPRUCE || tree.type == TREE_OAK));
      }
    }
  }
}

TEST_CASE("snow is an opaque solid terrain block with the snow texture on every face")
{
  const BlockFaceTextures &faces = BLOCK_FACE_TEXTURES[BLOCK_SNOW];

  CHECK(faces.top == BLOCK_TEXTURE_SNOW);
  CHECK(faces.bottom == BLOCK_TEXTURE_SNOW);
  CHECK(faces.side == BLOCK_TEXTURE_SNOW);
  CHECK(faces.sideBelow == BLOCK_TEXTURE_DIRT);
  CHECK(isOpaqueBlock(BLOCK_SNOW));
  CHECK(isSolidBlock(BLOCK_SNOW));
  CHECK(isTerrainBlock(BLOCK_SNOW));
}

TEST_CASE("biomeCornersForKey carries the cold weight in channel 2")
{
  ChunkGenerator generator(WORLD_SEED);
  int x = 0;
  int z = 0;

  REQUIRE(findDeepCold(generator, x, z));

  const ChunkMeshKey key = makeChunkMeshKey({floorDiv(x, CHUNK_SIZE), 0, floorDiv(z, CHUNK_SIZE)}, 0);
  const BiomeCorners corners = biomeCornersForKey(generator, key);
  const int x0 = key.x * CHUNK_SIZE;
  const int z0 = key.z * CHUNK_SIZE;

  CHECK(unpackBiomeCorner(corners[BIOME_CHANNEL_COLD], 0) == doctest::Approx(generator.getClimate(x0, z0).coldWeight).epsilon(0.01));
  CHECK(unpackBiomeCorner(corners[BIOME_CHANNEL_COLD], 3) == doctest::Approx(generator.getClimate(x0 + CHUNK_SIZE, z0 + CHUNK_SIZE).coldWeight).epsilon(0.01));
  CHECK(corners[BIOME_CHANNEL_COLD] != 0);
  CHECK(corners[BIOME_CHANNEL_JUNGLE] == 0);
  CHECK(corners[BIOME_CHANNEL_DESERT] == 0);
}
