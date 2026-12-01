#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <algorithm>
#include <utility>

constexpr int MAX_TEST_HEIGHT = 256;

TEST_CASE("heightmap is deterministic for a seed")
{
  ChunkGenerator a(42);
  ChunkGenerator b(42);

  for (int x = -3; x <= 3; ++x)
  {
    for (int z = -3; z <= 3; ++z)
      CHECK(a.getHeightmap(x, z).heights == b.getHeightmap(x, z).heights);
  }
}

TEST_CASE("heightmap border matches neighboring chunks")
{
  ChunkGenerator generator(7);

  for (int x = -2; x <= 2; ++x)
  {
    for (int z = -2; z <= 2; ++z)
    {
      Heightmap center = generator.getHeightmap(x, z);
      Heightmap east = generator.getHeightmap(x + 1, z);
      Heightmap north = generator.getHeightmap(x, z + 1);

      for (int i = -1; i <= CHUNK_SIZE; ++i)
      {
        CHECK(center.at(CHUNK_SIZE, i) == east.at(0, i));
        CHECK(east.at(-1, i) == center.at(CHUNK_SIZE - 1, i));
        CHECK(center.at(i, CHUNK_SIZE) == north.at(i, 0));
        CHECK(north.at(i, -1) == center.at(i, CHUNK_SIZE - 1));
      }
    }
  }
}

TEST_CASE("heightmap stores world heights")
{
  ChunkGenerator generator(3);
  Heightmap heightmap = generator.getHeightmap(-2, 5);

  for (int localX = -1; localX <= CHUNK_SIZE; ++localX)
  {
    for (int localZ = -1; localZ <= CHUNK_SIZE; ++localZ)
      CHECK(heightmap.at(localX, localZ) == generator.getWorldHeight(-2 * CHUNK_SIZE + localX, 5 * CHUNK_SIZE + localZ));
  }
}

TEST_CASE("heightmap matches world heights on eroded mountain slopes")
{
  ChunkGenerator generator(99);

  for (auto [firstChunkX, firstChunkZ] : {std::pair{161, 174}, std::pair{-119, -38}})
  {
    int lowest = MAX_TEST_HEIGHT;
    int highest = 0;

    for (int chunkX = firstChunkX; chunkX < firstChunkX + 3; ++chunkX)
    {
      for (int chunkZ = firstChunkZ; chunkZ < firstChunkZ + 3; ++chunkZ)
      {
        Heightmap heightmap = generator.getHeightmap(chunkX, chunkZ);

        for (int localX = -1; localX <= CHUNK_SIZE; ++localX)
        {
          for (int localZ = -1; localZ <= CHUNK_SIZE; ++localZ)
          {
            int height = heightmap.at(localX, localZ);

            CHECK(height == generator.getWorldHeight(chunkX * CHUNK_SIZE + localX, chunkZ * CHUNK_SIZE + localZ));
            lowest = std::min(lowest, height);
            highest = std::max(highest, height);
          }
        }
      }
    }

    CHECK(highest - lowest > 30);
  }
}

TEST_CASE("render chunk range covers surface and lowest neighbor")
{
  ChunkGenerator generator(11);
  Heightmap heightmap;
  heightmap.heights.fill(40);
  heightmap.at(5, 5) = 70;
  heightmap.at(-1, 3) = 10;
  heightmap.at(-1, -1) = -100;

  std::vector<int> chunkYs = generator.getRenderChunksYs(heightmap);

  REQUIRE_FALSE(chunkYs.empty());
  CHECK(chunkYs.front() == floorDiv(10, CHUNK_SIZE));
  CHECK(chunkYs.back() == floorDiv(70, CHUNK_SIZE));

  for (size_t i = 1; i < chunkYs.size(); ++i)
    CHECK(chunkYs[i] == chunkYs[i - 1] + 1);
}

TEST_CASE("generated column has grass, dirt and stone layers")
{
  ChunkGenerator generator(1);
  Heightmap heightmap;
  heightmap.heights.fill(52);

  Chunk chunk = generator.generateChunk(0, 3, 0, heightmap);

  CHECK(chunk.getVoxel(4, 4, 4).type == BLOCK_GRASS);
  CHECK(chunk.getVoxel(4, 3, 4).type == BLOCK_DIRT);
  CHECK(chunk.getVoxel(4, 2, 4).type == BLOCK_DIRT);
  CHECK(chunk.getVoxel(4, 1, 4).type == BLOCK_STONE);
  CHECK(chunk.getVoxel(4, 0, 4).type == BLOCK_STONE);
  CHECK(chunk.getVoxel(4, 5, 4).type == BLOCK_AIR);
  CHECK(chunk.voxelCount == CHUNK_SIZE * CHUNK_SIZE * 5);
}

TEST_CASE("steep drops and high peaks are bare stone")
{
  ChunkGenerator generator(1);
  Heightmap heightmap;
  heightmap.heights.fill(52);
  heightmap.at(8, 8) = 57;

  Chunk chunk = generator.generateChunk(0, 3, 0, heightmap);

  CHECK(chunk.getVoxel(8, 9, 8).type == BLOCK_STONE);
  CHECK(chunk.getVoxel(8, 8, 8).type == BLOCK_STONE);
  CHECK(chunk.getVoxel(8, 7, 8).type == BLOCK_STONE);
  CHECK(chunk.getVoxel(7, 4, 8).type == BLOCK_GRASS);

  heightmap.heights.fill(ROCK_LINE + 10);
  Chunk peak = generator.generateChunk(0, 8, 0, heightmap);

  CHECK(peak.getVoxel(3, 12, 3).type == BLOCK_STONE);
  CHECK(peak.getVoxel(3, 13, 3).type == BLOCK_AIR);
}

TEST_CASE("coarse heightmap is deterministic and matches neighboring cells")
{
  ChunkGenerator a(5);
  ChunkGenerator b(5);

  for (int step : {2, 8, 32})
  {
    CAPTURE(step);

    for (int x = -1; x <= 1; ++x)
    {
      for (int z = -1; z <= 1; ++z)
      {
        Heightmap center = a.getCoarseHeightmap(x, z, step);
        Heightmap east = a.getCoarseHeightmap(x + 1, z, step);
        Heightmap north = a.getCoarseHeightmap(x, z + 1, step);

        CHECK(center.heights == b.getCoarseHeightmap(x, z, step).heights);

        for (int i = -1; i <= CHUNK_SIZE; ++i)
        {
          CHECK(center.at(CHUNK_SIZE, i) == east.at(0, i));
          CHECK(east.at(-1, i) == center.at(CHUNK_SIZE - 1, i));
          CHECK(center.at(i, CHUNK_SIZE) == north.at(i, 0));
          CHECK(north.at(i, -1) == center.at(i, CHUNK_SIZE - 1));
        }
      }
    }
  }
}

TEST_CASE("coarse top surfaces sit on the full resolution terrain")
{
  ChunkGenerator generator(99);

  for (int step : {8, 32})
  {
    CAPTURE(step);

    int totalError = 0;
    int samples = 0;

    for (auto [cellX, cellZ] : {std::pair{0, 0}, std::pair{5, 6}, std::pair{-4, -2}})
    {
      Heightmap heightmap = generator.getCoarseHeightmap(cellX, cellZ, step);

      for (int localX = 0; localX < CHUNK_SIZE; localX += 3)
      {
        for (int localZ = 0; localZ < CHUNK_SIZE; localZ += 3)
        {
          int worldX = cellX * CHUNK_SIZE * step + localX * step + step / 2;
          int worldZ = cellZ * CHUNK_SIZE * step + localZ * step + step / 2;
          int fineTop = generator.getWorldHeight(worldX, worldZ) + 1;
          int coarseTop = (heightmap.at(localX, localZ) + 1) * step;
          int error = coarseTop - fineTop;

          CHECK(std::abs(error) <= step / 2 + 12);
          totalError += error;
          samples++;
        }
      }
    }

    CHECK(std::abs(totalError / samples) <= step / 4 + (step >= 32 ? 2 : 0));
  }
}

TEST_CASE("coarse chunks keep the surface layers in base voxel units")
{
  ChunkGenerator generator(1);
  Heightmap heightmap;
  heightmap.heights.fill(20);

  Chunk chunk = generator.generateChunk(0, 1, 0, heightmap, 2);

  CHECK(chunk.getVoxel(4, 4, 4).type == BLOCK_GRASS);
  CHECK(chunk.getVoxel(4, 3, 4).type == BLOCK_DIRT);
  CHECK(chunk.getVoxel(4, 2, 4).type == BLOCK_STONE);
  CHECK(chunk.getVoxel(4, 5, 4).type == BLOCK_AIR);

  heightmap.heights.fill(70);
  Chunk peak = generator.generateChunk(0, 4, 0, heightmap, 2);

  CHECK(peak.getVoxel(3, 6, 3).type == BLOCK_STONE);
}
