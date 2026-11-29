#include <core/chunk_generator.hpp>
#include <core/voxel.hpp>
#include <core/block.hpp>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>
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
  constexpr double DETAIL_SLOPE_DAMPING = 4.0;
  constexpr double RIDGE_EXPONENT = 1.4;

  constexpr double EROSION_CELL_SIZE = 40.0;
  constexpr int EROSION_OCTAVES = 2;
  constexpr double EROSION_DEPTH = 6.0;
  constexpr double EROSION_GAIN = 0.5;
  constexpr double EROSION_BEND = 0.5;
  constexpr double EROSION_BIAS = 0.5;
  constexpr double EROSION_SLOPE_MIN = 0.05;
  constexpr double EROSION_SLOPE_MAX = 0.9;
  constexpr double GULLY_JITTER = 0.8;
  constexpr double GULLY_RADIUS_SQUARED = 1.2;
  constexpr double GULLY_MIN_WEIGHT = 0.25;
  constexpr int GRADIENT_SPACING = 6;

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

  struct GullySample
  {
    double height;
    double gradientX;
    double gradientZ;
  };

  double smoothstep(double edge0, double edge1, double x)
  {
    double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);

    return t * t * (3.0 - 2.0 * t);
  }

  double centralDifference(double before, double after)
  {
    return (after - before) / (2.0 * GRADIENT_SPACING);
  }

  uint32_t hashCell(int x, int z, uint32_t salt)
  {
    uint32_t hash = static_cast<uint32_t>(x) * 0x8da6b343u ^
                    static_cast<uint32_t>(z) * 0xd8163841u ^
                    salt * 0xcb1ab31fu;

    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;

    return hash;
  }

  GullySample gullyNoise(double x, double z, double directionX, double directionZ, uint32_t salt)
  {
    double cellX = std::floor(x);
    double cellZ = std::floor(z);
    double fractionX = x - cellX;
    double fractionZ = z - cellZ;
    int baseCellX = static_cast<int>(cellX);
    int baseCellZ = static_cast<int>(cellZ);

    double heightSum = 0.0;
    double gradientXSum = 0.0;
    double gradientZSum = 0.0;
    double weightSum = 0.0;

    for (int i = -1; i <= 1; ++i)
    {
      for (int j = -1; j <= 1; ++j)
      {
        uint32_t hash = hashCell(baseCellX + i, baseCellZ + j, salt);
        double jitterX = ((hash & 0xffffu) / 65535.0 - 0.5) * GULLY_JITTER;
        double jitterZ = ((hash >> 16) / 65535.0 - 0.5) * GULLY_JITTER;
        double offsetX = fractionX - (i + 0.5 + jitterX);
        double offsetZ = fractionZ - (j + 0.5 + jitterZ);
        double distanceSquared = offsetX * offsetX + offsetZ * offsetZ;

        if (distanceSquared >= GULLY_RADIUS_SQUARED)
          continue;

        double falloff = 1.0 - distanceSquared / GULLY_RADIUS_SQUARED;
        double weight = falloff * falloff * falloff;
        double phase = (offsetX * directionX + offsetZ * directionZ) * 2.0 * std::numbers::pi;
        double phaseSlope = -std::sin(phase) * weight * 2.0 * std::numbers::pi;

        heightSum += std::cos(phase) * weight;
        gradientXSum += phaseSlope * directionX;
        gradientZSum += phaseSlope * directionZ;
        weightSum += weight;
      }
    }

    double normalization = std::max(weightSum, GULLY_MIN_WEIGHT);

    return {heightSum / normalization, gradientXSum / normalization, gradientZSum / normalization};
  }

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

ChunkGenerator::ChunkGenerator(uint32_t seed) : perlin(seed), gullySeed(seed)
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

double ChunkGenerator::baseHeight(int x, int z)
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
    double ridgeNoise = ridgedNoise(
        (x + warpX * RIDGE_WARP_AMPLITUDE) * RIDGE_FREQUENCY + RIDGE_OFFSET,
        (z + warpZ * RIDGE_WARP_AMPLITUDE) * RIDGE_FREQUENCY + RIDGE_OFFSET,
        5);

    ridges = std::pow(ridgeNoise, RIDGE_EXPONENT);
  }

  return evaluateSpline(CONTINENTAL_HEIGHT_SPLINE, continental) +
         hills * HILL_AMPLITUDE * evaluateSpline(HILL_SCALE_SPLINE, continental) +
         ridges * mountainMask * RIDGE_AMPLITUDE;
}

int ChunkGenerator::finishHeight(int x, int z, double base, const Gradient &gradient)
{
  double slope = std::sqrt(gradient.x * gradient.x + gradient.z * gradient.z);
  double height = base;
  double erosionMask = smoothstep(EROSION_SLOPE_MIN, EROSION_SLOPE_MAX, slope);

  if (erosionMask > 0.0)
  {
    double slopeDirectionX = gradient.x / slope;
    double slopeDirectionZ = gradient.z / slope;
    double bendX = 0.0;
    double bendZ = 0.0;
    double depth = EROSION_DEPTH;
    double frequency = 1.0 / EROSION_CELL_SIZE;
    double erosion = 0.0;

    for (int octave = 0; octave < EROSION_OCTAVES; ++octave)
    {
      double directionX = slopeDirectionX + bendX * EROSION_BEND;
      double directionZ = slopeDirectionZ + bendZ * EROSION_BEND;
      double length = std::sqrt(directionX * directionX + directionZ * directionZ);

      if (length > 0.0)
      {
        directionX /= length;
        directionZ /= length;
      }

      GullySample gully = gullyNoise(
          x * frequency,
          z * frequency,
          -directionZ,
          directionX,
          gullySeed + static_cast<uint32_t>(octave));

      erosion += (gully.height - EROSION_BIAS) * depth;
      bendX += gully.gradientX * depth / EROSION_DEPTH;
      bendZ += gully.gradientZ * depth / EROSION_DEPTH;
      depth *= EROSION_GAIN;
      frequency *= 2.0;
    }

    height += erosion * erosionMask;
  }

  double detail = perlin.normalizedOctave2D(
      x * DETAIL_FREQUENCY + DETAIL_OFFSET,
      z * DETAIL_FREQUENCY + DETAIL_OFFSET,
      2);

  height += detail * DETAIL_AMPLITUDE / (1.0 + slope * slope * DETAIL_SLOPE_DAMPING);

  return std::clamp(static_cast<int>(std::floor(height)), 1, MAX_WORLD_HEIGHT - 2);
}

ChunkGenerator::Gradient ChunkGenerator::latticeGradient(int latticeX, int latticeZ)
{
  int worldX = latticeX * GRADIENT_SPACING;
  int worldZ = latticeZ * GRADIENT_SPACING;

  return {
      centralDifference(baseHeight(worldX - GRADIENT_SPACING, worldZ), baseHeight(worldX + GRADIENT_SPACING, worldZ)),
      centralDifference(baseHeight(worldX, worldZ - GRADIENT_SPACING), baseHeight(worldX, worldZ + GRADIENT_SPACING)),
  };
}

ChunkGenerator::Gradient ChunkGenerator::interpolateGradient(
    const Gradient &g00,
    const Gradient &g10,
    const Gradient &g01,
    const Gradient &g11,
    int offsetX,
    int offsetZ)
{
  double tx = static_cast<double>(offsetX) / GRADIENT_SPACING;
  double tz = static_cast<double>(offsetZ) / GRADIENT_SPACING;

  double nearX = g00.x + (g10.x - g00.x) * tx;
  double nearZ = g00.z + (g10.z - g00.z) * tx;
  double farX = g01.x + (g11.x - g01.x) * tx;
  double farZ = g01.z + (g11.z - g01.z) * tx;

  return {nearX + (farX - nearX) * tz, nearZ + (farZ - nearZ) * tz};
}

int ChunkGenerator::getWorldHeight(int x, int z)
{
  int latticeX = floorDiv(x, GRADIENT_SPACING);
  int latticeZ = floorDiv(z, GRADIENT_SPACING);

  Gradient gradient = interpolateGradient(
      latticeGradient(latticeX, latticeZ),
      latticeGradient(latticeX + 1, latticeZ),
      latticeGradient(latticeX, latticeZ + 1),
      latticeGradient(latticeX + 1, latticeZ + 1),
      floorMod(x, GRADIENT_SPACING),
      floorMod(z, GRADIENT_SPACING));

  return finishHeight(x, z, baseHeight(x, z), gradient);
}

Heightmap ChunkGenerator::getHeightmap(int x, int z)
{
  constexpr int GRADIENT_LATTICE_SIZE = (CHUNK_SIZE + 1) / GRADIENT_SPACING + 3;
  constexpr int BASE_LATTICE_SIZE = GRADIENT_LATTICE_SIZE + 2;

  int originX = x * CHUNK_SIZE;
  int originZ = z * CHUNK_SIZE;
  int firstLatticeX = floorDiv(originX - 1, GRADIENT_SPACING);
  int firstLatticeZ = floorDiv(originZ - 1, GRADIENT_SPACING);
  int latticeCountX = floorDiv(originX + CHUNK_SIZE, GRADIENT_SPACING) + 2 - firstLatticeX;
  int latticeCountZ = floorDiv(originZ + CHUNK_SIZE, GRADIENT_SPACING) + 2 - firstLatticeZ;

  assert(latticeCountX <= GRADIENT_LATTICE_SIZE && latticeCountZ <= GRADIENT_LATTICE_SIZE);

  std::array<double, BASE_LATTICE_SIZE * BASE_LATTICE_SIZE> baseLattice;
  std::array<Gradient, GRADIENT_LATTICE_SIZE * GRADIENT_LATTICE_SIZE> gradientLattice;

  auto baseAt = [&baseLattice](int i, int j) -> double &
  {
    return baseLattice[(i + 1) * BASE_LATTICE_SIZE + (j + 1)];
  };

  auto gradientAt = [&gradientLattice](int i, int j) -> Gradient &
  {
    return gradientLattice[i * GRADIENT_LATTICE_SIZE + j];
  };

  for (int i = -1; i <= latticeCountX; ++i)
  {
    for (int j = -1; j <= latticeCountZ; ++j)
    {
      baseAt(i, j) = baseHeight(
          (firstLatticeX + i) * GRADIENT_SPACING,
          (firstLatticeZ + j) * GRADIENT_SPACING);
    }
  }

  for (int i = 0; i < latticeCountX; ++i)
  {
    for (int j = 0; j < latticeCountZ; ++j)
    {
      gradientAt(i, j) = {
          centralDifference(baseAt(i - 1, j), baseAt(i + 1, j)),
          centralDifference(baseAt(i, j - 1), baseAt(i, j + 1)),
      };
    }
  }

  Heightmap heightmap;

  for (int localX = -1; localX <= CHUNK_SIZE; ++localX)
  {
    for (int localZ = -1; localZ <= CHUNK_SIZE; ++localZ)
    {
      int worldX = originX + localX;
      int worldZ = originZ + localZ;
      int i = floorDiv(worldX, GRADIENT_SPACING) - firstLatticeX;
      int j = floorDiv(worldZ, GRADIENT_SPACING) - firstLatticeZ;

      Gradient gradient = interpolateGradient(
          gradientAt(i, j),
          gradientAt(i + 1, j),
          gradientAt(i, j + 1),
          gradientAt(i + 1, j + 1),
          floorMod(worldX, GRADIENT_SPACING),
          floorMod(worldZ, GRADIENT_SPACING));

      heightmap.at(localX, localZ) = finishHeight(worldX, worldZ, baseHeight(worldX, worldZ), gradient);
    }
  }

  return heightmap;
}

Heightmap ChunkGenerator::getCoarseHeightmap(int cellX, int cellZ, int step)
{
  assert(step >= 2);

  constexpr int BASE_SIZE = HEIGHTMAP_SIZE + 2;

  int originX = cellX * CHUNK_SIZE * step + step / 2;
  int originZ = cellZ * CHUNK_SIZE * step + step / 2;

  std::array<double, BASE_SIZE * BASE_SIZE> baseGrid;

  auto baseAt = [&baseGrid](int localX, int localZ) -> double &
  {
    return baseGrid[(localX + 2) * BASE_SIZE + (localZ + 2)];
  };

  for (int localX = -2; localX <= CHUNK_SIZE + 1; ++localX)
  {
    for (int localZ = -2; localZ <= CHUNK_SIZE + 1; ++localZ)
      baseAt(localX, localZ) = baseHeight(originX + localX * step, originZ + localZ * step);
  }

  Heightmap heightmap;

  for (int localX = -1; localX <= CHUNK_SIZE; ++localX)
  {
    for (int localZ = -1; localZ <= CHUNK_SIZE; ++localZ)
    {
      Gradient gradient{
          (baseAt(localX + 1, localZ) - baseAt(localX - 1, localZ)) / (2.0 * step),
          (baseAt(localX, localZ + 1) - baseAt(localX, localZ - 1)) / (2.0 * step),
      };

      int height = finishHeight(originX + localX * step, originZ + localZ * step, baseAt(localX, localZ), gradient);

      heightmap.at(localX, localZ) = floorDiv(height + 1 + step / 2, step) - 1;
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

Chunk ChunkGenerator::generateChunk(int chunkX, int chunkY, int chunkZ, const Heightmap &heightmap, int step)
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

      bool rocky = drop >= STEEP_DROP || worldHeight * step >= ROCK_LINE;

      for (int localY = 0; localY < CHUNK_SIZE; ++localY)
      {
        int worldY = chunkBottom + localY;

        Voxel &voxel = chunk.getVoxel(localX, localY, localZ);

        if (worldY > worldHeight)
        {
          voxel.type = BLOCK_AIR;
          continue;
        }

        if (rocky || (worldHeight - worldY) * step >= DIRT_DEPTH)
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
