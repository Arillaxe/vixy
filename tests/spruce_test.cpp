#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <renderer/vertex.hpp>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace
{
constexpr uint32_t WORLD_SEED = 123456u;
constexpr int WINDOW_CHUNKS = 8;
constexpr int WINDOW_SIZE = WINDOW_CHUNKS * CHUNK_SIZE;
constexpr int SEARCH_RADIUS = 8000;
constexpr int SEARCH_STEP = 16;

struct Window
{
  int chunkX;
  int chunkZ;
};

const ChunkGenerator &generator()
{
  static const ChunkGenerator instance(WORLD_SEED);
  return instance;
}

bool allCold(int minX, int minZ, double weight)
{
  for (int x = minX; x <= minX + WINDOW_SIZE; x += SEARCH_STEP)
  {
    for (int z = minZ; z <= minZ + WINDOW_SIZE; z += SEARCH_STEP)
    {
      if (generator().getClimate(x, z).coldWeight < weight)
        return false;
    }
  }

  return true;
}

const Window &deepCold()
{
  static const std::vector<Window> windows = []
  {
    std::vector<Window> found;

    for (int radius = 0; radius <= SEARCH_RADIUS && found.empty(); radius += WINDOW_SIZE)
    {
      for (int x = -radius; x <= radius && found.empty(); x += WINDOW_SIZE)
      {
        for (int z = -radius; z <= radius && found.empty(); z += WINDOW_SIZE)
        {
          if ((std::abs(x) == radius || std::abs(z) == radius) && allCold(x, z, 0.95))
            found.push_back({floorDiv(x, CHUNK_SIZE), floorDiv(z, CHUNK_SIZE)});
        }
      }
    }

    return found;
  }();

  REQUIRE(!windows.empty());

  return windows.front();
}

std::vector<Tree> windowTrees(const Window &window)
{
  std::map<std::pair<int, int>, Tree> unique;

  for (int chunkX = window.chunkX; chunkX < window.chunkX + WINDOW_CHUNKS; ++chunkX)
  {
    for (int chunkZ = window.chunkZ; chunkZ < window.chunkZ + WINDOW_CHUNKS; ++chunkZ)
    {
      for (const Tree &tree : generator().getTrees(chunkX, chunkZ))
        unique.emplace(std::make_pair(tree.x, tree.z), tree);
    }
  }

  std::vector<Tree> trees;

  for (const auto &entry : unique)
    trees.push_back(entry.second);

  return trees;
}

std::vector<Tree> spruces(const std::vector<Tree> &trees)
{
  std::vector<Tree> result;

  for (const Tree &tree : trees)
  {
    if (tree.type == TREE_SPRUCE)
      result.push_back(tree);
  }

  return result;
}

Chunk makeAirChunk(int x, int y, int z)
{
  Chunk chunk;
  chunk.pos = {x, y, z};
  chunk.voxels.fill(Voxel{BLOCK_AIR});
  return chunk;
}

int ringRadius(const Tree &tree, int y)
{
  int radius = -1;

  for (int dx = -TREE_MAX_CANOPY_RADIUS - 1; dx <= TREE_MAX_CANOPY_RADIUS + 1; ++dx)
  {
    for (int dz = -TREE_MAX_CANOPY_RADIUS - 1; dz <= TREE_MAX_CANOPY_RADIUS + 1; ++dz)
    {
      if (getTreeBlock(tree, tree.x + dx, y, tree.z + dz) == BLOCK_SPRUCE_LEAVES)
        radius = std::max(radius, std::max(std::abs(dx), std::abs(dz)));
    }
  }

  return radius;
}
}

TEST_CASE("spruce blocks are a log and cutout leaves with their own textures")
{
  CHECK(isLogBlock(BLOCK_SPRUCE_LOG));
  CHECK(isLeafBlock(BLOCK_SPRUCE_LEAVES));
  CHECK_FALSE(isOpaqueBlock(BLOCK_SPRUCE_LEAVES));
  CHECK(isOpaqueBlock(BLOCK_SPRUCE_LOG));
  CHECK(isCutoutTexture(BLOCK_TEXTURE_SPRUCE_LEAVES));
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_SPRUCE_LOG].side == BLOCK_TEXTURE_SPRUCE_LOG);
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_SPRUCE_LOG].top == BLOCK_TEXTURE_SPRUCE_LOG_TOP);
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_SPRUCE_LOG].bottom == BLOCK_TEXTURE_SPRUCE_LOG_TOP);
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_SPRUCE_LEAVES].side == BLOCK_TEXTURE_SPRUCE_LEAVES);
  CHECK(std::string(BLOCK_TEXTURE_PATHS[BLOCK_TEXTURE_SPRUCE_LOG]) == "textures/spruce log.png");
  CHECK(std::string(BLOCK_TEXTURE_PATHS[BLOCK_TEXTURE_SPRUCE_LOG_TOP]) == "textures/spruce log top.png");
  CHECK(std::string(BLOCK_TEXTURE_PATHS[BLOCK_TEXTURE_SPRUCE_LEAVES]) == "textures/spruce leaves.png");
}

TEST_CASE("a spruce is a tapered cone with a single leaf block on the tip")
{
  for (int height = 7; height <= 12; ++height)
  {
    for (int radius = 2; radius <= 3; ++radius)
    {
      CAPTURE(height);
      CAPTURE(radius);
      const Tree tree{.x = 5, .y = 40, .z = -9, .trunkHeight = height, .canopyRadiusSquared = 1, .seed = 1, .type = TREE_SPRUCE, .canopyRadius = radius};
      int previous = 1000;

      CHECK(tree.top() == tree.trunkTop() + 1);
      CHECK(getTreeBlock(tree, tree.x, tree.top(), tree.z) == BLOCK_SPRUCE_LEAVES);
      CHECK(getTreeBlock(tree, tree.x, tree.top() + 1, tree.z) == BLOCK_AIR);
      CHECK(getTreeBlock(tree, tree.x, tree.y, tree.z) == BLOCK_SPRUCE_LOG);
      CHECK(getTreeBlock(tree, tree.x, tree.trunkTop(), tree.z) == BLOCK_SPRUCE_LOG);
      CHECK(ringRadius(tree, tree.y) == -1);
      CHECK(ringRadius(tree, tree.y + SPRUCE_BARE_TRUNK - 1) == -1);
      CHECK(ringRadius(tree, tree.top()) == 0);
      CHECK(ringRadius(tree, tree.y + SPRUCE_BARE_TRUNK) == radius);

      for (int y = tree.y + SPRUCE_BARE_TRUNK; y <= tree.top(); ++y)
      {
        const int ring = ringRadius(tree, y);

        CHECK(ring >= 0);
        CHECK(ring <= tree.canopyRadius);
        CHECK(ring <= TREE_MAX_CANOPY_RADIUS);
        CHECK(ring <= previous);
        previous = ring;
      }
    }
  }

  const Tree wide{.x = 0, .y = 0, .z = 0, .trunkHeight = 9, .canopyRadiusSquared = 1, .seed = 1, .type = TREE_SPRUCE, .canopyRadius = 3};
  int lowerRingVoxels = 0;
  int upperRingVoxels = 0;

  for (int dx = -3; dx <= 3; ++dx)
  {
    for (int dz = -3; dz <= 3; ++dz)
    {
      lowerRingVoxels += getTreeBlock(wide, dx, SPRUCE_BARE_TRUNK, dz) == BLOCK_SPRUCE_LEAVES;
      upperRingVoxels += getTreeBlock(wide, dx, wide.top() - 2, dz) == BLOCK_SPRUCE_LEAVES;
    }
  }

  CHECK(lowerRingVoxels > upperRingVoxels);
}

TEST_CASE("the spruce shape is sized as planned")
{
  CHECK(TREE_SHAPES[TREE_SPRUCE].canopyRadius == 3);
  CHECK(TREE_SHAPES[TREE_SPRUCE].canopyRadius <= TREE_MAX_CANOPY_RADIUS);
  CHECK(TREE_SHAPES[TREE_SPRUCE].minTrunkHeight == 7);
  CHECK(TREE_SHAPES[TREE_SPRUCE].minTrunkHeight + TREE_SHAPES[TREE_SPRUCE].trunkHeightRange - 1 == 12);
  CHECK(TREE_SHAPES[TREE_SPRUCE].log == BLOCK_SPRUCE_LOG);
  CHECK(TREE_SHAPES[TREE_SPRUCE].leaves == BLOCK_SPRUCE_LEAVES);
}

TEST_CASE("a deep cold biome grows spruces of mixed size on snow or frosty grass")
{
  const std::vector<Tree> trees = windowTrees(deepCold());
  const std::vector<Tree> found = spruces(trees);
  std::set<int> heights;
  std::set<int> radii;
  int onSnow = 0;

  CHECK(found.size() > 20);
  CHECK(found.size() == trees.size());

  for (const Tree &tree : found)
  {
    const int ground = generator().getWorldHeight(tree.x, tree.z);

    CHECK(tree.trunkHeight >= 7);
    CHECK(tree.trunkHeight <= 12);
    CHECK(tree.canopyRadius >= 2);
    CHECK(tree.canopyRadius <= 3);
    CHECK(tree.y == ground + 1);
    CHECK_FALSE(isSandColumnTop(tree.y));
    CHECK(ground < ROCK_LINE);
    heights.insert(tree.trunkHeight);
    radii.insert(tree.canopyRadius);
    onSnow += generator().isSnowColumn(tree.x, tree.z);
  }

  CHECK(heights.size() >= 4);
  CHECK(radii.size() == 2);
  CHECK(onSnow > 0);
}

TEST_CASE("spruce leaf rings of generated trees shrink upward")
{
  for (const Tree &tree : spruces(windowTrees(deepCold())))
  {
    int previous = 1000;

    for (int y = tree.leafBottom(); y <= tree.top(); ++y)
    {
      const int ring = ringRadius(tree, y);

      CHECK(ring >= 0);
      CHECK(ring <= tree.canopyRadius);
      CHECK(ring <= previous);
      previous = ring;
    }
  }
}

TEST_CASE("oaks never stand on snow columns, only spruces do")
{
  int spruceOnSnow = 0;

  for (const Window &window : {deepCold(), Window{deepCold().chunkX - 4, deepCold().chunkZ - 4}})
  {
    for (const Tree &tree : windowTrees(window))
    {
      if (tree.type != TREE_SPRUCE)
        CHECK_FALSE(generator().isSnowColumn(tree.x, tree.z));
      else
        spruceOnSnow += generator().isSnowColumn(tree.x, tree.z);
    }
  }

  CHECK(spruceOnSnow > 0);
}

TEST_CASE("taiga is denser than a typical forest and sparser than a jungle")
{
  const std::vector<Tree> found = spruces(windowTrees(deepCold()));
  const double perBlock = static_cast<double>(found.size()) / (WINDOW_SIZE * WINDOW_SIZE);
  const double perCell = perBlock * TREE_CELL_SIZE * TREE_CELL_SIZE;

  MESSAGE("spruce trees per cell: ", perCell);
  CHECK(perCell > TREE_MAX_DENSITY * 0.5);
  CHECK(perCell < JUNGLE_TREE_DENSITY);
}

TEST_CASE("neighbouring chunks agree on spruce trunks across chunk borders")
{
  const Window &window = deepCold();
  std::map<std::tuple<int, int, int>, uint8_t> voxels;
  int spruceVoxels = 0;
  int mismatches = 0;
  int checked = 0;

  for (int chunkX = window.chunkX; chunkX < window.chunkX + 4; ++chunkX)
  {
    for (int chunkZ = window.chunkZ; chunkZ < window.chunkZ + 4; ++chunkZ)
    {
      const Heightmap heightmap = generator().getHeightmap(chunkX, chunkZ);
      const std::vector<Tree> trees = generator().getTrees(chunkX, chunkZ);

      for (int chunkY : generator().getRenderChunksYs(heightmap, trees))
      {
        Chunk chunk = generator().generateChunk(chunkX, chunkY, chunkZ, heightmap);
        placeTrees(chunk, trees);

        for (int x = 0; x < CHUNK_SIZE; ++x)
        {
          for (int y = 0; y < CHUNK_SIZE; ++y)
          {
            for (int z = 0; z < CHUNK_SIZE; ++z)
            {
              const uint8_t type = chunk.getVoxel(x, y, z).type;

              if (type != BLOCK_SPRUCE_LOG && type != BLOCK_SPRUCE_LEAVES)
                continue;

              ++spruceVoxels;
              voxels[{chunkX * CHUNK_SIZE + x, chunkY * CHUNK_SIZE + y, chunkZ * CHUNK_SIZE + z}] = type;
            }
          }
        }
      }
    }
  }

  CHECK(spruceVoxels > 500);

  for (const Tree &tree : windowTrees(window))
  {
    if (tree.type != TREE_SPRUCE || tree.x < window.chunkX * CHUNK_SIZE + 3 || tree.x >= (window.chunkX + 4) * CHUNK_SIZE - 3 ||
        tree.z < window.chunkZ * CHUNK_SIZE + 3 || tree.z >= (window.chunkZ + 4) * CHUNK_SIZE - 3)
      continue;

    for (int x = tree.x - 3; x <= tree.x + 3; ++x)
    {
      for (int z = tree.z - 3; z <= tree.z + 3; ++z)
      {
        for (int y = tree.y; y <= tree.top(); ++y)
        {
          const BlockType expected = getTreeBlock(tree, x, y, z);

          if (expected == BLOCK_AIR || expected == BLOCK_SPRUCE_LEAVES)
            continue;

          ++checked;

          const auto it = voxels.find({x, y, z});

          mismatches += it == voxels.end() || it->second != BLOCK_SPRUCE_LOG;
        }
      }
    }
  }

  CHECK(checked > 0);
  CHECK(mismatches == 0);
}

TEST_CASE("coarse cells at steps 2 and 4 contain spruce voxels")
{
  const Window &window = deepCold();
  const int minX = window.chunkX * CHUNK_SIZE;
  const int minZ = window.chunkZ * CHUNK_SIZE;

  for (int step = 2; step <= TREE_MAX_COARSE_STEP; step *= 2)
  {
    CAPTURE(step);
    const int size = CHUNK_SIZE * step;
    int leaves = 0;

    for (int cellX = floorDiv(minX, size); cellX <= floorDiv(minX + WINDOW_SIZE - 1, size); ++cellX)
    {
      for (int cellZ = floorDiv(minZ, size); cellZ <= floorDiv(minZ + WINDOW_SIZE - 1, size); ++cellZ)
      {
        const std::vector<Tree> coarse = generator().getCoarseTrees(cellX, cellZ, step);
        std::set<int> levels;

        for (const Tree &tree : coarse)
        {
          levels.insert(floorDiv(floorDiv(tree.y, step), CHUNK_SIZE));
          levels.insert(floorDiv(floorDiv(tree.top(), step), CHUNK_SIZE));
        }

        for (int cellY : levels)
        {
          Chunk chunk = makeAirChunk(cellX, cellY, cellZ);
          placeTrees(chunk, coarse, step);

          for (const Voxel &voxel : chunk.voxels)
          {
            leaves += voxel.type == BLOCK_SPRUCE_LEAVES;
          }
        }
      }
    }

    CHECK(leaves > 0);
  }
}

TEST_CASE("a heightfield cell in the cold biome holds spruce boxes with the spruce textures")
{
  const Window &window = deepCold();
  const int minX = window.chunkX * CHUNK_SIZE;
  const int minZ = window.chunkZ * CHUNK_SIZE;

  for (int step : {8, 16, 32})
  {
    CAPTURE(step);
    const int size = CHUNK_SIZE * step;
    const int cellX = floorDiv(minX, size);
    const int cellZ = floorDiv(minZ, size);
    const HeightfieldCell cell = generator().getHeightfieldCell(cellX, cellZ, step);

    REQUIRE(!spruces(cell.trees).empty());

    const ChunkMesh mesh = generateHeightfieldMesh(cell, step, glm::ivec2(cellX * size, cellZ * size));
    int leafVertices = 0;
    int logVertices = 0;

    for (const ChunkVertex &vertex : mesh.vertices)
    {
      if (((vertex.data >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK) != ChunkVertex::BOX_FACE)
        continue;

      const uint32_t texture = vertex.textureId & ChunkVertex::TEXTURE_MASK;

      leafVertices += texture == BLOCK_TEXTURE_SPRUCE_LEAVES;
      logVertices += texture == BLOCK_TEXTURE_SPRUCE_LOG || texture == BLOCK_TEXTURE_SPRUCE_LOG_TOP;
    }

    CHECK(leafVertices > 0);

    if (step == 8)
      CHECK(logVertices > 0);
  }
}
