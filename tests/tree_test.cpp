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

TEST_CASE("coarse chunks sample leaves at the coarse voxel centres and keep the whole trunk")
{
  const int step = 2;
  const Tree &tree = TEST_TREE;

  Chunk coarse = makeAirChunk({0, 0, 0});
  placeTrees(coarse, {tree}, step);

  for (int localX = 0; localX < CHUNK_SIZE; ++localX)
  {
    for (int localY = 0; localY < CHUNK_SIZE; ++localY)
    {
      for (int localZ = 0; localZ < CHUNK_SIZE; ++localZ)
      {
        const int x = localX * step + step / 2;
        const int y = localY * step + step / 2;
        const int z = localZ * step + step / 2;

        const bool trunk = localX == floorDiv(tree.x, step) &&
                           localZ == floorDiv(tree.z, step) &&
                           localY >= floorDiv(tree.y, step) &&
                           localY <= floorDiv(tree.trunkTop(), step);

        if (trunk)
          CHECK(coarse.getVoxel(localX, localY, localZ).type == BLOCK_OAK_LOG);
        else if (getTreeBlock(tree, x, y, z) == BLOCK_OAK_LEAVES)
          CHECK(coarse.getVoxel(localX, localY, localZ).type == BLOCK_OAK_LEAVES);
        else
          CHECK(coarse.getVoxel(localX, localY, localZ).type == BLOCK_AIR);
      }
    }
  }
}

TEST_CASE("render chunk range includes the tops of trees")
{
  ChunkGenerator generator(11);
  Heightmap heightmap;
  heightmap.heights.fill(CHUNK_SIZE - 2);

  Tree tree = TEST_TREE;
  tree.y = CHUNK_SIZE - 1;

  std::vector<int> chunkYs = generator.getRenderChunksYs(heightmap, {tree});

  REQUIRE_FALSE(chunkYs.empty());
  CHECK(chunkYs.back() == floorDiv(tree.top(), CHUNK_SIZE));
  CHECK(generator.getRenderChunksYs(heightmap).back() == 0);
  CHECK(generator.getRenderChunksYs(heightmap, {tree}, 2).back() == floorDiv(floorDiv(tree.top() - 1, 2), CHUNK_SIZE));
}

TEST_CASE("tree placement is deterministic and stands on grass")
{
  ChunkGenerator a(5);
  ChunkGenerator b(5);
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
  ChunkGenerator generator(5);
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
