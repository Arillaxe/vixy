#include <core/chunk_generator.hpp>
#include <core/voxel.hpp>
#include <core/block.hpp>
#include <algorithm>
#include <cmath>
#include <core/math.hpp>

namespace
{
  constexpr int MAX_WORLD_HEIGHT = 256;

  constexpr double WARP_FREQUENCY = 0.003;
  constexpr double WARP_AMPLITUDE = 60.0;
  constexpr double CONTINENTAL_FREQUENCY = 0.001;
  constexpr double CONTINENTAL_SCALE = 2.5;
  constexpr double HILL_FREQUENCY = 0.008;
  constexpr double HILL_AMPLITUDE = 7.0;
  constexpr double RIDGE_FREQUENCY = 0.0035;
  constexpr double RIDGE_AMPLITUDE = 100.0;
  constexpr double RIDGE_WARP_AMPLITUDE = 20.0;
  constexpr double RIDGE_SHARPNESS = 1.6;
  constexpr double DETAIL_FREQUENCY = 0.04;
  constexpr double DETAIL_AMPLITUDE = 1.5;

  constexpr double WARP_X_OFFSET_X = 1000.37;
  constexpr double WARP_X_OFFSET_Z = 2000.71;
  constexpr double WARP_Z_OFFSET_X = 5000.13;
  constexpr double WARP_Z_OFFSET_Z = 3000.59;
  constexpr double HILL_OFFSET = 7000.29;
  constexpr double RIDGE_OFFSET = 9000.83;
  constexpr double DETAIL_OFFSET = 11000.47;

  constexpr int DIRT_DEPTH = 3;
  constexpr int STEEP_DROP = 2;
  constexpr int ROCK_LINE = 130;

  struct SplinePoint
  {
    double x;
    double y;
  };

  constexpr std::array<SplinePoint, 7> CONTINENTAL_HEIGHT_SPLINE = {{
      {-1.00, 14.0},
      {-0.50, 26.0},
      {-0.15, 40.0},
      {0.15, 46.0},
      {0.35, 54.0},
      {0.60, 80.0},
      {1.00, 100.0},
  }};

  constexpr std::array<SplinePoint, 4> MOUNTAIN_MASK_SPLINE = {{
      {0.05, 0.0},
      {0.35, 0.7},
      {0.60, 1.0},
      {1.00, 1.0},
  }};

  constexpr std::array<SplinePoint, 4> HILL_SCALE_SPLINE = {{
      {-1.00, 0.3},
      {-0.15, 0.6},
      {0.30, 0.8},
      {1.00, 0.3},
  }};

  template <size_t N>
  double evaluateSpline(const std::array<SplinePoint, N> &points, double x)
  {
    if (x <= points.front().x)
      return points.front().y;

    for (size_t i = 1; i < N; ++i)
    {
      if (x <= points[i].x)
      {
        const SplinePoint &a = points[i - 1];
        const SplinePoint &b = points[i];
        double t = (x - a.x) / (b.x - a.x);

        return a.y + (b.y - a.y) * t;
      }
    }

    return points.back().y;
  }
}

ChunkGenerator::ChunkGenerator(uint32_t seed) : perlin(seed)
{
}

double ChunkGenerator::ridgedNoise(double x, double z, int octaves)
{
  double sum = 0.0;
  double amplitudeSum = 0.0;
  double amplitude = 1.0;
  double frequency = 1.0;
  double weight = 1.0;

  for (int i = 0; i < octaves; ++i)
  {
    double ridge = 1.0 - std::min(1.0, std::abs(perlin.noise2D(x * frequency, z * frequency)) * RIDGE_SHARPNESS);
    ridge *= ridge;
    ridge *= weight;
    weight = std::clamp(ridge * 2.0, 0.0, 1.0);

    sum += ridge * amplitude;
    amplitudeSum += amplitude;
    amplitude *= 0.5;
    frequency *= 2.0;
  }

  return sum / amplitudeSum;
}

int ChunkGenerator::getWorldHeight(int x, int z)
{
  double warpX = perlin.normalizedOctave2D(
      x * WARP_FREQUENCY + WARP_X_OFFSET_X,
      z * WARP_FREQUENCY + WARP_X_OFFSET_Z,
      3);
  double warpZ = perlin.normalizedOctave2D(
      x * WARP_FREQUENCY + WARP_Z_OFFSET_X,
      z * WARP_FREQUENCY + WARP_Z_OFFSET_Z,
      3);

  double sampleX = x + warpX * WARP_AMPLITUDE;
  double sampleZ = z + warpZ * WARP_AMPLITUDE;

  double continental = std::clamp(
      perlin.normalizedOctave2D(
          sampleX * CONTINENTAL_FREQUENCY,
          sampleZ * CONTINENTAL_FREQUENCY,
          5) *
          CONTINENTAL_SCALE,
      -1.0,
      1.0);

  double hills = perlin.normalizedOctave2D(
      sampleX * HILL_FREQUENCY + HILL_OFFSET,
      sampleZ * HILL_FREQUENCY + HILL_OFFSET,
      4);

  double mountainMask = evaluateSpline(MOUNTAIN_MASK_SPLINE, continental);
  double ridges = 0.0;

  if (mountainMask > 0.0)
  {
    ridges = ridgedNoise(
        (x + warpX * RIDGE_WARP_AMPLITUDE) * RIDGE_FREQUENCY + RIDGE_OFFSET,
        (z + warpZ * RIDGE_WARP_AMPLITUDE) * RIDGE_FREQUENCY + RIDGE_OFFSET,
        5);
  }

  double detail = perlin.normalizedOctave2D(
      x * DETAIL_FREQUENCY + DETAIL_OFFSET,
      z * DETAIL_FREQUENCY + DETAIL_OFFSET,
      2);

  double height = evaluateSpline(CONTINENTAL_HEIGHT_SPLINE, continental) +
                  hills * HILL_AMPLITUDE * evaluateSpline(HILL_SCALE_SPLINE, continental) +
                  ridges * mountainMask * RIDGE_AMPLITUDE +
                  detail * DETAIL_AMPLITUDE;

  return std::clamp(static_cast<int>(std::floor(height)), 1, MAX_WORLD_HEIGHT - 2);
}

Heightmap ChunkGenerator::getHeightmap(int x, int z)
{
  Heightmap heightmap;

  for (int localX = -1; localX <= CHUNK_SIZE; ++localX)
  {
    for (int localZ = -1; localZ <= CHUNK_SIZE; ++localZ)
    {
      int worldX = x * CHUNK_SIZE + localX;
      int worldZ = z * CHUNK_SIZE + localZ;

      heightmap.at(localX, localZ) = getWorldHeight(worldX, worldZ);
    }
  }

  return heightmap;
}

std::vector<int> ChunkGenerator::getRenderChunksYs(const Heightmap &heightmap)
{
  int lowest = heightmap.at(0, 0);
  int highest = lowest;

  for (int localX = 0; localX < CHUNK_SIZE; ++localX)
  {
    for (int localZ = 0; localZ < CHUNK_SIZE; ++localZ)
    {
      int height = heightmap.at(localX, localZ);
      lowest = std::min(lowest, height);
      highest = std::max(highest, height);
    }
  }

  for (int i = 0; i < CHUNK_SIZE; ++i)
  {
    lowest = std::min(lowest, heightmap.at(-1, i));
    lowest = std::min(lowest, heightmap.at(CHUNK_SIZE, i));
    lowest = std::min(lowest, heightmap.at(i, -1));
    lowest = std::min(lowest, heightmap.at(i, CHUNK_SIZE));
  }

  std::vector<int> chunkYs;

  for (int y = floorDiv(lowest, CHUNK_SIZE); y <= floorDiv(highest, CHUNK_SIZE); ++y)
    chunkYs.push_back(y);

  return chunkYs;
}

Chunk ChunkGenerator::generateChunk(int chunkX, int chunkY, int chunkZ, const Heightmap &heightmap)
{
  Chunk chunk;

  chunk.isMeshed = false;
  chunk.voxelCount = 0;
  chunk.pos = {chunkX, chunkY, chunkZ};

  int chunkBottom = chunkY * CHUNK_SIZE;

  for (int localX = 0; localX < CHUNK_SIZE; ++localX)
  {
    for (int localZ = 0; localZ < CHUNK_SIZE; ++localZ)
    {
      int worldHeight = heightmap.at(localX, localZ);

      int drop = std::max({
          worldHeight - heightmap.at(localX - 1, localZ),
          worldHeight - heightmap.at(localX + 1, localZ),
          worldHeight - heightmap.at(localX, localZ - 1),
          worldHeight - heightmap.at(localX, localZ + 1),
      });

      bool rocky = drop >= STEEP_DROP || worldHeight >= ROCK_LINE;

      for (int localY = 0; localY < CHUNK_SIZE; ++localY)
      {
        int worldY = chunkBottom + localY;

        Voxel &voxel = chunk.getVoxel(localX, localY, localZ);

        if (worldY > worldHeight)
        {
          voxel.type = BLOCK_AIR;
          continue;
        }

        if (rocky || worldY <= worldHeight - DIRT_DEPTH)
          voxel.type = BLOCK_STONE;
        else if (worldY == worldHeight)
          voxel.type = BLOCK_GRASS;
        else
          voxel.type = BLOCK_DIRT;

        ++chunk.voxelCount;
      }
    }
  }

  return chunk;
}
