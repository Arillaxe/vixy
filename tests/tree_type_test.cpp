#include <doctest.h>
#include <core/chunk_generator.hpp>

TEST_CASE("oak shape matches the canopy radius constant")
{
  CHECK(TREE_SHAPES[TREE_OAK].canopyRadius == TREE_CANOPY_RADIUS);
  CHECK(TREE_SHAPES[TREE_OAK].log == BLOCK_OAK_LOG);
  CHECK(TREE_SHAPES[TREE_OAK].leaves == BLOCK_OAK_LEAVES);
}

TEST_CASE("tree margin covers every canopy radius")
{
  for (const TreeShape &shape : TREE_SHAPES)
    CHECK(shape.canopyRadius <= TREE_MAX_CANOPY_RADIUS);
}

TEST_CASE("generated trees are oak with the oak radius, or spruce in the cold")
{
  ChunkGenerator generator(1234);
  size_t count = 0;

  for (int chunkX = -4; chunkX < 4; ++chunkX)
  {
    for (int chunkZ = -4; chunkZ < 4; ++chunkZ)
    {
      for (const Tree &tree : generator.getTrees(chunkX, chunkZ))
      {
        if (tree.type == TREE_SPRUCE)
          continue;

        CHECK(tree.type == TREE_OAK);
        CHECK(tree.canopyRadius == TREE_CANOPY_RADIUS);
        CHECK(tree.top() == tree.trunkTop() + TREE_CANOPY_RADIUS);
        ++count;
      }
    }
  }

  CHECK(count > 0);
}
