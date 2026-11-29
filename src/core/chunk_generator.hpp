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
  siv::PerlinNoise perlin;

  double ridgedNoise(double x, double z, int octaves);

public:
  ChunkGenerator(uint32_t seed);

  int getWorldHeight(int x, int z);
  Heightmap getHeightmap(int x, int z);
  std::vector<int> getRenderChunksYs(const Heightmap &heightmap);
  Chunk generateChunk(int x, int y, int z, const Heightmap &heightmap);
};

#endif // CHUNK_GENERATOR_HPP
