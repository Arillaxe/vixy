#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <algorithm>
#include <map>
#include <tuple>

namespace
{
Chunk makeAirChunk(glm::ivec3 pos)
{
  Chunk chunk;
  chunk.pos = pos;
  chunk.voxels.fill(Voxel{BLOCK_AIR});
  return chunk;
}

const Tree TEST_TREE{
    .x = 15,
    .y = 3,
    .z = 8,
    .trunkHeight = 5,
    .canopyRadiusSquared = 8,
    .seed = 1234,
};

class GeneratedWorld
{
  ChunkGenerator &generator;
  std::map<std::tuple<int, int, int>, Chunk> chunks;

public:
  GeneratedWorld(ChunkGenerator &g) : generator(g) {}

  uint8_t at(int x, int y, int z)
  {
    const int chunkX = floorDiv(x, CHUNK_SIZE);
    const int chunkY = floorDiv(y, CHUNK_SIZE);
    const int chunkZ = floorDiv(z, CHUNK_SIZE);
    const auto key = std::make_tuple(chunkX, chunkY, chunkZ);

    auto it = chunks.find(key);

    if (it == chunks.end())
    {
      Heightmap heightmap = generator.getHeightmap(chunkX, chunkZ);
      Chunk chunk = generator.generateChunk(chunkX, chunkY, chunkZ, heightmap);
      placeTrees(chunk, generator.getTrees(chunkX, chunkZ));
      it = chunks.emplace(key, chunk).first;
    }

    return it->second.getVoxel(floorMod(x, CHUNK_SIZE), floorMod(y, CHUNK_SIZE), floorMod(z, CHUNK_SIZE)).type;
  }
};
}

TEST_CASE("tree shape has a log trunk under a leaf canopy")
{
  const Tree &tree = TEST_TREE;

  CHECK(getTreeBlock(tree, tree.x, tree.y - 1, tree.z) == BLOCK_AIR);

  for (int y = tree.y; y <= tree.trunkTop(); ++y)
    CHECK(getTreeBlock(tree, tree.x, y, tree.z) == BLOCK_OAK_LOG);

  CHECK(getTreeBlock(tree, tree.x, tree.trunkTop() + 1, tree.z) == BLOCK_OAK_LEAVES);
  CHECK(getTreeBlock(tree, tree.x + 1, tree.trunkTop(), tree.z) == BLOCK_OAK_LEAVES);
  CHECK(getTreeBlock(tree, tree.x, tree.top() + 1, tree.z) == BLOCK_AIR);
  CHECK(getTreeBlock(tree, tree.x + TREE_CANOPY_RADIUS + 1, tree.trunkTop(), tree.z) == BLOCK_AIR);
}

TEST_CASE("a tree crossing a chunk border is written by both chunks")
{
  const Tree &tree = TEST_TREE;
  const std::vector<Tree> trees{tree};

  Chunk west = makeAirChunk({0, 0, 0});
  Chunk east = makeAirChunk({1, 0, 0});
  placeTrees(west, trees);
  placeTrees(east, trees);

  int westCount = 0;
  int eastCount = 0;

  for (int x = tree.x - TREE_CANOPY_RADIUS; x <= tree.x + TREE_CANOPY_RADIUS; ++x)
  {
    for (int y = tree.y; y <= tree.top(); ++y)
    {
      for (int z = tree.z - TREE_CANOPY_RADIUS; z <= tree.z + TREE_CANOPY_RADIUS; ++z)
      {
        Chunk &chunk = x < CHUNK_SIZE ? west : east;
        const uint8_t actual = chunk.getVoxel(floorMod(x, CHUNK_SIZE), y, z).type;

        CHECK(actual == getTreeBlock(tree, x, y, z));

        if (actual != BLOCK_AIR)
          ++(x < CHUNK_SIZE ? westCount : eastCount);
      }
    }
  }

  CHECK(westCount > 0);
  CHECK(eastCount > 0);
  CHECK(west.voxelCount == static_cast<uint32_t>(westCount));
  CHECK(east.voxelCount == static_cast<uint32_t>(eastCount));
}

TEST_CASE("trees never replace terrain and logs win over leaves")
{
  const Tree &tree = TEST_TREE;
  Tree neighbour = tree;
  neighbour.x = tree.x + 2;

  Chunk chunk = makeAirChunk({0, 0, 0});
  chunk.getVoxel(14, tree.trunkTop(), 8).type = BLOCK_STONE;

  placeTrees(chunk, {neighbour, tree});

  CHECK(chunk.getVoxel(14, tree.trunkTop(), 8).type == BLOCK_STONE);
  CHECK(chunk.getVoxel(15, tree.trunkTop(), 8).type == BLOCK_OAK_LOG);
}

TEST_CASE("coarse chunks mark cells by leaf and trunk coverage with leaves winning")
{
  const Tree &tree = TEST_TREE;

  for (int step : {2, 4})
  {
    CAPTURE(step);

    Chunk coarse = makeAirChunk({0, 0, 0});
    placeTrees(coarse, {tree}, step);

    const int cellVolume = step * step * step;
    uint32_t solid = 0;
    int leafCells = 0;

    for (int localX = 0; localX < CHUNK_SIZE; ++localX)
    {
      for (int localY = 0; localY < CHUNK_SIZE; ++localY)
      {
        for (int localZ = 0; localZ < CHUNK_SIZE; ++localZ)
        {
          int leaves = 0;
          int logs = 0;

          for (int x = localX * step; x < (localX + 1) * step; ++x)
          {
            for (int y = localY * step; y < (localY + 1) * step; ++y)
            {
              for (int z = localZ * step; z < (localZ + 1) * step; ++z)
              {
                const BlockType type = getTreeBlock(tree, x, y, z);
                leaves += type == BLOCK_OAK_LEAVES;
                logs += type == BLOCK_OAK_LOG;
              }
            }
          }

          BlockType expected = BLOCK_AIR;

          if (leaves * TREE_COARSE_COVERAGE_DIVISOR >= cellVolume)
            expected = BLOCK_OAK_LEAVES;
          else if (logs * TREE_COARSE_COVERAGE_DIVISOR >= cellVolume)
            expected = BLOCK_OAK_LOG;

          const uint8_t actual = coarse.getVoxel(localX, localY, localZ).type;

          CAPTURE(localX);
          CAPTURE(localY);
          CAPTURE(localZ);
          CHECK(actual == expected);

          solid += actual != BLOCK_AIR;
          leafCells += actual == BLOCK_OAK_LEAVES;
        }
      }
    }

    CHECK(leafCells > 0);
    CHECK(coarse.voxelCount == solid);
  }
}

TEST_CASE("trunks disappear at step 4 and logs never replace coarse leaves")
{
  Tree tree = TEST_TREE;
  tree.x = 9;
  tree.z = 9;
  tree.trunkHeight = 6;

  Tree neighbour = tree;
  neighbour.x = tree.x + 2;
  neighbour.y = tree.y + 2;

  for (int step : {2, 4})
  {
    CAPTURE(step);

    Chunk single = makeAirChunk({0, 0, 0});
    placeTrees(single, {neighbour}, step);

    Chunk forward = makeAirChunk({0, 0, 0});
    Chunk backward = makeAirChunk({0, 0, 0});
    placeTrees(forward, {tree, neighbour}, step);
    placeTrees(backward, {neighbour, tree}, step);

    for (size_t i = 0; i < single.voxels.size(); ++i)
    {
      CHECK(forward.voxels[i].type == backward.voxels[i].type);

      if (single.voxels[i].type == BLOCK_OAK_LEAVES)
        CHECK(forward.voxels[i].type == BLOCK_OAK_LEAVES);

      if (step == 4)
        CHECK(forward.voxels[i].type != BLOCK_OAK_LOG);
    }
  }
}

TEST_CASE("a coarse tree keeps its densest leaf cell when no cell reaches the coverage threshold")
{
  const int step = 4;
  int sparseLayouts = 0;

  for (int offsetX = 0; offsetX < step; ++offsetX)
  {
    for (int offsetY = 0; offsetY < step; ++offsetY)
    {
      for (int offsetZ = 0; offsetZ < step; ++offsetZ)
      {
        Tree tree = TEST_TREE;
        tree.x = 8 + offsetX;
        tree.y = 4 + offsetY;
        tree.z = 8 + offsetZ;
        tree.trunkHeight = 4;
        tree.canopyRadiusSquared = 5;

        std::map<std::tuple<int, int, int>, int> leaves;

        for (int x = tree.x - TREE_CANOPY_RADIUS; x <= tree.x + TREE_CANOPY_RADIUS; ++x)
          for (int y = tree.y; y <= tree.top(); ++y)
            for (int z = tree.z - TREE_CANOPY_RADIUS; z <= tree.z + TREE_CANOPY_RADIUS; ++z)
              if (getTreeBlock(tree, x, y, z) == BLOCK_OAK_LEAVES)
                ++leaves[{floorDiv(x, step), floorDiv(y, step), floorDiv(z, step)}];

        int densest = 0;

        for (const auto &[cell, count] : leaves)
          densest = std::max(densest, count);

        Chunk coarse = makeAirChunk({0, 0, 0});
        placeTrees(coarse, {tree}, step);

        int leafCells = 0;

        for (const Voxel &voxel : coarse.voxels)
          leafCells += voxel.type == BLOCK_OAK_LEAVES;

        CAPTURE(offsetX);
        CAPTURE(offsetY);
        CAPTURE(offsetZ);
        CHECK(leafCells >= 1);

        if (densest * TREE_COARSE_COVERAGE_DIVISOR < step * step * step)
        {
          CHECK(leafCells == 1);
          ++sparseLayouts;
        }
      }
    }
  }

  CHECK(sparseLayouts > 0);
}

TEST_CASE("render chunk range includes the tops of trees")
{
  ChunkGenerator generator(11);
  Heightmap heightmap;
  heightmap.heights.fill(4 * CHUNK_SIZE - 2);

  Tree tree = TEST_TREE;
  tree.y = 4 * CHUNK_SIZE - 1;

  std::vector<int> chunkYs = generator.getRenderChunksYs(heightmap, {tree});

  REQUIRE_FALSE(chunkYs.empty());
  CHECK(chunkYs.back() == floorDiv(tree.top(), CHUNK_SIZE));
  CHECK(generator.getRenderChunksYs(heightmap).back() == 3);

  Heightmap coarse;
  coarse.heights.fill(2 * CHUNK_SIZE - 2);

  CHECK(generator.getRenderChunksYs(coarse, {tree}, 2).back() == floorDiv(floorDiv(tree.top(), 2), CHUNK_SIZE));
}

TEST_CASE("tree placement is deterministic and stands on grass")
{
  ChunkGenerator a(12);
  ChunkGenerator b(12);
  int treeCount = 0;

  for (int x = -4; x <= 4; ++x)
  {
    for (int z = -4; z <= 4; ++z)
    {
      std::vector<Tree> trees = a.getTrees(x, z);
      CHECK(trees == b.getTrees(x, z));

      for (const Tree &tree : trees)
      {
        const int height = a.getWorldHeight(tree.x, tree.z);
        CHECK(tree.y == height + 1);
        CHECK(height - a.getWorldHeight(tree.x - 1, tree.z) < 2);
        CHECK(height - a.getWorldHeight(tree.x + 1, tree.z) < 2);
        CHECK(height - a.getWorldHeight(tree.x, tree.z - 1) < 2);
        CHECK(height - a.getWorldHeight(tree.x, tree.z + 1) < 2);
        CHECK(tree.x >= x * CHUNK_SIZE - TREE_CANOPY_RADIUS);
        CHECK(tree.x < (x + 1) * CHUNK_SIZE + TREE_CANOPY_RADIUS);
        CHECK(tree.z >= z * CHUNK_SIZE - TREE_CANOPY_RADIUS);
        CHECK(tree.z < (z + 1) * CHUNK_SIZE + TREE_CANOPY_RADIUS);
      }

      treeCount += static_cast<int>(trees.size());
    }
  }

  CHECK(treeCount > 0);
}

TEST_CASE("generated trees crossing a column border appear whole in both columns")
{
  ChunkGenerator generator(12);
  GeneratedWorld world(generator);
  int crossingTrees = 0;

  for (int chunkX = -4; chunkX <= 4 && crossingTrees < 3; ++chunkX)
  {
    for (int chunkZ = -4; chunkZ <= 4 && crossingTrees < 3; ++chunkZ)
    {
      const int border = (chunkX + 1) * CHUNK_SIZE;
      std::vector<Tree> west = generator.getTrees(chunkX, chunkZ);
      std::vector<Tree> east = generator.getTrees(chunkX + 1, chunkZ);

      for (const Tree &tree : west)
      {
        if (tree.x - TREE_CANOPY_RADIUS >= border || tree.x + TREE_CANOPY_RADIUS < border)
          continue;
        if (tree.z < chunkZ * CHUNK_SIZE || tree.z >= (chunkZ + 1) * CHUNK_SIZE)
          continue;

        CAPTURE(tree.x);
        CAPTURE(tree.z);
        REQUIRE(std::find(east.begin(), east.end(), tree) != east.end());

        ++crossingTrees;

        for (int x = tree.x - TREE_CANOPY_RADIUS; x <= tree.x + TREE_CANOPY_RADIUS; ++x)
        {
          for (int y = tree.y; y <= tree.top(); ++y)
          {
            for (int z = tree.z - TREE_CANOPY_RADIUS; z <= tree.z + TREE_CANOPY_RADIUS; ++z)
            {
              const BlockType expected = getTreeBlock(tree, x, y, z);
              const uint8_t actual = world.at(x, y, z);

              if (expected == BLOCK_OAK_LOG)
                CHECK(actual == BLOCK_OAK_LOG);
              else if (expected == BLOCK_OAK_LEAVES)
                CHECK(actual != BLOCK_AIR);
            }
          }
        }
      }
    }
  }

  CHECK(crossingTrees > 0);
}
