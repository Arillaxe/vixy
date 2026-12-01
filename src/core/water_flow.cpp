#include <core/water_flow.hpp>
#include <core/block.hpp>
#include <core/chunk_generator.hpp>
#include <core/math.hpp>
#include <array>

namespace
{
  constexpr std::array<glm::ivec3, 4> SIDE_OFFSETS = {{
      {1, 0, 0},
      {-1, 0, 0},
      {0, 0, 1},
      {0, 0, -1},
  }};

  constexpr glm::ivec3 UP{0, 1, 0};
  constexpr glm::ivec3 DOWN{0, -1, 0};

  bool isWater(World &world, const glm::ivec3 &voxel)
  {
    const Voxel *v = world.getVoxel(voxel.x, voxel.y, voxel.z);

    return v && v->type == BLOCK_WATER;
  }
}

bool WaterFlow::canFill(World &world, const glm::ivec3 &voxel)
{
  if (voxel.y >= WATER_LEVEL)
    return false;

  const Voxel *target = world.getVoxel(voxel.x, voxel.y, voxel.z);

  if (!target || target->type != BLOCK_AIR)
    return false;

  if (isWater(world, voxel + UP))
    return true;

  if (voxel.y == WATER_LEVEL - 1 && isWater(world, voxel + DOWN))
    return true;

  for (const glm::ivec3 &offset : SIDE_OFFSETS)
  {
    if (isWater(world, voxel + offset))
      return true;
  }

  return false;
}

void WaterFlow::enqueue(const glm::ivec3 &voxel, uint32_t source)
{
  if (voxel.y >= WATER_LEVEL || !queued.insert(voxel).second)
    return;

  pending.push_back({voxel, source});
}

void WaterFlow::notifyChanged(const glm::ivec3 &voxel)
{
  const uint32_t source = nextSource++;

  budgets[source] = WATER_FLOW_EDIT_BUDGET;
  enqueue(voxel, source);
}

std::vector<glm::ivec3> WaterFlow::step(World &world, int maxCells)
{
  std::vector<glm::ivec3> filled;
  const size_t count = std::min(pending.size(), static_cast<size_t>(maxCells));

  for (size_t i = 0; i < count; ++i)
  {
    const PendingCell cell = pending.front();
    pending.pop_front();
    queued.erase(cell.voxel);

    auto budget = budgets.find(cell.source);

    if (budget == budgets.end() || budget->second <= 0 || !canFill(world, cell.voxel))
      continue;

    const glm::ivec3 chunkPos{floorDiv(cell.voxel.x, CHUNK_SIZE), floorDiv(cell.voxel.y, CHUNK_SIZE), floorDiv(cell.voxel.z, CHUNK_SIZE)};
    Chunk *chunk = world.getChunk(chunkPos.x, chunkPos.y, chunkPos.z);

    chunk->getVoxel(floorMod(cell.voxel.x, CHUNK_SIZE), floorMod(cell.voxel.y, CHUNK_SIZE), floorMod(cell.voxel.z, CHUNK_SIZE)).type = BLOCK_WATER;
    chunk->isEdited = true;
    --budget->second;
    filled.push_back(cell.voxel);

    auto spread = [&](const glm::ivec3 &voxel)
    {
      const Voxel *neighbor = world.getVoxel(voxel.x, voxel.y, voxel.z);

      if (neighbor && neighbor->type == BLOCK_AIR)
        enqueue(voxel, cell.source);
    };

    spread(cell.voxel + DOWN);

    for (const glm::ivec3 &offset : SIDE_OFFSETS)
      spread(cell.voxel + offset);
  }

  if (pending.empty())
    budgets.clear();

  return filled;
}

void WaterFlow::dropColumn(int chunkX, int chunkZ)
{
  std::erase_if(pending, [&](const PendingCell &cell)
                {
                  const bool inColumn = floorDiv(cell.voxel.x, CHUNK_SIZE) == chunkX && floorDiv(cell.voxel.z, CHUNK_SIZE) == chunkZ;

                  if (inColumn)
                    queued.erase(cell.voxel);

                  return inColumn; });

  if (pending.empty())
    budgets.clear();
}

bool isPositionInWater(World &world, const glm::vec3 &position)
{
  const glm::ivec3 voxel{
      static_cast<int>(std::floor(position.x / VOXEL_SIZE)),
      static_cast<int>(std::floor(position.y / VOXEL_SIZE)),
      static_cast<int>(std::floor(position.z / VOXEL_SIZE)),
  };

  const Voxel *cell = world.getVoxel(voxel.x, voxel.y, voxel.z);

  if (!cell || cell->type != BLOCK_WATER)
    return false;

  const Voxel *above = world.getVoxel(voxel.x, voxel.y + 1, voxel.z);

  if (above && (above->type == BLOCK_WATER || above->type == BLOCK_ICE))
    return true;

  return position.y < static_cast<float>((voxel.y + 1) * VOXEL_SIZE) - WATER_SURFACE_DROP;
}
