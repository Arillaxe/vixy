#include <core/lod.hpp>
#include <core/math.hpp>
#include <cmath>

float lodCellDistance(const LodCell &cell, const glm::vec2 &viewer)
{
  const float size = static_cast<float>(cell.size());
  const glm::vec2 min = glm::vec2(cell.x, cell.z) * size;
  const glm::vec2 nearest = glm::clamp(viewer, min, min + size);

  return glm::length(viewer - nearest);
}

bool lodCellLoadsBefore(const LodCell &a, const LodCell &b, const glm::vec2 &viewer)
{
  const float distanceA = lodCellDistance(a, viewer);
  const float distanceB = lodCellDistance(b, viewer);

  if (distanceA != distanceB)
    return distanceA < distanceB;

  return a.level < b.level;
}

bool lodCellsOverlap(const LodCell &a, const LodCell &b)
{
  const glm::ivec2 aMin = glm::ivec2(a.x, a.z) * a.size();
  const glm::ivec2 bMin = glm::ivec2(b.x, b.z) * b.size();
  const glm::ivec2 aMax = aMin + a.size();
  const glm::ivec2 bMax = bMin + b.size();

  return aMin.x < bMax.x && bMin.x < aMax.x && aMin.y < bMax.y && bMin.y < aMax.y;
}

LodCell lodRootCell(const LodCell &cell)
{
  const int ratio = 1 << (LOD_MAX_LEVEL - cell.level);

  return {floorDiv(cell.x, ratio), floorDiv(cell.z, ratio), LOD_MAX_LEVEL};
}

std::unordered_set<LodCell> LodQuadtree::update(const glm::vec2 &viewer)
{
  std::unordered_set<LodCell> leaves;
  std::unordered_set<LodCell> split;
  std::unordered_set<LodCell> top;

  const int topSize = 1 << LOD_MAX_LEVEL;
  const float reach = LOD_COVERAGE_RADIUS * LOD_HYSTERESIS;
  const int minX = floorDiv(static_cast<int>(std::floor(viewer.x - reach)), topSize);
  const int maxX = floorDiv(static_cast<int>(std::floor(viewer.x + reach)), topSize);
  const int minZ = floorDiv(static_cast<int>(std::floor(viewer.y - reach)), topSize);
  const int maxZ = floorDiv(static_cast<int>(std::floor(viewer.y + reach)), topSize);

  for (int x = minX; x <= maxX; x++)
  {
    for (int z = minZ; z <= maxZ; z++)
    {
      const LodCell cell{x, z, LOD_MAX_LEVEL};
      const float limit = LOD_COVERAGE_RADIUS * (topCells.contains(cell) ? LOD_HYSTERESIS : 1.0f);

      if (lodCellDistance(cell, viewer) >= limit)
        continue;

      top.insert(cell);
      addLeaves(cell, viewer, leaves, split);
    }
  }

  topCells = std::move(top);
  splitCells = std::move(split);

  return leaves;
}

void LodQuadtree::addLeaves(const LodCell &cell, const glm::vec2 &viewer, std::unordered_set<LodCell> &leaves, std::unordered_set<LodCell> &split) const
{
  if (cell.level > 0)
  {
    const float limit = lodSplitDistance(cell.level) * (splitCells.contains(cell) ? LOD_HYSTERESIS : 1.0f);

    if (lodCellDistance(cell, viewer) < limit)
    {
      split.insert(cell);

      for (int dx = 0; dx < 2; dx++)
      {
        for (int dz = 0; dz < 2; dz++)
          addLeaves({cell.x * 2 + dx, cell.z * 2 + dz, cell.level - 1}, viewer, leaves, split);
      }

      return;
    }
  }

  leaves.insert(cell);
}
