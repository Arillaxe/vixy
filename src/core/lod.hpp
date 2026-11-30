#ifndef LOD_HPP
#define LOD_HPP

#include <core/chunk.hpp>
#include <core/voxel.hpp>
#include <cstddef>
#include <functional>
#include <unordered_set>

constexpr int LOD_MAX_LEVEL = 5;
constexpr int LOD0_RADIUS = 24;
constexpr int LOD_RING_CELLS = 8;
constexpr float LOD_HYSTERESIS = 1.25f;

struct LodCell
{
  int x;
  int z;
  int level;

  bool operator==(const LodCell &other) const = default;

  int size() const { return 1 << level; }
};

template <>
struct std::hash<LodCell>
{
  size_t operator()(const LodCell &cell) const noexcept
  {
    size_t seed = std::hash<int>{}(cell.x);
    seed = seed * 31 + std::hash<int>{}(cell.z);
    seed = seed * 31 + std::hash<int>{}(cell.level);
    return seed;
  }
};

constexpr float lodSplitDistance(int level)
{
  return static_cast<float>(LOD0_RADIUS + LOD_RING_CELLS * ((1 << level) - 2));
}

constexpr float LOD_COVERAGE_RADIUS = lodSplitDistance(LOD_MAX_LEVEL + 1);
constexpr float LOD_COVERAGE_WORLD_RADIUS = LOD_COVERAGE_RADIUS * CHUNK_SIZE * VOXEL_SIZE;
constexpr float FOG_END = LOD_COVERAGE_WORLD_RADIUS * 0.9f;
constexpr float FOG_START = FOG_END * 0.4f;
constexpr float DETAIL_FADE_START = lodSplitDistance(2) * CHUNK_SIZE * VOXEL_SIZE;
constexpr float DETAIL_FADE_END = lodSplitDistance(3) * CHUNK_SIZE * VOXEL_SIZE;
constexpr int LOD_SMOOTH_NORMAL_MAX_LEVEL = 2;
constexpr int LOD_HEIGHTFIELD_MIN_LEVEL = 3;

static_assert(lodSplitDistance(1) == LOD0_RADIUS);

float lodCellDistance(const LodCell &cell, const glm::vec2 &viewer);
bool lodCellLoadsBefore(const LodCell &a, const LodCell &b, const glm::vec2 &viewer);
bool lodCellsOverlap(const LodCell &a, const LodCell &b);
LodCell lodRootCell(const LodCell &cell);

class LodQuadtree
{
private:
  std::unordered_set<LodCell> splitCells;
  std::unordered_set<LodCell> topCells;

  void addLeaves(const LodCell &cell, const glm::vec2 &viewer, std::unordered_set<LodCell> &leaves, std::unordered_set<LodCell> &split) const;

public:
  std::unordered_set<LodCell> update(const glm::vec2 &viewer);
};

#endif // LOD_HPP
