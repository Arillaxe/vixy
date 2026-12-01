#ifndef WATER_FLOW_HPP
#define WATER_FLOW_HPP

#include <core/world.hpp>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <vector>

constexpr int WATER_FLOW_CELLS_PER_STEP = 64;
constexpr int WATER_FLOW_EDIT_BUDGET = 4096;

constexpr float WATER_SURFACE_DROP = static_cast<float>(VOXEL_SIZE) / 16.0f;

bool isPositionInWater(World &world, const glm::vec3 &position);

class WaterFlow
{
private:
  struct PendingCell
  {
    glm::ivec3 voxel;
    uint32_t source;
  };

  std::deque<PendingCell> pending;
  std::unordered_set<glm::ivec3> queued;
  std::unordered_map<uint32_t, int> budgets;
  uint32_t nextSource = 0;

  void enqueue(const glm::ivec3 &voxel, uint32_t source);

public:
  static bool canFill(World &world, const glm::ivec3 &voxel);

  void notifyChanged(const glm::ivec3 &voxel);
  std::vector<glm::ivec3> step(World &world, int maxCells = WATER_FLOW_CELLS_PER_STEP);
  void dropColumn(int chunkX, int chunkZ);
  bool empty() const { return pending.empty(); }
  size_t pendingCount() const { return pending.size(); }
};

#endif // WATER_FLOW_HPP
