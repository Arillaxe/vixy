#ifndef BIOME_TINT_HPP
#define BIOME_TINT_HPP

#include <array>
#include <cstdint>
#include <core/chunk_generator.hpp>
#include <core/chunk_mesh.hpp>

constexpr int BIOME_CHANNEL_COUNT = 3;
constexpr int BIOME_CHANNEL_JUNGLE = 0;
constexpr int BIOME_CHANNEL_DESERT = 1;
constexpr int BIOME_CHANNEL_COLD = 2;
constexpr uint32_t BIOME_WEIGHT_MAX = 255;

using BiomeCorners = std::array<uint32_t, BIOME_CHANNEL_COUNT>;

inline uint32_t quantizeBiomeWeight(double weight)
{
  if (!(weight > 0.0))
    return 0;

  if (weight >= 1.0)
    return BIOME_WEIGHT_MAX;

  return static_cast<uint32_t>(weight * BIOME_WEIGHT_MAX + 0.5);
}

inline uint32_t packBiomeCorners(double w00, double w10, double w01, double w11)
{
  return quantizeBiomeWeight(w00) | quantizeBiomeWeight(w10) << 8 | quantizeBiomeWeight(w01) << 16 | quantizeBiomeWeight(w11) << 24;
}

inline float unpackBiomeCorner(uint32_t corners, int corner)
{
  return static_cast<float>((corners >> (corner * 8)) & BIOME_WEIGHT_MAX) / BIOME_WEIGHT_MAX;
}

inline BiomeCorners biomeCornersForKey(const ChunkGenerator &generator, const ChunkMeshKey &key)
{
  const int extent = CHUNK_SIZE << key.w;
  const int x0 = key.x * extent;
  const int z0 = key.z * extent;
  const int x1 = x0 + extent;
  const int z1 = z0 + extent;

  const Climate c00 = generator.getClimate(x0, z0);
  const Climate c10 = generator.getClimate(x1, z0);
  const Climate c01 = generator.getClimate(x0, z1);
  const Climate c11 = generator.getClimate(x1, z1);

  return {
      packBiomeCorners(c00.jungleWeight, c10.jungleWeight, c01.jungleWeight, c11.jungleWeight),
      packBiomeCorners(c00.desertWeight, c10.desertWeight, c01.desertWeight, c11.desertWeight),
      packBiomeCorners(c00.coldWeight, c10.coldWeight, c01.coldWeight, c11.coldWeight),
  };
}

#endif // BIOME_TINT_HPP
