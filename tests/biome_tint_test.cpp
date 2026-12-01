#include <doctest.h>
#include <core/biome_tint.hpp>

TEST_CASE("packBiomeCorners packs one byte per corner in order")
{
  const uint32_t packed = packBiomeCorners(0.0, 1.0, 0.5, 0.25);

  CHECK((packed & 255u) == 0);
  CHECK(((packed >> 8) & 255u) == 255);
  CHECK(((packed >> 16) & 255u) == 128);
  CHECK(((packed >> 24) & 255u) == 64);
}

TEST_CASE("packBiomeCorners clamps and rounds to nearest")
{
  const uint32_t packed = packBiomeCorners(-0.5, 2.0, 1.0 / 255.0, 0.5 / 255.0 + 0.001);

  CHECK(unpackBiomeCorner(packed, 0) == 0.0f);
  CHECK(unpackBiomeCorner(packed, 1) == 1.0f);
  CHECK(((packed >> 16) & 255u) == 1);
  CHECK(((packed >> 24) & 255u) == 1);
}

TEST_CASE("unpackBiomeCorner round trips every byte value")
{
  for (uint32_t value = 0; value <= BIOME_WEIGHT_MAX; value++)
  {
    const uint32_t packed = packBiomeCorners(value / 255.0, 0.0, 0.0, value / 255.0);

    CHECK(((packed >> 0) & 255u) == value);
    CHECK(((packed >> 24) & 255u) == value);
    CHECK(unpackBiomeCorner(packed, 0) == doctest::Approx(value / 255.0f));
  }
}

TEST_CASE("biomeCornersForKey packs the cold weight into its own channel")
{
  ChunkGenerator generator(1234);
  const ChunkMeshKey key = makeChunkMeshKey({3, 0, -2}, 0);
  const BiomeCorners corners = biomeCornersForKey(generator, key);
  const int x0 = key.x * CHUNK_SIZE;
  const int z0 = key.z * CHUNK_SIZE;

  CHECK(corners[BIOME_CHANNEL_COLD] == packBiomeCorners(
                                           generator.getClimate(x0, z0).coldWeight,
                                           generator.getClimate(x0 + CHUNK_SIZE, z0).coldWeight,
                                           generator.getClimate(x0, z0 + CHUNK_SIZE).coldWeight,
                                           generator.getClimate(x0 + CHUNK_SIZE, z0 + CHUNK_SIZE).coldWeight));
}

TEST_CASE("adjacent mesh keys share corner weights on their common edge")
{
  ChunkGenerator generator(1234);

  for (int level = 0; level <= 3; level++)
  {
    for (int x = -3; x <= 3; x++)
    {
      for (int z = -3; z <= 3; z++)
      {
        const BiomeCorners west = biomeCornersForKey(generator, makeChunkMeshKey({x, 0, z}, level));
        const BiomeCorners east = biomeCornersForKey(generator, makeChunkMeshKey({x + 1, 0, z}, level));
        const BiomeCorners north = biomeCornersForKey(generator, makeChunkMeshKey({x, 0, z + 1}, level));
        const uint32_t w = west[BIOME_CHANNEL_JUNGLE];

        CHECK(((w >> 8) & 255u) == (east[BIOME_CHANNEL_JUNGLE] & 255u));
        CHECK(((w >> 24) & 255u) == ((east[BIOME_CHANNEL_JUNGLE] >> 16) & 255u));
        CHECK(((w >> 16) & 255u) == (north[BIOME_CHANNEL_JUNGLE] & 255u));
        CHECK(((w >> 24) & 255u) == ((north[BIOME_CHANNEL_JUNGLE] >> 8) & 255u));
      }
    }
  }
}
