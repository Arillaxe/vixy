#include <core/chunk_system.hpp>
#include <array>
#include <core/math.hpp>
#include <core/chunk.hpp>
#include <core/voxel.hpp>
#include <core/block.hpp>
#include <core/chunk_mesh.hpp>
#include <core/raycast.hpp>
#include <core/heightfield_mesh.hpp>
#include <algorithm>

namespace
{
  constexpr auto UPLOAD_FLUSH_INTERVAL = std::chrono::milliseconds(16);
  constexpr auto UPDATE_BUDGET = std::chrono::milliseconds(25);
  constexpr auto COLUMN_BUDGET = std::chrono::milliseconds(15);
  constexpr float CHUNK_WORLD_SIZE = CHUNK_SIZE * VOXEL_SIZE;

  constexpr std::array<glm::ivec2, 4> COLUMN_NEIGHBOR_OFFSETS = {{
      {1, 0},
      {-1, 0},
      {0, 1},
      {0, -1},
  }};

  constexpr std::array<glm::ivec3, 6> NEIGHBOR_OFFSETS = {{
      {1, 0, 0},
      {-1, 0, 0},
      {0, 1, 0},
      {0, -1, 0},
      {0, 0, 1},
      {0, 0, -1},
  }};

  ChunkBorders getCoarseBorders(const Heightmap &heightmap, int chunkY)
  {
    ChunkBorders borders{};

    const int above = (chunkY + 1) * CHUNK_SIZE;
    const int below = chunkY * CHUNK_SIZE - 1;

    for (int x = 0; x < CHUNK_SIZE; x++)
    {
      for (int z = 0; z < CHUNK_SIZE; z++)
      {
        const int height = heightmap.at(x, z);
        const uint16_t bit = static_cast<uint16_t>(1u << z);

        if (above <= height)
          borders.faces[FACE_POS_Y][x] |= bit;
        if (below <= height)
          borders.faces[FACE_NEG_Y][x] |= bit;
      }
    }

    return borders;
  }
} // namespace

ChunkSystem::ChunkSystem(GpuResource &resource, glm::vec3 initialViewerPosition, World &w, ThreadQueue<ChunkMeshMessage> &mQueue, ThreadQueue<MeshAllocation> &fQueue, std::pair<vk::raii::Buffer &, vk::raii::Buffer &> b)
    : gpuResource(resource),
      world(w),
      chunkMeshGenerator(w),
      meshQueue(mQueue),
      freeQueue(fQueue),
      viewerPosition(initialViewerPosition),
      buffers(b),
      meshAllocator(gpuResource, buffers.first, buffers.second) {}

void ChunkSystem::run()
{
  try
  {
    loop();
  }
  catch (...)
  {
    error = std::current_exception();
    failed.store(true, std::memory_order_release);
  }
}

void ChunkSystem::rethrowIfFailed()
{
  if (failed.load(std::memory_order_acquire))
    std::rethrow_exception(error);
}

void ChunkSystem::loop()
{
  constexpr auto tickInterval = std::chrono::milliseconds(16);

  auto nextTick = std::chrono::steady_clock::now();

  while (!shouldClose)
  {
    processEdits();

    if (std::chrono::steady_clock::now() >= nextTick)
    {
      auto tickStart = std::chrono::steady_clock::now();

      update();

      nextTick = tickStart + tickInterval;
    }

    // Sleep until the next tick, but wake early for a new edit or close().
    std::unique_lock lock(wakeMutex);
    wakeCondition.wait_until(lock, nextTick, [this]
                             { return wakeRequested || shouldClose; });
    wakeRequested = false;
  }
}

void ChunkSystem::close()
{
  shouldClose = true;
  wake();
}

void ChunkSystem::wake()
{
  {
    std::lock_guard lock(wakeMutex);
    wakeRequested = true;
  }

  wakeCondition.notify_one();
}

void ChunkSystem::pushEdit(BlockEdit edit)
{
  editQueue.push(std::move(edit));
  wake();
}

void ChunkSystem::processFrees()
{
  MeshAllocation allocation{};

  while (freeQueue.tryPop(allocation))
  {
    meshAllocator.free(allocation);
  }
}

void ChunkSystem::processEdits()
{
  processFrees();
  allocationFailed = false;

  BlockEdit edit{};
  bool applied = false;

  while (editQueue.tryPop(edit))
  {
    applyEdit(edit);
    applied = true;
  }

  if (applied)
    flushUploads();
}

void ChunkSystem::queueMessage(ChunkMeshMessage message)
{
  pendingMessages.push_back(std::move(message));
}

void ChunkSystem::flushUploads()
{
  meshAllocator.flush();

  for (auto &message : pendingMessages)
    meshQueue.push(std::move(message));

  pendingMessages.clear();
  lastFlush = std::chrono::steady_clock::now();
}

void ChunkSystem::setViewerPosition(const glm::vec3 &position)
{
  std::lock_guard lock(viewerMutex);
  viewerPosition = position;
}

glm::vec3 ChunkSystem::getViewerPosition()
{
  std::lock_guard lock(viewerMutex);
  return viewerPosition;
}

void ChunkSystem::applyEdit(const BlockEdit &edit)
{
  constexpr float MAX_REACH = 8.0f;

  auto hit = raycast(world, edit.origin, edit.direction, MAX_REACH);

  if (!hit.hit)
    return;

  if (edit.action == BlockEdit::Action::Break)
  {
    setVoxel(hit.voxel, BLOCK_AIR);
    return;
  }

  const glm::ivec3 originVoxel{
      static_cast<int>(std::floor(edit.origin.x / VOXEL_SIZE)),
      static_cast<int>(std::floor(edit.origin.y / VOXEL_SIZE)),
      static_cast<int>(std::floor(edit.origin.z / VOXEL_SIZE)),
  };

  if (hit.previousVoxel == originVoxel)
    return;

  setVoxel(hit.previousVoxel, BLOCK_GRASS);
}

void ChunkSystem::setVoxel(const glm::ivec3 &voxelPos, BlockType type)
{
  const glm::ivec3 chunkPos{
      floorDiv(voxelPos.x, CHUNK_SIZE),
      floorDiv(voxelPos.y, CHUNK_SIZE),
      floorDiv(voxelPos.z, CHUNK_SIZE),
  };

  Chunk *chunk = world.ensureChunk(chunkPos.x, chunkPos.y, chunkPos.z);

  if (!chunk)
    return;

  const glm::ivec3 localPos{
      floorMod(voxelPos.x, CHUNK_SIZE),
      floorMod(voxelPos.y, CHUNK_SIZE),
      floorMod(voxelPos.z, CHUNK_SIZE),
  };

  chunk->getVoxel(localPos.x, localPos.y, localPos.z).type = type;
  chunk->isEdited = true;

  for (const auto &offset : NEIGHBOR_OFFSETS)
  {
    const glm::ivec3 neighborLocal = localPos + offset;

    if (glm::all(glm::greaterThanEqual(neighborLocal, glm::ivec3(0))) &&
        glm::all(glm::lessThan(neighborLocal, glm::ivec3(CHUNK_SIZE))))
      continue;

    const glm::ivec3 neighborPos = chunkPos + offset;

    if (type == BLOCK_AIR && world.isImplicitSolid(neighborPos.x, neighborPos.y, neighborPos.z))
      world.ensureChunk(neighborPos.x, neighborPos.y, neighborPos.z)->isEdited = true;

    if (Chunk *neighbor = world.getChunk(neighborPos.x, neighborPos.y, neighborPos.z))
      remeshChunk(*neighbor, false);
  }

  remeshChunk(*chunk, false);
}

MeshMemoryStats ChunkSystem::getMeshMemoryStats()
{
  std::lock_guard lock(statsMutex);
  return meshMemoryStats;
}

void ChunkSystem::update()
{
  processFrees();
  retryDeferredRemeshes();

  const glm::vec3 position = getViewerPosition();
  const glm::vec2 viewer{position.x / CHUNK_WORLD_SIZE, position.z / CHUNK_WORLD_SIZE};

  const auto desiredCells = lodQuadtree.update(viewer);

  std::unordered_map<LodCell, std::vector<LodCell>> staleByRoot;

  for (const auto &cell : loadedCells)
  {
    if (!desiredCells.contains(cell))
      staleByRoot[lodRootCell(cell)].push_back(cell);
  }

  auto replacesStale = [&staleByRoot](const LodCell &cell)
  {
    auto it = staleByRoot.find(lodRootCell(cell));

    return it != staleByRoot.end() &&
           std::any_of(it->second.begin(), it->second.end(), [&cell](const LodCell &other)
                       { return lodCellsOverlap(cell, other); });
  };

  struct MissingCell
  {
    int priority;
    float distance;
    LodCell cell;
  };

  std::vector<MissingCell> missing;

  for (const auto &cell : desiredCells)
  {
    if (loadedCells.contains(cell))
      continue;

    const int priority = cell.level == 0 ? 0 : replacesStale(cell) ? 1 : 2;
    missing.push_back({priority, lodCellDistance(cell, viewer), cell});
  }

  std::sort(missing.begin(), missing.end(), [](const MissingCell &a, const MissingCell &b)
            {
              if (a.priority != b.priority)
                return a.priority < b.priority;
              return a.distance < b.distance; });

  const auto start = std::chrono::steady_clock::now();
  const auto columnDeadline = start + COLUMN_BUDGET;
  const auto deadline = start + UPDATE_BUDGET;
  std::vector<glm::ivec2> newColumns;

  for (const auto &entry : missing)
  {
    const auto now = std::chrono::steady_clock::now();

    if (now >= deadline || allocationFailed)
      break;

    if (entry.cell.level == 0 && now >= columnDeadline)
      continue;

    processEdits();

    const LodCell &cell = entry.cell;

    if (cell.level == 0)
    {
      world.loadColumn(cell.x, cell.z);
      newColumns.push_back({cell.x, cell.z});
    }
    else if (!loadCoarseCell(cell))
    {
      break;
    }

    loadedCells.insert(cell);

    if (std::chrono::steady_clock::now() - lastFlush >= UPLOAD_FLUSH_INTERVAL)
      flushUploads();
  }

  remeshColumns(newColumns);
  unloadStaleCells(desiredCells);
  flushUploads();

  std::lock_guard lock(statsMutex);
  meshMemoryStats = meshAllocator.getStats();
}

void ChunkSystem::remeshColumns(const std::vector<glm::ivec2> &newColumns)
{
  std::unordered_set<glm::ivec2> dirtyColumns(newColumns.begin(), newColumns.end());

  for (const auto &column : newColumns)
  {
    for (const auto &offset : COLUMN_NEIGHBOR_OFFSETS)
    {
      const glm::ivec2 neighbor = column + offset;

      if (loadedCells.contains(LodCell{neighbor.x, neighbor.y, 0}))
        dirtyColumns.insert(neighbor);
    }
  }

  for (const auto &column : dirtyColumns)
  {
    processEdits();

    for (auto *chunk : world.getColumnChunks(column.x, column.y))
      remeshChunk(*chunk, true);

    if (std::chrono::steady_clock::now() - lastFlush >= UPLOAD_FLUSH_INTERVAL)
      flushUploads();
  }
}

void ChunkSystem::unloadStaleCells(const std::unordered_set<LodCell> &desiredCells)
{
  std::unordered_map<LodCell, std::vector<LodCell>> pendingByRoot;
  std::vector<LodCell> stale;

  for (const auto &cell : desiredCells)
  {
    if (!loadedCells.contains(cell))
      pendingByRoot[lodRootCell(cell)].push_back(cell);
  }

  for (const auto &cell : loadedCells)
  {
    if (!desiredCells.contains(cell))
      stale.push_back(cell);
  }

  for (const auto &cell : stale)
  {
    auto it = pendingByRoot.find(lodRootCell(cell));
    const bool replaced = it == pendingByRoot.end() ||
                          std::none_of(it->second.begin(), it->second.end(), [&cell](const LodCell &other)
                                       { return lodCellsOverlap(cell, other); });

    if (!replaced)
      continue;

    unloadCell(cell);
    loadedCells.erase(cell);
  }
}

bool ChunkSystem::loadCoarseCell(const LodCell &cell)
{
  ChunkGenerator &generator = world.getGenerator();
  const int step = cell.size();

  if (cell.level >= LOD_HEIGHTFIELD_MIN_LEVEL)
  {
    if (!uploadMesh({cell.x, 0, cell.z, cell.level}, generateHeightfieldMesh(generator.getCoarseSurface(cell.x, cell.z, step), step, glm::ivec2(cell.x, cell.z) * (CHUNK_SIZE * step)), true))
      return false;

    coarseChunkYs.insert_or_assign(cell, std::vector<int>{0});
    return true;
  }

  Heightmap heightmap = generator.getCoarseHeightmap(cell.x, cell.z, step);
  std::vector<Tree> trees = generator.getCoarseTrees(cell.x, cell.z, step);
  std::vector<int> chunkYs = generator.getRenderChunksYs(heightmap, trees, step);
  const Heightmap *smoothHeights = cell.level <= LOD_SMOOTH_NORMAL_MAX_LEVEL ? &heightmap : nullptr;

  for (size_t i = 0; i < chunkYs.size(); i++)
  {
    const int y = chunkYs[i];
    Chunk chunk = generator.generateChunk(cell.x, y, cell.z, heightmap, step);
    placeTrees(chunk, trees, step);

    if (!uploadMesh({cell.x, y, cell.z, cell.level}, chunkMeshGenerator.getChunkMesh(chunk, getCoarseBorders(heightmap, y), smoothHeights), true))
    {
      for (size_t j = 0; j < i; j++)
        unloadMesh({cell.x, chunkYs[j], cell.z, cell.level}, false);

      return false;
    }
  }

  coarseChunkYs.insert_or_assign(cell, std::move(chunkYs));
  return true;
}

void ChunkSystem::unloadCell(const LodCell &cell)
{
  if (cell.level == 0)
  {
    std::vector<ChunkMeshKey> keys;

    for (auto *chunk : world.getColumnChunks(cell.x, cell.z))
      keys.push_back(makeChunkMeshKey(chunk->pos, 0));

    world.unloadColumn(cell.x, cell.z);

    for (const auto &offset : COLUMN_NEIGHBOR_OFFSETS)
    {
      const LodCell neighbor{cell.x + offset.x, cell.z + offset.y, 0};

      if (!loadedCells.contains(neighbor))
        continue;

      for (auto *chunk : world.getColumnChunks(neighbor.x, neighbor.z))
        remeshChunk(*chunk, true);
    }

    for (const auto &key : keys)
      unloadMesh(key, true);

    return;
  }

  auto it = coarseChunkYs.find(cell);

  if (it == coarseChunkYs.end())
    return;

  for (int y : it->second)
    unloadMesh({cell.x, y, cell.z, cell.level}, true);

  coarseChunkYs.erase(it);
}

void ChunkSystem::unloadMesh(const ChunkMeshKey &key, bool fade)
{
  if (meshAllocations.erase(key))
    queueMessage(ChunkMeshUnload{key, fade});
}

void ChunkSystem::remeshChunk(Chunk &chunk, bool fade)
{
  if (allocationFailed || !uploadMesh(makeChunkMeshKey(chunk.pos, 0), chunkMeshGenerator.getChunkMesh(chunk), fade))
  {
    deferRemesh(chunk.pos, fade);
    return;
  }

  chunk.isMeshed = true;
  deferredRemeshes.erase(chunk.pos);
}

void ChunkSystem::deferRemesh(const glm::ivec3 &pos, bool fade)
{
  auto [it, inserted] = deferredRemeshes.try_emplace(pos, fade);

  if (!inserted)
    it->second = it->second && fade;
}

void ChunkSystem::retryDeferredRemeshes()
{
  std::vector<std::pair<glm::ivec3, bool>> pending(deferredRemeshes.begin(), deferredRemeshes.end());

  for (const auto &[pos, fade] : pending)
  {
    Chunk *chunk = world.getChunk(pos.x, pos.y, pos.z);

    if (!chunk)
    {
      deferredRemeshes.erase(pos);
      continue;
    }

    allocationFailed = false;
    remeshChunk(*chunk, fade);
  }

  allocationFailed = false;
}

bool ChunkSystem::uploadMesh(const ChunkMeshKey &key, const ChunkMesh &mesh, bool fade)
{
  if (mesh.vertices.empty() || mesh.indices.empty())
  {
    unloadMesh(key, fade);
    return true;
  }

  if (meshAllocator.needsFlush(mesh.vertices.size(), mesh.indices.size()))
    flushUploads();

  auto meshAllocation = meshAllocator.allocate(mesh);

  if (!meshAllocation)
  {
    allocationFailed = true;
    return false;
  }

  meshAllocation->key = key;

  meshAllocations.insert_or_assign(key, *meshAllocation);
  queueMessage(ChunkMeshLoad{*meshAllocation, fade});
  return true;
}
