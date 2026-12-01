#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <renderer/vertex.hpp>
#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace
{
constexpr uint32_t WORLD_SEED = 123456u;
constexpr int WINDOW_CHUNKS = 12;
constexpr int WINDOW_SIZE = WINDOW_CHUNKS * CHUNK_SIZE;
constexpr int SEARCH_RADIUS = 6000;
constexpr int SEARCH_STEP = 32;
constexpr double DEEP_JUNGLE = 0.95;

struct Window
{
  int chunkX;
  int chunkZ;
};

bool isDeepJungle(const ChunkGenerator &generator, int minX, int minZ, double weight)
{
  for (int x = minX; x <= minX + WINDOW_SIZE; x += SEARCH_STEP)
  {
    for (int z = minZ; z <= minZ + WINDOW_SIZE; z += SEARCH_STEP)
    {
      if (generator.getClimate(x, z).jungleWeight < weight)
        return false;
    }
  }

  return true;
}

Window findJungle(const ChunkGenerator &generator)
{
  for (int radius = 0; radius <= SEARCH_RADIUS; radius += WINDOW_SIZE)
  {
    for (int x = -radius; x <= radius; x += WINDOW_SIZE)
    {
      for (int z = -radius; z <= radius; z += WINDOW_SIZE)
      {
        if ((std::abs(x) == radius || std::abs(z) == radius) && isDeepJungle(generator, x, z, DEEP_JUNGLE))
          return {floorDiv(x, CHUNK_SIZE), floorDiv(z, CHUNK_SIZE)};
      }
    }
  }

  FAIL("no deep jungle found");
  return {0, 0};
}

std::vector<Window> findDryWindows(const ChunkGenerator &generator, size_t limit)
{
  std::vector<Window> windows;

  for (int radius = 0; radius <= SEARCH_RADIUS && windows.size() < limit; radius += WINDOW_SIZE)
  {
    for (int x = -radius; x <= radius && windows.size() < limit; x += WINDOW_SIZE)
    {
      for (int z = -radius; z <= radius && windows.size() < limit; z += WINDOW_SIZE)
      {
        if (std::abs(x) != radius && std::abs(z) != radius)
          continue;

        bool dry = true;

        for (int sx = x; sx <= x + WINDOW_SIZE && dry; sx += SEARCH_STEP)
        {
          for (int sz = z; sz <= z + WINDOW_SIZE && dry; sz += SEARCH_STEP)
            dry = generator.getClimate(sx, sz).jungleWeight == 0.0;
        }

        if (dry)
          windows.push_back({floorDiv(x, CHUNK_SIZE), floorDiv(z, CHUNK_SIZE)});
      }
    }
  }

  return windows;
}

std::vector<Tree> windowTrees(const ChunkGenerator &generator, const Window &window)
{
  std::map<std::pair<int, int>, Tree> unique;

  for (int chunkX = window.chunkX; chunkX < window.chunkX + WINDOW_CHUNKS; ++chunkX)
  {
    for (int chunkZ = window.chunkZ; chunkZ < window.chunkZ + WINDOW_CHUNKS; ++chunkZ)
    {
      for (const Tree &tree : generator.getTrees(chunkX, chunkZ))
        unique.emplace(std::make_pair(tree.x, tree.z), tree);
    }
  }

  std::vector<Tree> trees;

  for (const auto &entry : unique)
    trees.push_back(entry.second);

  return trees;
}

int countType(const std::vector<Tree> &trees, TreeType type)
{
  return static_cast<int>(std::count_if(trees.begin(), trees.end(), [type](const Tree &tree) { return tree.type == type; }));
}

int reachOf(const Tree &tree)
{
  return tree.canopyRadius + tree.trunkWidth() - 1;
}

Chunk makeAirChunk(int x, int y, int z)
{
  Chunk chunk;
  chunk.pos = {x, y, z};
  chunk.voxels.fill(Voxel{BLOCK_AIR});
  return chunk;
}

const ChunkGenerator &jungleGenerator()
{
  static const ChunkGenerator generator(WORLD_SEED);
  return generator;
}

const Window &jungleWindow()
{
  static const Window window = findJungle(jungleGenerator());
  return window;
}

const std::vector<Tree> &jungleTrees()
{
  static const std::vector<Tree> trees = windowTrees(jungleGenerator(), jungleWindow());
  return trees;
}
}

TEST_CASE("jungle shapes keep the canopy inside the collection margin")
{
  for (const TreeShape &shape : TREE_SHAPES)
    CHECK(shape.canopyRadius + shape.trunkWidth - 1 <= TREE_MAX_CANOPY_RADIUS);

  CHECK(TREE_SHAPES[TREE_OAK].trunkWidth == 1);
  CHECK(TREE_SHAPES[TREE_JUNGLE_GIANT].trunkWidth == 2);
  CHECK(TREE_MAX_CANOPY_RADIUS >= TREE_SHAPES[TREE_JUNGLE_GIANT].canopyRadius + 1);
}

TEST_CASE("jungle blocks are leaves, logs and cutouts")
{
  CHECK(isLeafBlock(BLOCK_JUNGLE_LEAVES));
  CHECK(isLogBlock(BLOCK_JUNGLE_LOG));
  CHECK_FALSE(isOpaqueBlock(BLOCK_JUNGLE_LEAVES));
  CHECK(isOpaqueBlock(BLOCK_JUNGLE_LOG));
  CHECK(isCutoutTexture(BLOCK_FACE_TEXTURES[BLOCK_JUNGLE_LEAVES].side));
  CHECK_FALSE(isCutoutTexture(BLOCK_FACE_TEXTURES[BLOCK_JUNGLE_LOG].side));
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_JUNGLE_LOG].top == BLOCK_TEXTURE_JUNGLE_LOG_TOP);
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_JUNGLE_LOG].side == BLOCK_TEXTURE_JUNGLE_LOG);
}

TEST_CASE("a giant tree has a 2x2 trunk under a wide canopy")
{
  const Tree giant{
      .x = 40,
      .y = 30,
      .z = 50,
      .trunkHeight = 20,
      .canopyRadiusSquared = 30,
      .seed = 7,
      .type = TREE_JUNGLE_GIANT,
      .canopyRadius = 5,
  };

  for (int y = giant.y; y <= giant.trunkTop(); ++y)
  {
    CHECK(getTreeBlock(giant, 40, y, 50) == BLOCK_JUNGLE_LOG);
    CHECK(getTreeBlock(giant, 41, y, 50) == BLOCK_JUNGLE_LOG);
    CHECK(getTreeBlock(giant, 40, y, 51) == BLOCK_JUNGLE_LOG);
    CHECK(getTreeBlock(giant, 41, y, 51) == BLOCK_JUNGLE_LOG);
    CHECK(getTreeBlock(giant, 42, y, 50) != BLOCK_JUNGLE_LOG);
    CHECK(getTreeBlock(giant, 39, y, 51) != BLOCK_JUNGLE_LOG);
  }

  CHECK(getTreeBlock(giant, 40, giant.trunkTop() + 1, 50) == BLOCK_JUNGLE_LEAVES);
  CHECK(getTreeBlock(giant, 41, giant.trunkTop() + 1, 51) == BLOCK_JUNGLE_LEAVES);
  CHECK(getTreeBlock(giant, giant.x - giant.canopyRadius, giant.trunkTop(), giant.z) == BLOCK_JUNGLE_LEAVES);
  CHECK(getTreeBlock(giant, giant.x + 1 + giant.canopyRadius, giant.trunkTop(), giant.z + 1) == BLOCK_JUNGLE_LEAVES);
  CHECK(getTreeBlock(giant, giant.x - giant.canopyRadius - 1, giant.trunkTop(), giant.z) == BLOCK_AIR);
  CHECK(getTreeBlock(giant, giant.x + 2 + giant.canopyRadius, giant.trunkTop(), giant.z) == BLOCK_AIR);
  CHECK(giant.top() <= giant.trunkTop() + giant.canopyRadius);
  CHECK(giant.top() > giant.trunkTop());
}

TEST_CASE("a deep jungle has jungle trees, giants and bushes and is denser than a forest")
{
  const ChunkGenerator &generator = jungleGenerator();
  const std::vector<Tree> &trees = jungleTrees();

  CHECK(countType(trees, TREE_JUNGLE) > 0);
  CHECK(countType(trees, TREE_JUNGLE_GIANT) > 0);
  CHECK(countType(trees, TREE_JUNGLE_BUSH) > 0);
  CHECK(countType(trees, TREE_OAK) == 0);

  std::vector<Tree> forest;

  for (const Window &window : findDryWindows(generator, 6))
  {
    std::vector<Tree> candidate = windowTrees(generator, window);

    if (candidate.size() > forest.size())
      forest = candidate;
  }

  MESSAGE("jungle trees: ", trees.size(), " forest trees: ", forest.size());
  CHECK(trees.size() > forest.size() * 3 / 2);
  CHECK(countType(forest, TREE_JUNGLE) + countType(forest, TREE_JUNGLE_GIANT) + countType(forest, TREE_JUNGLE_BUSH) == 0);
}

TEST_CASE("jungle trees stand on valid ground and never on sand")
{
  const ChunkGenerator &generator = jungleGenerator();

  for (const Tree &tree : jungleTrees())
  {
    CHECK_FALSE(isSandColumnTop(tree.y));
    CHECK(tree.y <= generator.getWorldHeight(tree.x, tree.z) + 1);
    CHECK(tree.y >= generator.getWorldHeight(tree.x, tree.z) + 1 - (tree.type == TREE_JUNGLE_GIANT ? 2 : 0));
    CHECK(tree.top() < generator.getWorldHeight(tree.x, tree.z) + 1 + tree.trunkHeight + tree.canopyRadius + 1);
  }
}

TEST_CASE("giants are tall, apart from each other and keep other trunks out of their reach")
{
  const std::vector<Tree> &trees = jungleTrees();

  for (const Tree &giant : trees)
  {
    if (giant.type != TREE_JUNGLE_GIANT)
      continue;

    CHECK(giant.trunkHeight >= 18);
    CHECK(giant.trunkHeight <= 28);
    CHECK(giant.canopyRadius >= 5);
    CHECK(giant.canopyRadius <= 6);

    for (const Tree &other : trees)
    {
      if (&other == &giant)
        continue;

      const bool inside = other.x >= giant.x - giant.canopyRadius && other.x <= giant.x + reachOf(giant) &&
                          other.z >= giant.z - giant.canopyRadius && other.z <= giant.z + reachOf(giant);

      CHECK_FALSE(inside);
    }
  }
}

TEST_CASE("jungle canopies stay within their radius and the collection margin")
{
  int checked = 0;

  for (const Tree &tree : jungleTrees())
  {
    const int reach = reachOf(tree);

    CHECK(reach <= TREE_MAX_CANOPY_RADIUS);

    for (int x = tree.x - reach - 2; x <= tree.x + reach + 2; ++x)
    {
      for (int z = tree.z - reach - 2; z <= tree.z + reach + 2; ++z)
      {
        for (int y = tree.y - 1; y <= tree.top() + 2; ++y)
        {
          if (getTreeBlock(tree, x, y, z) == BLOCK_AIR)
            continue;

          CHECK(x >= tree.x - tree.canopyRadius);
          CHECK(x <= tree.x + reach);
          CHECK(z >= tree.z - tree.canopyRadius);
          CHECK(z <= tree.z + reach);
          CHECK(y >= tree.y);
          CHECK(y <= tree.top());
          ++checked;
        }
      }
    }
  }

  CHECK(checked > 0);
}

TEST_CASE("jungle trees crossing chunk borders appear whole in every chunk they touch")
{
  const ChunkGenerator &generator = jungleGenerator();
  std::map<std::tuple<int, int, int>, Chunk> chunks;
  int crossing = 0;

  auto chunkAt = [&](int chunkX, int chunkY, int chunkZ) -> Chunk &
  {
    const auto key = std::make_tuple(chunkX, chunkY, chunkZ);
    auto it = chunks.find(key);

    if (it == chunks.end())
    {
      Chunk chunk = makeAirChunk(chunkX, chunkY, chunkZ);
      placeTrees(chunk, generator.getTrees(chunkX, chunkZ));
      it = chunks.emplace(key, chunk).first;
    }

    return it->second;
  };

  for (const Tree &tree : jungleTrees())
  {
    if (tree.type == TREE_JUNGLE_BUSH)
      continue;

    const int reach = reachOf(tree);

    if (floorDiv(tree.x - tree.canopyRadius, CHUNK_SIZE) == floorDiv(tree.x + reach, CHUNK_SIZE) &&
        floorDiv(tree.z - tree.canopyRadius, CHUNK_SIZE) == floorDiv(tree.z + reach, CHUNK_SIZE))
      continue;

    ++crossing;

    for (int x = tree.x - tree.canopyRadius; x <= tree.x + reach; ++x)
    {
      for (int z = tree.z - tree.canopyRadius; z <= tree.z + reach; ++z)
      {
        for (int y = tree.y; y <= tree.top(); ++y)
        {
          const BlockType expected = getTreeBlock(tree, x, y, z);

          if (expected == BLOCK_AIR)
            continue;

          Chunk &chunk = chunkAt(floorDiv(x, CHUNK_SIZE), floorDiv(y, CHUNK_SIZE), floorDiv(z, CHUNK_SIZE));
          const uint8_t actual = chunk.getVoxel(floorMod(x, CHUNK_SIZE), floorMod(y, CHUNK_SIZE), floorMod(z, CHUNK_SIZE)).type;

          if (isLogBlock(expected))
            CHECK(actual == expected);
          else
            CHECK(actual != BLOCK_AIR);
        }
      }
    }

    if (crossing >= 12)
      break;
  }

  CHECK(crossing > 0);
}

TEST_CASE("coarse chunks show 2x2 trunks and wide giant canopies")
{
  const ChunkGenerator &generator = jungleGenerator();
  const Tree *giant = nullptr;

  for (const Tree &tree : jungleTrees())
  {
    if (tree.type == TREE_JUNGLE_GIANT)
    {
      giant = &tree;
      break;
    }
  }

  REQUIRE(giant != nullptr);

  for (int step = 2; step <= TREE_MAX_COARSE_STEP; step *= 2)
  {
    const int size = CHUNK_SIZE * step;
    const int cellX = floorDiv(giant->x, size);
    const int cellZ = floorDiv(giant->z, size);
    const std::vector<Tree> trees = generator.getCoarseTrees(cellX, cellZ, step);

    CHECK(std::find(trees.begin(), trees.end(), *giant) != trees.end());

    int leaves = 0;

    for (int cellY = floorDiv(floorDiv(giant->y, step), CHUNK_SIZE); cellY <= floorDiv(floorDiv(giant->top(), step), CHUNK_SIZE); ++cellY)
    {
      Chunk chunk = makeAirChunk(cellX, cellY, cellZ);
      placeTrees(chunk, trees, step);

      for (const Voxel &voxel : chunk.voxels)
        leaves += voxel.type == BLOCK_JUNGLE_LEAVES;
    }

    CHECK(leaves > 0);
  }

  const std::vector<int> ys = generator.getRenderChunksYs(generator.getHeightmap(floorDiv(giant->x, CHUNK_SIZE), floorDiv(giant->z, CHUNK_SIZE)), {*giant});

  CHECK(ys.back() == floorDiv(giant->top(), CHUNK_SIZE));
}

TEST_CASE("heightfield trees agree with the voxel trees and use jungle boxes")
{
  const ChunkGenerator &generator = jungleGenerator();
  const Window &window = jungleWindow();

  for (int step : {8, 16, 32})
  {
    const int size = CHUNK_SIZE * step;
    const int cellX = floorDiv(window.chunkX * CHUNK_SIZE + WINDOW_SIZE / 2, size);
    const int cellZ = floorDiv(window.chunkZ * CHUNK_SIZE + WINDOW_SIZE / 2, size);
    const HeightfieldCell cell = generator.getHeightfieldCell(cellX, cellZ, step);

    CHECK_FALSE(cell.trees.empty());

    for (const Tree &tree : cell.trees)
    {
      const std::vector<Tree> chunkTrees = generator.getTrees(floorDiv(tree.x, CHUNK_SIZE), floorDiv(tree.z, CHUNK_SIZE));

      CHECK(std::find(chunkTrees.begin(), chunkTrees.end(), tree) != chunkTrees.end());
    }

    ChunkMesh mesh = generateHeightfieldMesh(cell, step, glm::ivec2(cellX, cellZ) * size);
    bool jungleLeaves = false;
    bool oakLeaves = false;
    bool jungleLog = false;

    for (const ChunkVertex &vertex : mesh.vertices)
    {
      if (((vertex.data >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK) != ChunkVertex::BOX_FACE)
        continue;

      const uint32_t texture = vertex.textureId & ChunkVertex::TEXTURE_MASK;

      jungleLeaves = jungleLeaves || texture == BLOCK_TEXTURE_JUNGLE_LEAVES;
      jungleLog = jungleLog || texture == BLOCK_TEXTURE_JUNGLE_LOG;
      oakLeaves = oakLeaves || texture == BLOCK_TEXTURE_OAK_LEAVES;
    }

    CHECK(jungleLeaves);
    CHECK_FALSE(oakLeaves);

    if (step == 8)
      CHECK(jungleLog);
  }
}
