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

  constexpr double TEMPERATURE_FREQUENCY = 0.00035;
  constexpr double HUMIDITY_FREQUENCY = 0.0004;
  constexpr int CLIMATE_OCTAVES = 2;
  constexpr double TEMPERATURE_OFFSET = 21000.31;
  constexpr double HUMIDITY_OFFSET = 23000.67;
  constexpr double CLIMATE_SCALE = 1.6;
  constexpr double JUNGLE_TEMPERATURE_LOW = 0.0;
  constexpr double JUNGLE_TEMPERATURE_HIGH = 0.12;
  constexpr double JUNGLE_HUMIDITY_LOW = 0.0;
  constexpr double JUNGLE_HUMIDITY_HIGH = 0.12;
  constexpr double JUNGLE_BASE_HEIGHT = 12.0;
  constexpr double JUNGLE_HILL_AMPLITUDE = 7.0;
  constexpr double JUNGLE_ROUND_FREQUENCY = 0.03;
  constexpr double JUNGLE_ROUND_AMPLITUDE = 5.0;
  constexpr double JUNGLE_ROUND_OFFSET = 25000.19;
  constexpr double JUNGLE_COAST_LOW = WATER_LEVEL - 2.0;
  constexpr double JUNGLE_COAST_HIGH = WATER_LEVEL + 10.0;
  constexpr double DESERT_TEMPERATURE_LOW = 0.0;
  constexpr double DESERT_TEMPERATURE_HIGH = 0.12;
  constexpr double DESERT_DRYNESS_LOW = 0.0;
  constexpr double DESERT_DRYNESS_HIGH = 0.12;
  constexpr double DESERT_BASE_HEIGHT = 9.0;
  constexpr double DESERT_HILL_AMPLITUDE = 2.0;
  constexpr double DESERT_DUNE_AMPLITUDE = 4.0;
  constexpr double DESERT_DUNE_FREQUENCY_ACROSS = 0.04;
  constexpr double DESERT_DUNE_FREQUENCY_ALONG = 0.012;
  constexpr double DESERT_DUNE_COS = 0.8776;
  constexpr double DESERT_DUNE_SIN = 0.4794;
  constexpr double DESERT_DUNE_OFFSET = 27000.53;
  constexpr double DESERT_EDGE_FREQUENCY = 0.17;
  constexpr double DESERT_EDGE_OFFSET = 29000.11;
  constexpr double BIOME_EDGE_AMPLITUDE = 0.15;
  constexpr double DESERT_EDGE_AMPLITUDE = BIOME_EDGE_AMPLITUDE;
  constexpr double DESERT_GROUND_WEIGHT = 0.5;
  constexpr double DESERT_TREE_CHECK_WEIGHT = 0.2;
  constexpr double DESERT_COLUMN_MIN_WEIGHT = DESERT_GROUND_WEIGHT - DESERT_EDGE_AMPLITUDE;
  constexpr double COLD_TEMPERATURE_LOW = 0.23;
  constexpr double COLD_TEMPERATURE_HIGH = 0.35;
  constexpr double COLD_BASE_HEIGHT = 10.0;
  constexpr double COLD_HILL_AMPLITUDE = 5.0;
  constexpr double SNOW_EDGE_FREQUENCY = 0.17;
  constexpr double SNOW_EDGE_OFFSET = 31000.77;
  constexpr double SNOW_GROUND_WEIGHT = 0.5;
  constexpr double SNOW_COLUMN_MIN_WEIGHT = SNOW_GROUND_WEIGHT - BIOME_EDGE_AMPLITUDE;
  constexpr double SNOW_LINE_FREQUENCY = 0.09;
  constexpr double SNOW_LINE_OFFSET = 35000.41;
  constexpr double ICE_EDGE_FREQUENCY = 0.23;
  constexpr double ICE_EDGE_OFFSET = 33000.29;
  constexpr double ICE_WEIGHT = 0.6;

  constexpr int DIRT_DEPTH = 3;

  constexpr double RIVER_FREQUENCY = 0.0009;
  constexpr int RIVER_OCTAVES = 2;
  constexpr double RIVER_OFFSET = 15000.43;
  constexpr double RIVER_WARP_FREQUENCY = 0.004;
  constexpr double RIVER_WARP_AMPLITUDE = 40.0;
  constexpr double RIVER_WARP_X_OFFSET = 17000.19;
  constexpr double RIVER_WARP_Z_OFFSET = 19000.77;
  constexpr double RIVER_MIN_GRADIENT = 0.0002;
  constexpr double RIVER_HALF_WIDTH = 7.0;
  constexpr double RIVER_BANK_WIDTH = 30.0;
  constexpr double RIVER_DEPTH = 4.0;
  constexpr double RIVER_HIGHLAND_START = 52.0;
  constexpr double RIVER_HIGHLAND_END = 95.0;
  constexpr double RIVER_HIGHLAND_RISE = 30.0;
  constexpr double RIVER_HIGHLAND_NARROWING = 0.6;
  constexpr double RIVER_HIGHLAND_BANK_NARROWING = 0.5;
  constexpr double RIVER_FADE_START = 0.7;
  constexpr double COAST_FLATTEN_RANGE = 6.0;
  constexpr double COAST_MIN_SLOPE = 0.5;

  constexpr int TREE_CELL_MARGIN = 1;
  constexpr int TREE_JITTER = TREE_CELL_SIZE - 2 * TREE_CELL_MARGIN;
  constexpr int TREE_CANOPY_EDGE = 3;
  constexpr int CACTUS_GAP = 1;
  constexpr uint32_t CACTUS_SALT = 3;
  constexpr uint32_t SPRUCE_SALT = 4;
  constexpr uint32_t TREE_SALT = 0x9e3779b9u;
  constexpr double FOREST_FREQUENCY = 0.006;
  constexpr double FOREST_OFFSET = 13000.61;
  constexpr double FOREST_EDGE_LOW = -0.2;
  constexpr double FOREST_EDGE_HIGH = 0.3;

  constexpr int GIANT_JITTER = GIANT_CELL_SIZE - 2 * GIANT_CELL_MARGIN;

  constexpr bool validShapes()
  {
    for (const TreeShape &shape : TREE_SHAPES)
    {
      if (shape.minCanopyRadius < 0 || shape.minCanopyRadius > shape.canopyRadius || shape.trunkWidth < 1 || shape.trunkHeightRange < 1)
        return false;
    }

    return true;
  }

  static_assert(TREE_JITTER > 0);
  static_assert(GIANT_JITTER > 0 && GIANT_JITTER <= 256);
  static_assert(GIANT_JITTER >= 2 * TREE_SHAPES[TREE_JUNGLE_GIANT].canopyRadius + TREE_SHAPES[TREE_JUNGLE_GIANT].trunkWidth);
  static_assert(validShapes());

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

  double shapeCoast(double height)
  {
    const double offset = height - WATER_LEVEL;
    const double distance = std::abs(offset);

    if (distance >= COAST_FLATTEN_RANGE)
      return height;

    return WATER_LEVEL + offset * (COAST_MIN_SLOPE + (1.0 - COAST_MIN_SLOPE) * smoothstep(0.0, COAST_FLATTEN_RANGE, distance));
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

int quantizeColumnTop(int height, int quantum)
{
  return quantum * floorDiv(height + 1 + quantum / 2, quantum);
}

int quantizeSurfaceTop(int height, int quantum)
{
  assert(WATER_LEVEL % quantum == 0);

  const int top = quantizeColumnTop(height, quantum);

  return height + 1 < WATER_LEVEL ? std::min(top, WATER_LEVEL - quantum) : top;
}

bool isRockyColumn(int coarseHeight, int drop, int step)
{
  return drop >= STEEP_DROP || coarseHeight * step >= ROCK_LINE;
}

class HeightSampler
{
private:
  const ChunkGenerator &generator;
  int firstLatticeX;
  int firstLatticeZ;
  int sizeX;
  int sizeZ;
  std::vector<double> bases;
  std::vector<uint8_t> hasBase;
  std::vector<ChunkGenerator::Gradient> gradients;
  std::vector<uint8_t> hasGradient;

  bool contains(int latticeX, int latticeZ) const
  {
    return latticeX >= firstLatticeX && latticeX < firstLatticeX + sizeX && latticeZ >= firstLatticeZ && latticeZ < firstLatticeZ + sizeZ;
  }

  size_t index(int latticeX, int latticeZ) const
  {
    return static_cast<size_t>(latticeX - firstLatticeX) * sizeZ + static_cast<size_t>(latticeZ - firstLatticeZ);
  }

  double base(int latticeX, int latticeZ)
  {
    if (!contains(latticeX, latticeZ))
      return generator.baseHeight(latticeX * GRADIENT_SPACING, latticeZ * GRADIENT_SPACING);

    const size_t i = index(latticeX, latticeZ);

    if (!hasBase[i])
    {
      bases[i] = generator.baseHeight(latticeX * GRADIENT_SPACING, latticeZ * GRADIENT_SPACING);
      hasBase[i] = 1;
    }

    return bases[i];
  }

  ChunkGenerator::Gradient gradient(int latticeX, int latticeZ)
  {
    if (!contains(latticeX, latticeZ))
      return generator.latticeGradient(latticeX, latticeZ);

    const size_t i = index(latticeX, latticeZ);

    if (!hasGradient[i])
    {
      gradients[i] = {
          centralDifference(base(latticeX - 1, latticeZ), base(latticeX + 1, latticeZ)),
          centralDifference(base(latticeX, latticeZ - 1), base(latticeX, latticeZ + 1)),
      };
      hasGradient[i] = 1;
    }

    return gradients[i];
  }

public:
  HeightSampler(const ChunkGenerator &g, int minX, int minZ, int maxX, int maxZ)
      : generator(g),
        firstLatticeX(floorDiv(minX, GRADIENT_SPACING) - 1),
        firstLatticeZ(floorDiv(minZ, GRADIENT_SPACING) - 1),
        sizeX(floorDiv(maxX, GRADIENT_SPACING) + 3 - firstLatticeX),
        sizeZ(floorDiv(maxZ, GRADIENT_SPACING) + 3 - firstLatticeZ)
  {
    const size_t count = static_cast<size_t>(sizeX) * sizeZ;

    bases.resize(count);
    hasBase.assign(count, 0);
    gradients.resize(count);
    hasGradient.assign(count, 0);
  }

  int height(int x, int z)
  {
    const int latticeX = floorDiv(x, GRADIENT_SPACING);
    const int latticeZ = floorDiv(z, GRADIENT_SPACING);

    const ChunkGenerator::Gradient interpolated = ChunkGenerator::interpolateGradient(
        gradient(latticeX, latticeZ),
        gradient(latticeX + 1, latticeZ),
        gradient(latticeX, latticeZ + 1),
        gradient(latticeX + 1, latticeZ + 1),
        floorMod(x, GRADIENT_SPACING),
        floorMod(z, GRADIENT_SPACING));

    return generator.finishHeight(x, z, generator.baseHeight(x, z), interpolated);
  }
};

BlockType getTreeBlock(const Tree &tree, int x, int y, int z)
{
  const int dx = x - tree.x;
  const int dz = z - tree.z;

  if (y < tree.y)
    return BLOCK_AIR;

  const TreeShape &shape = tree.shape();
  const int width = shape.trunkWidth;

  if (dx >= 0 && dx < width && dz >= 0 && dz < width && y <= tree.trunkTop())
    return shape.log;

  if (shape.leaves == BLOCK_AIR)
    return BLOCK_AIR;

  if (tree.type == TREE_SPRUCE)
  {
    const int layers = tree.trunkHeight - SPRUCE_BARE_TRUNK + 1;
    const int fromTip = tree.top() - y;

    if (y < tree.leafBottom() || fromTip < 0 || layers < 2)
      return BLOCK_AIR;

    const int ring = (fromTip * tree.canopyRadius + layers - 2) / (layers - 1);

    return dx * dx + dz * dz <= ring * ring + ring ? shape.leaves : BLOCK_AIR;
  }

  const int offsetX = dx < 0 ? dx : (dx >= width ? dx - (width - 1) : 0);
  const int offsetZ = dz < 0 ? dz : (dz >= width ? dz - (width - 1) : 0);
  const int dy = y - tree.trunkTop();
  const int distanceSquared = offsetX * offsetX + shape.verticalWeight * dy * dy + offsetZ * offsetZ;

  if (distanceSquared > tree.canopyRadiusSquared)
    return BLOCK_AIR;

  if (distanceSquared > tree.canopyRadiusSquared - TREE_CANOPY_EDGE &&
      (hashCell(dx * 16 + dy, dz, tree.seed) & 3u) == 0)
    return BLOCK_AIR;

  return shape.leaves;
}

void placeTrees(Chunk &chunk, const std::vector<Tree> &trees, int step)
{
  assert(step >= 1);

  const glm::ivec3 origin = chunk.pos * CHUNK_SIZE;
  const int cellVolume = step * step * step;

  auto write = [&chunk, step](const glm::ivec3 &local, BlockType type)
  {
    Voxel &voxel = chunk.getVoxel(local.x, local.y, local.z);
    const bool replaces = step == 1 ? (isLogBlock(type) && isLeafBlock(voxel.type)) : (isLeafBlock(type) && isLogBlock(voxel.type));

    if (voxel.type == BLOCK_AIR)
      ++chunk.voxelCount;
    else if (!replaces)
      return;

    voxel.type = static_cast<uint8_t>(type);
  };

  auto covered = [cellVolume](int count)
  {
    return count * TREE_COARSE_COVERAGE_DIVISOR >= cellVolume;
  };

  std::vector<glm::ivec2> counts;

  for (const Tree &tree : trees)
  {
    const glm::ivec3 low = {tree.x - tree.canopyRadius, tree.y, tree.z - tree.canopyRadius};
    const int reach = tree.canopyRadius + tree.trunkWidth() - 1;
    const glm::ivec3 high = {tree.x + reach, tree.top(), tree.z + reach};
    const glm::ivec3 firstCell = {floorDiv(low.x, step), floorDiv(low.y, step), floorDiv(low.z, step)};
    const glm::ivec3 cellCount = glm::ivec3(floorDiv(high.x, step), floorDiv(high.y, step), floorDiv(high.z, step)) - firstCell + 1;

    auto cellIndex = [&](const glm::ivec3 &cell)
    {
      const glm::ivec3 offset = cell - firstCell;

      return static_cast<size_t>((offset.x * cellCount.y + offset.y) * cellCount.z + offset.z);
    };

    counts.assign(static_cast<size_t>(cellCount.x * cellCount.y * cellCount.z), glm::ivec2(0));

    for (int x = low.x; x <= high.x; ++x)
    {
      for (int y = low.y; y <= high.y; ++y)
      {
        for (int z = low.z; z <= high.z; ++z)
        {
          const BlockType type = getTreeBlock(tree, x, y, z);

          if (type == BLOCK_AIR)
            continue;

          glm::ivec2 &count = counts[cellIndex({floorDiv(x, step), floorDiv(y, step), floorDiv(z, step)})];

          if (isLeafBlock(type))
            ++count.x;
          else
            ++count.y;
        }
      }
    }

    bool anyLeaves = false;
    bool anyLog = false;
    size_t densest = 0;

    for (size_t i = 0; i < counts.size(); ++i)
    {
      anyLeaves = anyLeaves || covered(counts[i].x);
      anyLog = anyLog || covered(counts[i].y);

      if (counts[i].x > counts[densest].x)
        densest = i;
    }

    std::optional<size_t> fallbackLog;

    if (tree.shape().leaves == BLOCK_AIR && !anyLog)
    {
      int bestCount = 0;

      for (int cellX = 0; cellX < cellCount.x; ++cellX)
      {
        for (int cellY = 0; cellY < cellCount.y; ++cellY)
        {
          for (int cellZ = 0; cellZ < cellCount.z; ++cellZ)
          {
            const glm::ivec3 cell = firstCell + glm::ivec3(cellX, cellY, cellZ);
            const glm::ivec3 local = cell - origin;

            if (glm::any(glm::lessThan(local, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(local, glm::ivec3(CHUNK_SIZE))))
              continue;

            const size_t index = cellIndex(cell);

            if (counts[index].y > bestCount && chunk.getVoxel(local.x, local.y, local.z).type == BLOCK_AIR)
            {
              bestCount = counts[index].y;
              fallbackLog = index;
            }
          }
        }
      }
    }

    for (int cellX = 0; cellX < cellCount.x; ++cellX)
    {
      for (int cellY = 0; cellY < cellCount.y; ++cellY)
      {
        for (int cellZ = 0; cellZ < cellCount.z; ++cellZ)
        {
          const glm::ivec3 cell = firstCell + glm::ivec3(cellX, cellY, cellZ);
          const glm::ivec3 local = cell - origin;

          if (glm::any(glm::lessThan(local, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(local, glm::ivec3(CHUNK_SIZE))))
            continue;

          const size_t index = cellIndex(cell);
          const glm::ivec2 &count = counts[index];

          if (covered(count.x) || (!anyLeaves && index == densest && count.x > 0))
            write(local, tree.shape().leaves);
          else if (covered(count.y) || index == fallbackLog)
            write(local, tree.shape().log);
        }
      }
    }
  }
}

ChunkGenerator::ChunkGenerator(uint32_t seed) : perlin(seed), gullySeed(seed), treeSeed(seed ^ TREE_SALT)
{
}

double ChunkGenerator::ridgedNoise(double x, double z, int octaves) const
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

double ChunkGenerator::baseHeight(int x, int z) const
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

  const double height = evaluateSpline(CONTINENTAL_HEIGHT_SPLINE, continental) +
                        hills * HILL_AMPLITUDE * evaluateSpline(HILL_SCALE_SPLINE, continental) +
                        ridges * mountainMask * RIDGE_AMPLITUDE;

  if (height <= JUNGLE_COAST_LOW)
    return height;

  const ClimateWeights weights = climateWeightsAt(x, z);

  if (weights.jungle > 0.0)
  {
    const double jungle = weights.jungle * smoothstep(JUNGLE_COAST_LOW, JUNGLE_COAST_HIGH, height);
    const double rounded = perlin.normalizedOctave2D(
        x * JUNGLE_ROUND_FREQUENCY + JUNGLE_ROUND_OFFSET,
        z * JUNGLE_ROUND_FREQUENCY + JUNGLE_ROUND_OFFSET,
        1);
    const double target = WATER_LEVEL + JUNGLE_BASE_HEIGHT + hills * JUNGLE_HILL_AMPLITUDE + rounded * JUNGLE_ROUND_AMPLITUDE;

    return height + (target - height) * jungle;
  }

  if (weights.desert > 0.0)
  {
    const double desert = weights.desert * smoothstep(JUNGLE_COAST_LOW, JUNGLE_COAST_HIGH, height);
    const double across = x * DESERT_DUNE_COS + z * DESERT_DUNE_SIN;
    const double along = z * DESERT_DUNE_COS - x * DESERT_DUNE_SIN;
    const double ridge = 1.0 - std::abs(perlin.noise2D(
                                   across * DESERT_DUNE_FREQUENCY_ACROSS + DESERT_DUNE_OFFSET,
                                   along * DESERT_DUNE_FREQUENCY_ALONG + DESERT_DUNE_OFFSET));
    const double target = WATER_LEVEL + DESERT_BASE_HEIGHT + hills * DESERT_HILL_AMPLITUDE + ridge * ridge * DESERT_DUNE_AMPLITUDE;

    return height + (target - height) * desert;
  }

  if (weights.cold > 0.0)
  {
    const double cold = weights.cold * smoothstep(JUNGLE_COAST_LOW, JUNGLE_COAST_HIGH, height);
    const double target = WATER_LEVEL + COLD_BASE_HEIGHT + hills * COLD_HILL_AMPLITUDE;

    return height + (target - height) * cold;
  }

  return height;
}

double ChunkGenerator::temperatureAt(int x, int z) const
{
  return std::clamp(
      perlin.normalizedOctave2D(
          x * TEMPERATURE_FREQUENCY + TEMPERATURE_OFFSET,
          z * TEMPERATURE_FREQUENCY + TEMPERATURE_OFFSET,
          CLIMATE_OCTAVES) *
          CLIMATE_SCALE,
      -1.0,
      1.0);
}

double ChunkGenerator::humidityAt(int x, int z) const
{
  return std::clamp(
      perlin.normalizedOctave2D(
          x * HUMIDITY_FREQUENCY + HUMIDITY_OFFSET,
          z * HUMIDITY_FREQUENCY + HUMIDITY_OFFSET,
          CLIMATE_OCTAVES) *
          CLIMATE_SCALE,
      -1.0,
      1.0);
}

static ClimateWeights climateWeightsFrom(double temperature, double humidity)
{
  return {
      .jungle = smoothstep(JUNGLE_TEMPERATURE_LOW, JUNGLE_TEMPERATURE_HIGH, temperature) *
                smoothstep(JUNGLE_HUMIDITY_LOW, JUNGLE_HUMIDITY_HIGH, humidity),
      .desert = smoothstep(DESERT_TEMPERATURE_LOW, DESERT_TEMPERATURE_HIGH, temperature) *
                smoothstep(DESERT_DRYNESS_LOW, DESERT_DRYNESS_HIGH, -humidity),
      .cold = smoothstep(COLD_TEMPERATURE_LOW, COLD_TEMPERATURE_HIGH, -temperature),
  };
}

ClimateWeights ChunkGenerator::climateWeightsAt(int x, int z) const
{
  const double temperature = temperatureAt(x, z);

  if (temperature <= std::min(JUNGLE_TEMPERATURE_LOW, DESERT_TEMPERATURE_LOW))
    return {0.0, 0.0, smoothstep(COLD_TEMPERATURE_LOW, COLD_TEMPERATURE_HIGH, -temperature)};

  return climateWeightsFrom(temperature, humidityAt(x, z));
}

Climate ChunkGenerator::getClimate(int x, int z) const
{
  const double temperature = temperatureAt(x, z);
  const double humidity = humidityAt(x, z);
  const ClimateWeights weights = climateWeightsFrom(temperature, humidity);

  return {
      .temperature = temperature,
      .humidity = humidity,
      .jungleWeight = weights.jungle,
      .desertWeight = weights.desert,
      .coldWeight = weights.cold,
  };
}

bool ChunkGenerator::isDesertColumn(int x, int z) const
{
  const double weight = climateWeightsAt(x, z).desert;

  if (weight <= DESERT_COLUMN_MIN_WEIGHT)
    return false;

  if (weight > DESERT_GROUND_WEIGHT + DESERT_EDGE_AMPLITUDE)
    return true;

  const double edge = perlin.noise2D(x * DESERT_EDGE_FREQUENCY + DESERT_EDGE_OFFSET, z * DESERT_EDGE_FREQUENCY + DESERT_EDGE_OFFSET);

  return weight + edge * DESERT_EDGE_AMPLITUDE > DESERT_GROUND_WEIGHT;
}

bool ChunkGenerator::isSnowColumn(int x, int z) const
{
  const double weight = smoothstep(COLD_TEMPERATURE_LOW, COLD_TEMPERATURE_HIGH, -temperatureAt(x, z));

  if (weight <= SNOW_COLUMN_MIN_WEIGHT)
    return false;

  if (weight > SNOW_GROUND_WEIGHT + BIOME_EDGE_AMPLITUDE)
    return true;

  const double edge = perlin.noise2D(x * SNOW_EDGE_FREQUENCY + SNOW_EDGE_OFFSET, z * SNOW_EDGE_FREQUENCY + SNOW_EDGE_OFFSET);

  return weight + edge * BIOME_EDGE_AMPLITUDE > SNOW_GROUND_WEIGHT;
}

bool ChunkGenerator::isSnowCapColumn(int coarseHeight, int drop, int step, int x, int z) const
{
  const int top = coarseHeight * step;

  if (drop >= STEEP_DROP || top <= SNOW_LINE - SNOW_LINE_JITTER)
    return false;

  if (top > SNOW_LINE + SNOW_LINE_JITTER)
    return true;

  const double jitter = std::clamp(perlin.noise2D(x * SNOW_LINE_FREQUENCY + SNOW_LINE_OFFSET, z * SNOW_LINE_FREQUENCY + SNOW_LINE_OFFSET), -1.0, 1.0);

  return top > SNOW_LINE + static_cast<int>(std::lround(jitter * SNOW_LINE_JITTER));
}

bool ChunkGenerator::isIceColumn(int x, int z) const
{
  const double weight = smoothstep(COLD_TEMPERATURE_LOW, COLD_TEMPERATURE_HIGH, -temperatureAt(x, z));

  if (weight <= ICE_WEIGHT - BIOME_EDGE_AMPLITUDE)
    return false;

  if (weight > ICE_WEIGHT + BIOME_EDGE_AMPLITUDE)
    return true;

  const double edge = perlin.noise2D(x * ICE_EDGE_FREQUENCY + ICE_EDGE_OFFSET, z * ICE_EDGE_FREQUENCY + ICE_EDGE_OFFSET);

  return weight + edge * BIOME_EDGE_AMPLITUDE > ICE_WEIGHT;
}

double ChunkGenerator::surfaceHeight(int x, int z, double base, const Gradient &gradient) const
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

  return height;
}

double ChunkGenerator::getRiverDistance(int x, int z) const
{
  const double warpX = perlin.noise2D(x * RIVER_WARP_FREQUENCY + RIVER_WARP_X_OFFSET, z * RIVER_WARP_FREQUENCY + RIVER_WARP_X_OFFSET);
  const double warpZ = perlin.noise2D(x * RIVER_WARP_FREQUENCY + RIVER_WARP_Z_OFFSET, z * RIVER_WARP_FREQUENCY + RIVER_WARP_Z_OFFSET);
  const double sampleX = x + warpX * RIVER_WARP_AMPLITUDE;
  const double sampleZ = z + warpZ * RIVER_WARP_AMPLITUDE;

  auto river = [this](double px, double pz)
  {
    return perlin.normalizedOctave2D(px * RIVER_FREQUENCY + RIVER_OFFSET, pz * RIVER_FREQUENCY + RIVER_OFFSET, RIVER_OCTAVES);
  };

  const double value = river(sampleX, sampleZ);
  const double gradientX = river(sampleX + 1.0, sampleZ) - value;
  const double gradientZ = river(sampleX, sampleZ + 1.0) - value;
  const double gradient = std::sqrt(gradientX * gradientX + gradientZ * gradientZ);

  return std::abs(value) / std::max(gradient, RIVER_MIN_GRADIENT);
}

double ChunkGenerator::riverValley(int x, int z, double base, double height) const
{
  const double highland = smoothstep(RIVER_HIGHLAND_START, RIVER_HIGHLAND_END, base);
  const double strength = 1.0 - smoothstep(RIVER_FADE_START, 1.0, highland);

  if (strength <= 0.0)
    return height;

  const double halfWidth = RIVER_HALF_WIDTH * (1.0 - RIVER_HIGHLAND_NARROWING * highland);
  const double bankWidth = RIVER_BANK_WIDTH * (1.0 - RIVER_HIGHLAND_BANK_NARROWING * highland);
  const double distance = getRiverDistance(x, z);

  if (distance >= halfWidth + bankWidth)
    return height;

  const double dryness = 1.0 - climateWeightsAt(x, z).desert;

  if (dryness <= 0.0)
    return height;

  const double bank = WATER_LEVEL + highland * RIVER_HIGHLAND_RISE;
  const double bed = bank - RIVER_DEPTH - 1.0;
  double valley;

  if (distance < halfWidth)
  {
    const double t = distance / halfWidth;
    valley = bed + (bank - bed) * t * t;
  }
  else
  {
    valley = bank + (height - bank) * smoothstep(0.0, bankWidth, distance - halfWidth);
  }

  return height + (std::min(height, valley) - height) * strength * dryness;
}

int ChunkGenerator::finishHeight(int x, int z, double base, const Gradient &gradient) const
{
  const double height = riverValley(x, z, base, shapeCoast(surfaceHeight(x, z, base, gradient)));

  return std::clamp(static_cast<int>(std::floor(height)), 1, MAX_WORLD_HEIGHT - 2);
}

double ChunkGenerator::forestCover(int x, int z) const
{
  const double forest = perlin.normalizedOctave2D(
      x * FOREST_FREQUENCY + FOREST_OFFSET,
      z * FOREST_FREQUENCY + FOREST_OFFSET,
      2);

  return smoothstep(FOREST_EDGE_LOW, FOREST_EDGE_HIGH, forest);
}

ChunkGenerator::Gradient ChunkGenerator::latticeGradient(int latticeX, int latticeZ) const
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

int ChunkGenerator::getWorldHeight(int x, int z) const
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

Heightmap ChunkGenerator::getHeightmap(int x, int z) const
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

Heightmap ChunkGenerator::getCoarseHeightmap(int cellX, int cellZ, int step) const
{
  assert(step >= 2);

  const int originX = cellX * CHUNK_SIZE * step + step / 2;
  const int originZ = cellZ * CHUNK_SIZE * step + step / 2;

  HeightSampler sampler(*this, originX - step, originZ - step, originX + CHUNK_SIZE * step, originZ + CHUNK_SIZE * step);
  Heightmap heightmap;

  for (int localX = -1; localX <= CHUNK_SIZE; ++localX)
  {
    for (int localZ = -1; localZ <= CHUNK_SIZE; ++localZ)
    {
      const int height = sampler.height(originX + localX * step, originZ + localZ * step);

      heightmap.at(localX, localZ) = quantizeSurfaceTop(height, step) / step - 1;
    }
  }

  return heightmap;
}

HeightfieldCell ChunkGenerator::getHeightfieldCell(int cellX, int cellZ, int step) const
{
  const int width = heightfieldColumnWidth(step);

  assert(width > HEIGHTFIELD_SAMPLE_OFFSET);

  const int size = CHUNK_SIZE * step;
  const int originX = cellX * size;
  const int originZ = cellZ * size;

  HeightSampler sampler(*this, originX - width, originZ - width, originX + size + width, originZ + size + width);
  HeightfieldCell cell;

  cell.columnWidth = width;
  cell.tops.resize(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE);
  cell.desert.resize(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE);
  cell.snow.resize(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE);
  cell.ice.resize(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE);
  cell.cap.resize(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE);

  for (int columnX = -1; columnX <= HEIGHTFIELD_COLUMNS; ++columnX)
  {
    for (int columnZ = -1; columnZ <= HEIGHTFIELD_COLUMNS; ++columnZ)
    {
      const int sampleX = originX + columnX * width + HEIGHTFIELD_SAMPLE_OFFSET;
      const int sampleZ = originZ + columnZ * width + HEIGHTFIELD_SAMPLE_OFFSET;
      const int height = sampler.height(sampleX, sampleZ);

      const int top = quantizeSurfaceTop(height, width);

      cell.tops[HeightfieldCell::index(columnX, columnZ)] = top;
      cell.desert[HeightfieldCell::index(columnX, columnZ)] = isDesertColumn(sampleX, sampleZ) ? 1 : 0;
      cell.snow[HeightfieldCell::index(columnX, columnZ)] = isSnowColumn(sampleX, sampleZ) ? 1 : 0;
      cell.ice[HeightfieldCell::index(columnX, columnZ)] = top < WATER_LEVEL && isIceColumn(sampleX, sampleZ) ? 1 : 0;
    }
  }

  for (int columnX = 0; columnX < HEIGHTFIELD_COLUMNS; ++columnX)
  {
    for (int columnZ = 0; columnZ < HEIGHTFIELD_COLUMNS; ++columnZ)
    {
      const int top = cell.top(columnX, columnZ);

      if (top <= SNOW_LINE - SNOW_LINE_JITTER)
        continue;

      const int drop = std::max({
          top - cell.top(columnX - 1, columnZ),
          top - cell.top(columnX + 1, columnZ),
          top - cell.top(columnX, columnZ - 1),
          top - cell.top(columnX, columnZ + 1),
      });

      cell.cap[HeightfieldCell::index(columnX, columnZ)] = isSnowCapColumn(top / width - 1, drop / width, width, originX + columnX * width + HEIGHTFIELD_SAMPLE_OFFSET, originZ + columnZ * width + HEIGHTFIELD_SAMPLE_OFFSET) ? 1 : 0;
    }
  }

  cell.trees = collectTrees(originX, originZ, size, 0, sampler);

  return cell;
}

static Tree makeTree(TreeType type, int x, int y, int z, uint32_t shapeHash)
{
  const TreeShape &shape = TREE_SHAPES[type];
  const int radius = shape.minCanopyRadius + static_cast<int>((shapeHash >> 16) % static_cast<uint32_t>(shape.canopyRadius - shape.minCanopyRadius + 1));

  return Tree{
      .x = x,
      .y = y,
      .z = z,
      .trunkHeight = shape.minTrunkHeight + static_cast<int>(shapeHash % static_cast<uint32_t>(shape.trunkHeightRange)),
      .canopyRadiusSquared = radius * radius + 1 + static_cast<int>((shapeHash >> 8) % static_cast<uint32_t>(std::max(1, 2 * radius))),
      .seed = shapeHash,
      .type = type,
      .canopyRadius = radius,
  };
}

static bool insideGiantReach(const std::vector<Tree> &giants, int x, int z, int gap = 0)
{
  for (const Tree &giant : giants)
  {
    const int reach = giant.canopyRadius + giant.trunkWidth() - 1;

    if (x >= giant.x - giant.canopyRadius - gap && x <= giant.x + reach + gap && z >= giant.z - giant.canopyRadius - gap && z <= giant.z + reach + gap)
      return true;
  }

  return false;
}

std::optional<Tree> ChunkGenerator::getGiantInCell(int cellX, int cellZ, const glm::ivec4 &bounds, HeightSampler &sampler) const
{
  const double jungleWeight = climateWeightsAt(cellX * GIANT_CELL_SIZE + GIANT_CELL_SIZE / 2, cellZ * GIANT_CELL_SIZE + GIANT_CELL_SIZE / 2).jungle;

  if (jungleWeight <= 0.0)
    return std::nullopt;

  const uint32_t placement = hashCell(cellX, cellZ, treeSeed + 16);

  if ((placement & 0xffffu) / 65536.0 >= jungleWeight * JUNGLE_GIANT_CHANCE)
    return std::nullopt;

  const uint32_t shape = hashCell(cellX, cellZ, treeSeed + 17);
  const int x = cellX * GIANT_CELL_SIZE + GIANT_CELL_MARGIN + static_cast<int>(((placement >> 16) & 0xffu) % GIANT_JITTER);
  const int z = cellZ * GIANT_CELL_SIZE + GIANT_CELL_MARGIN + static_cast<int>((placement >> 24) % GIANT_JITTER);

  if (x < bounds.x || x > bounds.y || z < bounds.z || z > bounds.w)
    return std::nullopt;

  const std::array<int, 4> trunk = {sampler.height(x, z), sampler.height(x + 1, z), sampler.height(x, z + 1), sampler.height(x + 1, z + 1)};
  const int highest = *std::max_element(trunk.begin(), trunk.end());
  const int lowest = *std::min_element(trunk.begin(), trunk.end());

  if (highest - lowest >= STEEP_DROP || highest >= ROCK_LINE || isSandColumnTop(lowest + 1))
    return std::nullopt;

  const std::array<int, 8> around = {
      sampler.height(x - 1, z),
      sampler.height(x - 1, z + 1),
      sampler.height(x + 2, z),
      sampler.height(x + 2, z + 1),
      sampler.height(x, z - 1),
      sampler.height(x + 1, z - 1),
      sampler.height(x, z + 2),
      sampler.height(x + 1, z + 2),
  };
  const int lowestAround = *std::min_element(around.begin(), around.end());

  if (highest - lowestAround >= STEEP_DROP)
    return std::nullopt;

  return makeTree(TREE_JUNGLE_GIANT, x, lowest + 1, z, shape);
}

glm::ivec2 ChunkGenerator::treePositionInCell(int cellX, int cellZ) const
{
  const uint32_t placement = hashCell(cellX, cellZ, treeSeed);

  return {
      cellX * TREE_CELL_SIZE + TREE_CELL_MARGIN + static_cast<int>(((placement >> 16) & 0xffu) % TREE_JITTER),
      cellZ * TREE_CELL_SIZE + TREE_CELL_MARGIN + static_cast<int>((placement >> 24) % TREE_JITTER),
  };
}

std::optional<TreeType> ChunkGenerator::treeTypeInCell(int cellX, int cellZ, ClimateWeights *outWeights) const
{
  const glm::ivec2 position = treePositionInCell(cellX, cellZ);
  const uint32_t placement = hashCell(cellX, cellZ, treeSeed);
  const uint32_t mix = hashCell(cellX, cellZ, treeSeed + 2);
  const ClimateWeights weights = climateWeightsAt(cellX * TREE_CELL_SIZE + TREE_CELL_SIZE / 2, cellZ * TREE_CELL_SIZE + TREE_CELL_SIZE / 2);
  const double jungleWeight = weights.jungle;

  if (outWeights)
    *outWeights = weights;

  const bool jungle = jungleWeight > 0.0 && (mix & 0xffffu) / 65536.0 < jungleWeight;
  const double roll = (placement & 0xffffu) / 65536.0;

  if (jungleWeight <= 0.0 && weights.desert > DESERT_COLUMN_MIN_WEIGHT && (hashCell(cellX, cellZ, treeSeed + CACTUS_SALT) & 0xffffu) / 65536.0 < weights.desert * CACTUS_CHANCE)
    return TREE_CACTUS;

  if (jungle)
  {
    const double density = TREE_MIN_DENSITY + (JUNGLE_TREE_DENSITY - TREE_MIN_DENSITY) * jungleWeight;

    if (roll < density)
      return TREE_JUNGLE;

    if ((mix >> 16) / 65536.0 < jungleWeight * JUNGLE_BUSH_CHANCE)
      return TREE_JUNGLE_BUSH;

    return std::nullopt;
  }

  const double forestDensity = TREE_MIN_DENSITY + (TREE_MAX_DENSITY - TREE_MIN_DENSITY) * forestCover(position.x, position.y);

  if (weights.cold > 0.0 && (hashCell(cellX, cellZ, treeSeed + SPRUCE_SALT) & 0xffffu) / 65536.0 < weights.cold)
  {
    if (roll < forestDensity + (SPRUCE_TREE_DENSITY - forestDensity) * weights.cold)
      return TREE_SPRUCE;

    return std::nullopt;
  }

  const double density = forestDensity * (1.0 - weights.desert);

  if (roll >= density)
    return std::nullopt;

  return TREE_OAK;
}

bool ChunkGenerator::cactusBlocked(int cellX, int cellZ, const glm::ivec2 &position) const
{
  for (int offsetX = -1; offsetX <= 1; ++offsetX)
  {
    for (int offsetZ = -1; offsetZ <= 1; ++offsetZ)
    {
      if (offsetX == 0 && offsetZ == 0)
        continue;

      const std::optional<TreeType> other = treeTypeInCell(cellX + offsetX, cellZ + offsetZ);

      if (!other || *other == TREE_CACTUS)
        continue;

      const TreeShape &shape = TREE_SHAPES[*other];
      const glm::ivec2 otherPosition = treePositionInCell(cellX + offsetX, cellZ + offsetZ);
      const int reach = shape.canopyRadius + shape.trunkWidth - 1;

      if (position.x >= otherPosition.x - shape.canopyRadius - CACTUS_GAP && position.x <= otherPosition.x + reach + CACTUS_GAP &&
          position.y >= otherPosition.y - shape.canopyRadius - CACTUS_GAP && position.y <= otherPosition.y + reach + CACTUS_GAP)
        return true;
    }
  }

  return false;
}

std::optional<Tree> ChunkGenerator::getTreeInCell(int cellX, int cellZ, HeightSampler &sampler, const std::vector<Tree> &giants) const
{
  const glm::ivec2 position = treePositionInCell(cellX, cellZ);
  const int x = position.x;
  const int z = position.y;

  if (insideGiantReach(giants, x, z))
    return std::nullopt;

  ClimateWeights weights{};
  const std::optional<TreeType> type = treeTypeInCell(cellX, cellZ, &weights);

  if (!type)
    return std::nullopt;

  const bool cactus = *type == TREE_CACTUS;

  const std::array<int, 5> heights = {sampler.height(x, z), sampler.height(x - 1, z), sampler.height(x + 1, z), sampler.height(x, z - 1), sampler.height(x, z + 1)};
  const int height = heights[0];
  const int drop = std::max({height - heights[1], height - heights[2], height - heights[3], height - heights[4]});

  if (drop >= STEEP_DROP || height >= ROCK_LINE || isSandColumnTop(height + 1))
    return std::nullopt;

  if (cactus)
  {
    if (!isDesertColumn(x, z) || insideGiantReach(giants, x, z, CACTUS_GAP) || cactusBlocked(cellX, cellZ, position))
      return std::nullopt;
  }
  else if (weights.desert > DESERT_TREE_CHECK_WEIGHT && isDesertColumn(x, z))
  {
    return std::nullopt;
  }
  else if (*type != TREE_SPRUCE && weights.cold > SNOW_COLUMN_MIN_WEIGHT && isSnowColumn(x, z))
  {
    return std::nullopt;
  }

  return makeTree(*type, x, height + 1, z, hashCell(cellX, cellZ, treeSeed + 1));
}

std::vector<Tree> ChunkGenerator::collectTrees(int minX, int minZ, int size, int margin) const
{
  HeightSampler sampler(*this, minX - margin - 1, minZ - margin - 1, minX + size + margin, minZ + size + margin);

  return collectTrees(minX, minZ, size, margin, sampler);
}

std::vector<Tree> ChunkGenerator::collectTrees(int minX, int minZ, int size, int margin, HeightSampler &sampler) const
{
  const int lowX = minX - margin;
  const int lowZ = minZ - margin;
  const int highX = minX + size - 1 + margin;
  const int highZ = minZ + size - 1 + margin;

  auto wanted = [&](const Tree &tree)
  {
    const int reach = tree.canopyRadius + tree.trunkWidth() - 1;

    return tree.x >= lowX && tree.x <= highX && tree.z >= lowZ && tree.z <= highZ &&
           tree.x - tree.canopyRadius < minX + size && tree.x + reach >= minX &&
           tree.z - tree.canopyRadius < minZ + size && tree.z + reach >= minZ;
  };

  constexpr int giantSearch = TREE_MAX_CANOPY_RADIUS + CACTUS_GAP;
  const glm::ivec4 giantBounds = {lowX - giantSearch, highX + giantSearch, lowZ - giantSearch, highZ + giantSearch};
  std::vector<Tree> giants;

  for (int cellX = floorDiv(lowX - giantSearch, GIANT_CELL_SIZE); cellX <= floorDiv(highX + giantSearch, GIANT_CELL_SIZE); ++cellX)
  {
    for (int cellZ = floorDiv(lowZ - giantSearch, GIANT_CELL_SIZE); cellZ <= floorDiv(highZ + giantSearch, GIANT_CELL_SIZE); ++cellZ)
    {
      std::optional<Tree> giant = getGiantInCell(cellX, cellZ, giantBounds, sampler);

      if (giant)
        giants.push_back(*giant);
    }
  }

  std::vector<Tree> trees;

  for (int cellX = floorDiv(lowX, TREE_CELL_SIZE); cellX <= floorDiv(highX, TREE_CELL_SIZE); ++cellX)
  {
    for (int cellZ = floorDiv(lowZ, TREE_CELL_SIZE); cellZ <= floorDiv(highZ, TREE_CELL_SIZE); ++cellZ)
    {
      const int jitterMinX = cellX * TREE_CELL_SIZE + TREE_CELL_MARGIN;
      const int jitterMinZ = cellZ * TREE_CELL_SIZE + TREE_CELL_MARGIN;

      if (jitterMinX + TREE_JITTER - 1 < lowX || jitterMinX > highX ||
          jitterMinZ + TREE_JITTER - 1 < lowZ || jitterMinZ > highZ)
        continue;

      std::optional<Tree> tree = getTreeInCell(cellX, cellZ, sampler, giants);

      if (tree && wanted(*tree))
        trees.push_back(*tree);
    }
  }

  for (const Tree &giant : giants)
  {
    if (wanted(giant))
      trees.push_back(giant);
  }

  return trees;
}

std::vector<Tree> ChunkGenerator::getTrees(int chunkX, int chunkZ) const
{
  return collectTrees(chunkX * CHUNK_SIZE, chunkZ * CHUNK_SIZE, CHUNK_SIZE, TREE_MAX_CANOPY_RADIUS);
}

std::vector<Tree> ChunkGenerator::getCoarseTrees(int cellX, int cellZ, int step) const
{
  if (step > TREE_MAX_COARSE_STEP)
    return {};

  const int size = CHUNK_SIZE * step;

  return collectTrees(cellX * size, cellZ * size, size, TREE_MAX_CANOPY_RADIUS);
}

std::vector<int> ChunkGenerator::getRenderChunksYs(const Heightmap &heightmap, const std::vector<Tree> &trees, int step) const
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

  for (const Tree &tree : trees)
    highest = std::max(highest, floorDiv(tree.top(), step));

  if (isWaterCell(lowest + 1, step))
    highest = std::max(highest, waterTopCell(step));

  std::vector<int> chunkYs;

  for (int y = floorDiv(lowest, CHUNK_SIZE); y <= floorDiv(highest, CHUNK_SIZE); ++y)
    chunkYs.push_back(y);

  return chunkYs;
}

Chunk ChunkGenerator::generateChunk(int chunkX, int chunkY, int chunkZ, const Heightmap &heightmap, int step) const
{
  Chunk chunk;

  chunk.isMeshed = false;
  chunk.voxelCount = 0;
  chunk.pos = {chunkX, chunkY, chunkZ};

  int chunkBottom = chunkY * CHUNK_SIZE;
  const int iceCell = waterTopCell(step);
  const bool holdsIceCell = floorDiv(iceCell, CHUNK_SIZE) == chunkY;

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

      bool rocky = isRockyColumn(worldHeight, drop, step);
      const bool cap = worldHeight * step > SNOW_LINE - SNOW_LINE_JITTER && isSnowCapColumn(worldHeight, drop, step, chunkX * CHUNK_SIZE * step + step / 2 + localX * step, chunkZ * CHUNK_SIZE * step + step / 2 + localZ * step);
      const bool desert = !rocky && isDesertColumn(chunkX * CHUNK_SIZE * step + step / 2 + localX * step, chunkZ * CHUNK_SIZE * step + step / 2 + localZ * step);
      const bool beach = isSandColumnTop((worldHeight + 1) * step);
      const bool snow = !rocky && !desert && !beach && isSnowColumn(chunkX * CHUNK_SIZE * step + step / 2 + localX * step, chunkZ * CHUNK_SIZE * step + step / 2 + localZ * step);
      const BlockType surface = desert || beach ? BLOCK_SAND : snow ? BLOCK_SNOW : BLOCK_GRASS;
      const BlockType subsurface = desert ? BLOCK_SAND : BLOCK_DIRT;
      const bool frozen = holdsIceCell && worldHeight < iceCell && isIceColumn(chunkX * CHUNK_SIZE * step + step / 2 + localX * step, chunkZ * CHUNK_SIZE * step + step / 2 + localZ * step);

      for (int localY = 0; localY < CHUNK_SIZE; ++localY)
      {
        int worldY = chunkBottom + localY;

        Voxel &voxel = chunk.getVoxel(localX, localY, localZ);

        if (worldY > worldHeight)
        {
          voxel.type = !isWaterCell(worldY, step) ? BLOCK_AIR : frozen && worldY == iceCell ? BLOCK_ICE
                                                                                         : BLOCK_WATER;

          if (voxel.type != BLOCK_AIR)
            ++chunk.voxelCount;

          continue;
        }

        if (cap)
          voxel.type = (worldHeight - worldY) * step < SNOW_DEPTH ? BLOCK_SNOW_CAP : BLOCK_STONE;
        else if (rocky || (worldHeight - worldY) * step >= DIRT_DEPTH)
          voxel.type = BLOCK_STONE;
        else if (worldY == worldHeight)
          voxel.type = surface;
        else
          voxel.type = subsurface;

        ++chunk.voxelCount;
      }
    }
  }

  return chunk;
}
