#ifndef CHUNK_GENERATOR_HPP
#define CHUNK_GENERATOR_HPP

#include <optional>
#include <perlin_noise.hpp>
#include <core/chunk.hpp>
#include <core/block.hpp>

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

constexpr int WATER_LEVEL = 32;
constexpr int BEACH_HEIGHT = 2;
constexpr int ROCK_LINE = 130;
constexpr int SNOW_LINE = 155;
constexpr int SNOW_LINE_JITTER = 6;
constexpr int SNOW_DEPTH = 3;
constexpr int STEEP_DROP = 2;
constexpr int HEIGHTFIELD_COLUMNS = 32;
constexpr int HEIGHTFIELD_SAMPLE_OFFSET = 2;
constexpr int HEIGHTFIELD_GRID_SIZE = HEIGHTFIELD_COLUMNS + 2;

int quantizeColumnTop(int height, int quantum);
int quantizeSurfaceTop(int height, int quantum);
bool isRockyColumn(int coarseHeight, int drop, int step);

constexpr bool isSandColumnTop(int top)
{
  return top <= WATER_LEVEL + BEACH_HEIGHT;
}

constexpr bool isWaterCell(int y, int step)
{
  return (y + 1) * step <= WATER_LEVEL;
}

constexpr int waterTopCell(int step)
{
  return WATER_LEVEL / step - 1;
}

constexpr int heightfieldColumnWidth(int step)
{
  return CHUNK_SIZE * step / HEIGHTFIELD_COLUMNS;
}

constexpr int TREE_CELL_SIZE = 7;
constexpr double TREE_MIN_DENSITY = 0.04;
constexpr double TREE_MAX_DENSITY = 0.6;
constexpr int TREE_CANOPY_RADIUS = 2;
constexpr int TREE_MAX_COARSE_STEP = 4;
constexpr int TREE_COARSE_COVERAGE_DIVISOR = 4;

constexpr int GIANT_CELL_SIZE = 4 * TREE_CELL_SIZE;
constexpr int GIANT_CELL_MARGIN = 7;
constexpr double JUNGLE_TREE_DENSITY = 0.9;
constexpr double JUNGLE_BUSH_CHANCE = 0.8;
constexpr double JUNGLE_GIANT_CHANCE = 0.5;
constexpr double CACTUS_CHANCE = 0.5;
constexpr double SPRUCE_TREE_DENSITY = 0.7;
constexpr int SPRUCE_BARE_TRUNK = 2;

enum TreeType : uint8_t
{
  TREE_OAK = 0,
  TREE_JUNGLE,
  TREE_JUNGLE_GIANT,
  TREE_JUNGLE_BUSH,
  TREE_CACTUS,
  TREE_SPRUCE,
  TREE_TYPE_COUNT
};

struct TreeShape
{
  int canopyRadius;
  BlockType log;
  BlockType leaves;
  int trunkWidth;
  int minTrunkHeight;
  int trunkHeightRange;
  int minCanopyRadius;
  int verticalWeight;
};

constexpr std::array<TreeShape, TREE_TYPE_COUNT> TREE_SHAPES = {{
    {TREE_CANOPY_RADIUS, BLOCK_OAK_LOG, BLOCK_OAK_LEAVES, 1, 4, 3, TREE_CANOPY_RADIUS, 1},
    {3, BLOCK_JUNGLE_LOG, BLOCK_JUNGLE_LEAVES, 1, 8, 7, 3, 1},
    {6, BLOCK_JUNGLE_LOG, BLOCK_JUNGLE_LEAVES, 2, 18, 11, 5, 2},
    {2, BLOCK_JUNGLE_LOG, BLOCK_JUNGLE_LEAVES, 1, 1, 2, 1, 1},
    {0, BLOCK_CACTUS, BLOCK_AIR, 1, 2, 5, 0, 1},
    {3, BLOCK_SPRUCE_LOG, BLOCK_SPRUCE_LEAVES, 1, 7, 6, 2, 1},
}};

constexpr int maxTreeCanopyRadius()
{
  int radius = 0;

  for (const TreeShape &shape : TREE_SHAPES)
  {
    const int reach = shape.canopyRadius + shape.trunkWidth - 1;
    radius = reach > radius ? reach : radius;
  }

  return radius;
}

constexpr int TREE_MAX_CANOPY_RADIUS = maxTreeCanopyRadius();

static_assert(GIANT_CELL_MARGIN >= TREE_MAX_CANOPY_RADIUS);
static_assert(GIANT_CELL_SIZE > 2 * GIANT_CELL_MARGIN);

struct Tree
{
  int x;
  int y;
  int z;
  int trunkHeight;
  int canopyRadiusSquared;
  uint32_t seed;
  TreeType type = TREE_OAK;
  int canopyRadius = TREE_CANOPY_RADIUS;

  bool operator==(const Tree &other) const = default;

  const TreeShape &shape() const { return TREE_SHAPES[type]; }
  int trunkTop() const { return y + trunkHeight - 1; }
  int trunkWidth() const { return shape().trunkWidth; }
  int canopyHeight() const
  {
    if (type == TREE_SPRUCE)
      return 1;

    int height = 0;

    while (height < canopyRadius && (height + 1) * (height + 1) * shape().verticalWeight <= canopyRadiusSquared)
      ++height;

    return height;
  }
  int top() const { return trunkTop() + canopyHeight(); }
  int leafBottom() const { return type == TREE_SPRUCE ? y + SPRUCE_BARE_TRUNK : trunkTop() - canopyHeight(); }
};

struct HeightfieldCell
{
  int columnWidth = 0;
  std::vector<int> tops;
  std::vector<uint8_t> desert;
  std::vector<uint8_t> snow;
  std::vector<uint8_t> ice;
  std::vector<uint8_t> cap;
  std::vector<Tree> trees;

  static constexpr int index(int columnX, int columnZ) { return (columnX + 1) * HEIGHTFIELD_GRID_SIZE + (columnZ + 1); }

  int top(int columnX, int columnZ) const { return tops[index(columnX, columnZ)]; }
  bool isDesert(int columnX, int columnZ) const { return !desert.empty() && desert[index(columnX, columnZ)] != 0; }
  bool isSnow(int columnX, int columnZ) const { return !snow.empty() && snow[index(columnX, columnZ)] != 0; }
  bool isIce(int columnX, int columnZ) const { return !ice.empty() && ice[index(columnX, columnZ)] != 0; }
  bool isCap(int columnX, int columnZ) const { return !cap.empty() && cap[index(columnX, columnZ)] != 0; }
};

BlockType getTreeBlock(const Tree &tree, int x, int y, int z);
void placeTrees(Chunk &chunk, const std::vector<Tree> &trees, int step = 1);

struct Climate
{
  double temperature;
  double humidity;
  double jungleWeight;
  double desertWeight;
  double coldWeight;
};

struct ClimateWeights
{
  double jungle;
  double desert;
  double cold;
};

constexpr double BIOME_JUNGLE_WEIGHT = 0.5;
constexpr double BIOME_DESERT_WEIGHT = 0.5;
constexpr double BIOME_COLD_WEIGHT = 0.5;

enum class Biome
{
  Plains,
  Jungle,
  Desert,
  SnowyTaiga,
};

inline Biome biomeOf(const Climate &climate)
{
  if (climate.jungleWeight > BIOME_JUNGLE_WEIGHT)
    return Biome::Jungle;

  if (climate.desertWeight > BIOME_DESERT_WEIGHT)
    return Biome::Desert;

  return climate.coldWeight > BIOME_COLD_WEIGHT ? Biome::SnowyTaiga : Biome::Plains;
}

inline const char *biomeName(Biome biome)
{
  switch (biome)
  {
  case Biome::Jungle:
    return "Jungle";
  case Biome::Desert:
    return "Desert";
  case Biome::SnowyTaiga:
    return "Snowy Taiga";
  default:
    return "Plains/Forest";
  }
}

class HeightSampler;

class ChunkGenerator
{
private:
  friend class HeightSampler;

  struct Gradient
  {
    double x;
    double z;
  };

  siv::PerlinNoise perlin;
  uint32_t gullySeed;
  uint32_t treeSeed;

  double ridgedNoise(double x, double z, int octaves) const;
  double temperatureAt(int x, int z) const;
  double humidityAt(int x, int z) const;
  ClimateWeights climateWeightsAt(int x, int z) const;
  double baseHeight(int x, int z) const;
  Gradient latticeGradient(int latticeX, int latticeZ) const;
  static Gradient interpolateGradient(
      const Gradient &g00,
      const Gradient &g10,
      const Gradient &g01,
      const Gradient &g11,
      int offsetX,
      int offsetZ);
  double surfaceHeight(int x, int z, double base, const Gradient &gradient) const;
  double riverValley(int x, int z, double base, double height) const;
  int finishHeight(int x, int z, double base, const Gradient &gradient) const;
  double forestCover(int x, int z) const;
  std::optional<Tree> getGiantInCell(int cellX, int cellZ, const glm::ivec4 &bounds, HeightSampler &sampler) const;
  glm::ivec2 treePositionInCell(int cellX, int cellZ) const;
  std::optional<TreeType> treeTypeInCell(int cellX, int cellZ, ClimateWeights *outWeights = nullptr) const;
  bool cactusBlocked(int cellX, int cellZ, const glm::ivec2 &position) const;
  std::optional<Tree> getTreeInCell(int cellX, int cellZ, HeightSampler &sampler, const std::vector<Tree> &giants) const;
  std::vector<Tree> collectTrees(int minX, int minZ, int size, int margin) const;
  std::vector<Tree> collectTrees(int minX, int minZ, int size, int margin, HeightSampler &sampler) const;

public:
  ChunkGenerator(uint32_t seed);

  Climate getClimate(int x, int z) const;
  bool isDesertColumn(int x, int z) const;
  bool isSnowColumn(int x, int z) const;
  bool isSnowCapColumn(int coarseHeight, int drop, int step, int x, int z) const;
  bool isIceColumn(int x, int z) const;
  int getWorldHeight(int x, int z) const;
  double getRiverDistance(int x, int z) const;
  Heightmap getHeightmap(int x, int z) const;
  Heightmap getCoarseHeightmap(int cellX, int cellZ, int step) const;
  HeightfieldCell getHeightfieldCell(int cellX, int cellZ, int step) const;
  std::vector<Tree> getTrees(int chunkX, int chunkZ) const;
  std::vector<Tree> getCoarseTrees(int cellX, int cellZ, int step) const;
  std::vector<int> getRenderChunksYs(const Heightmap &heightmap, const std::vector<Tree> &trees = {}, int step = 1) const;
  Chunk generateChunk(int x, int y, int z, const Heightmap &heightmap, int step = 1) const;
};

#endif // CHUNK_GENERATOR_HPP
