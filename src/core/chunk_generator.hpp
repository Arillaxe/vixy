#ifndef CHUNK_GENERATOR_HPP
#define CHUNK_GENERATOR_HPP

#include <perlin_noise.hpp>
#include <core/chunk.hpp>

constexpr int HEIGHTMAP_SIZE = CHUNK_SIZE + 2;

struct Heightmap
{
  std::array<int, HEIGHTMAP_SIZE * HEIGHTMAP_SIZE> heights;

  int &at(int localX, int localZ)
  {
    return heights[(localX + 1) * HEIGHTMAP_SIZE + (localZ + 1)];
  }

  int at(int localX, int localZ) const
  {
    return heights[(localX + 1) * HEIGHTMAP_SIZE + (localZ + 1)];
  }
};

class ChunkGenerator
{
private:
  struct Gradient
  {
    double x;
    double z;
  };

  siv::PerlinNoise perlin;
  uint32_t gullySeed;

  double ridgedNoise(double x, double z, int octaves);
  double baseHeight(int x, int z);
  Gradient latticeGradient(int latticeX, int latticeZ);
  static Gradient interpolateGradient(
      const Gradient &g00,
      const Gradient &g10,
      const Gradient &g01,
      const Gradient &g11,
      int offsetX,
      int offsetZ);
  int finishHeight(int x, int z, double base, const Gradient &gradient);

public:
  ChunkGenerator(uint32_t seed);

  int getWorldHeight(int x, int z);
  Heightmap getHeightmap(int x, int z);
  Heightmap getCoarseHeightmap(int cellX, int cellZ, int step);
  std::vector<int> getRenderChunksYs(const Heightmap &heightmap);
  Chunk generateChunk(int x, int y, int z, const Heightmap &heightmap, int step = 1);
};

#endif // CHUNK_GENERATOR_HPP
