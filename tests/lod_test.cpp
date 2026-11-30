#include <doctest.h>
#include <core/lod.hpp>
#include <core/math.hpp>

namespace
{
int coveringLeafCount(const std::unordered_set<LodCell> &leaves, int columnX, int columnZ)
{
  int count = 0;

  for (int level = 0; level <= LOD_MAX_LEVEL; level++)
  {
    const int size = 1 << level;

    if (leaves.contains(LodCell{floorDiv(columnX, size), floorDiv(columnZ, size), level}))
      count++;
  }

  return count;
}
}

TEST_CASE("lod leaves tile the covered area exactly once")
{
  LodQuadtree quadtree;
  const glm::vec2 viewer{3.3f, -7.8f};
  const auto leaves = quadtree.update(viewer);
  const int radius = static_cast<int>(LOD_COVERAGE_RADIUS);

  for (int x = -radius; x <= radius; x += 3)
  {
    for (int z = -radius; z <= radius; z += 3)
    {
      const LodCell column{static_cast<int>(viewer.x) + x, static_cast<int>(viewer.y) + z, 0};

      if (lodCellDistance(column, viewer) >= LOD_COVERAGE_RADIUS - (1 << LOD_MAX_LEVEL))
        continue;

      CAPTURE(column.x);
      CAPTURE(column.z);
      REQUIRE(coveringLeafCount(leaves, column.x, column.z) == 1);
    }
  }

  for (const LodCell &a : leaves)
  {
    if (a.level != LOD_MAX_LEVEL)
      continue;

    for (const LodCell &b : leaves)
    {
      if (!(a == b))
        CHECK_FALSE(lodCellsOverlap(a, b));
    }
  }
}

TEST_CASE("full resolution columns cover the area around the viewer")
{
  LodQuadtree quadtree;
  const glm::vec2 viewer{-40.5f, 17.25f};
  const auto leaves = quadtree.update(viewer);

  for (int x = -LOD0_RADIUS - 2; x <= LOD0_RADIUS + 2; x++)
  {
    for (int z = -LOD0_RADIUS - 2; z <= LOD0_RADIUS + 2; z++)
    {
      const LodCell column{static_cast<int>(std::floor(viewer.x)) + x, static_cast<int>(std::floor(viewer.y)) + z, 0};

      if (lodCellDistance(column, viewer) < LOD0_RADIUS)
        CHECK(leaves.contains(column));
    }
  }
}

TEST_CASE("coarser leaves are farther away")
{
  LodQuadtree quadtree;
  const glm::vec2 viewer{0.5f, 0.5f};
  const auto leaves = quadtree.update(viewer);

  int counts[LOD_MAX_LEVEL + 1] = {};

  for (const LodCell &cell : leaves)
  {
    counts[cell.level]++;

    if (cell.level > 0)
      CHECK(lodCellDistance(cell, viewer) >= lodSplitDistance(cell.level));
  }

  for (int level = 0; level <= LOD_MAX_LEVEL; level++)
    CHECK(counts[level] > 0);
}

TEST_CASE("a split cell stays split until the viewer passes the hysteresis distance")
{
  const LodCell cell{12, 0, 1};
  const LodCell child{24, 0, 0};
  const glm::vec2 near{0.5f, 1.0f};
  const glm::vec2 slightlyFarther{-2.0f, 1.0f};
  const glm::vec2 farAway{-8.0f, 1.0f};

  REQUIRE(lodCellDistance(cell, near) < lodSplitDistance(1));
  REQUIRE(lodCellDistance(cell, slightlyFarther) >= lodSplitDistance(1));
  REQUIRE(lodCellDistance(cell, slightlyFarther) < lodSplitDistance(1) * LOD_HYSTERESIS);
  REQUIRE(lodCellDistance(cell, farAway) >= lodSplitDistance(1) * LOD_HYSTERESIS);

  LodQuadtree fresh;
  CHECK(fresh.update(slightlyFarther).contains(cell));

  LodQuadtree moving;
  CHECK(moving.update(near).contains(child));
  CHECK(moving.update(slightlyFarther).contains(child));
  CHECK(moving.update(farAway).contains(cell));
}

TEST_CASE("cells overlap only inside the same root cell")
{
  const LodCell column{-33, 64, 0};
  const LodCell root = lodRootCell(column);

  CHECK(root == LodCell{-2, 2, LOD_MAX_LEVEL});
  CHECK(lodCellsOverlap(column, root));
  CHECK(lodRootCell(LodCell{-9, 16, 2}) == root);
  CHECK(lodCellsOverlap(LodCell{-9, 16, 2}, column));
  CHECK_FALSE(lodCellsOverlap(LodCell{-8, 16, 2}, column));
  CHECK(lodRootCell(root) == root);
}

TEST_CASE("cells load nearest first with finer levels breaking ties")
{
  const glm::vec2 viewer{0.5f, 0.5f};
  const LodCell nearColumn{1, 0, 0};
  const LodCell farColumn{5, 0, 0};
  const LodCell nearCoarse{1, 0, 2};
  const LodCell coveringCoarse{0, 0, 1};
  const LodCell coveringColumn{0, 0, 0};

  CHECK(lodCellLoadsBefore(nearColumn, farColumn, viewer));
  CHECK_FALSE(lodCellLoadsBefore(farColumn, nearColumn, viewer));
  CHECK(lodCellLoadsBefore(nearCoarse, farColumn, viewer));
  CHECK(lodCellLoadsBefore(coveringColumn, coveringCoarse, viewer));
  CHECK_FALSE(lodCellLoadsBefore(coveringCoarse, coveringColumn, viewer));
  CHECK_FALSE(lodCellLoadsBefore(nearColumn, nearColumn, viewer));
}
