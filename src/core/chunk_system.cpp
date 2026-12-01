#include <core/chunk_system.hpp>
#include <array>
#include <core/math.hpp>
#include <core/chunk.hpp>
#include <core/voxel.hpp>
#include <core/block.hpp>
#include <core/chunk_mesh.hpp>
#include <core/raycast.hpp>
#include <core/biome_tint.hpp>
#include <algorithm>

namespace
{
  constexpr auto UPLOAD_FLUSH_INTERVAL = std::chrono::milliseconds(16);
  constexpr auto UPDATE_BUDGET = std::chrono::milliseconds(25);
  constexpr double COLUMN_COST_SMOOTHING = 0.2;
  constexpr size_t JOBS_PER_WORKER = 48;
  constexpr float CHUNK_WORLD_SIZE = CHUNK_SIZE * VOXEL_SIZE;
  constexpr auto WATER_FLOW_INTERVAL = std::chrono::milliseconds(100);

  constexpr std::array<glm::ivec2, 8> COLUMN_NEIGHBOR_OFFSETS = {{
      {1, 0},
      {-1, 0},
      {0, 1},
      {0, -1},
      {1, 1},
      {1, -1},
      {-1, 1},
      {-1, -1},
  }};

  bool touchesNeighbor(int local, int offset)
  {
    if (offset < 0)
      return local == 0;
    if (offset > 0)
      return local == CHUNK_SIZE - 1;
    return true;
  }

  unsigned getWorkerCount()
  {
    const unsigned hardwareThreads = std::thread::hardware_concurrency();

    return hardwareThreads > 3 ? hardwareThreads - 2 : 1;
  }
} // namespace

ChunkSystem::ChunkSystem(GpuResource &resource, glm::vec3 initialViewerPosition, World &w, ThreadQueue<ChunkMeshMessage> &mQueue, ThreadQueue<MeshAllocation> &fQueue, std::pair<vk::raii::Buffer &, vk::raii::Buffer &> b)
    : gpuResource(resource),
      world(w),
      chunkMeshGenerator(w),
      workers(w.getGenerator(), getWorkerCount()),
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

  workers.stop();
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

  std::unordered_set<glm::ivec3> dirtyChunks;

  if (edit.action == BlockEdit::Action::Break)
  {
    writeVoxel(hit.voxel, BLOCK_AIR, dirtyChunks);
    waterFlow.notifyChanged(hit.voxel);
    remeshDirty(dirtyChunks);
    return;
  }

  const glm::ivec3 originVoxel{
      static_cast<int>(std::floor(edit.origin.x / VOXEL_SIZE)),
      static_cast<int>(std::floor(edit.origin.y / VOXEL_SIZE)),
      static_cast<int>(std::floor(edit.origin.z / VOXEL_SIZE)),
  };

  if (hit.previousVoxel == originVoxel)
    return;

  writeVoxel(hit.previousVoxel, BLOCK_GRASS, dirtyChunks);
  remeshDirty(dirtyChunks);
}

void ChunkSystem::writeVoxel(const glm::ivec3 &voxelPos, BlockType type, std::unordered_set<glm::ivec3> &dirtyChunks)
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

  if (!isOpaqueBlock(type))
  {
    for (int axis = 0; axis < 3; axis++)
    {
      for (int sign : {-1, 1})
      {
        glm::ivec3 offset(0);
        offset[axis] = sign;

        if (!touchesNeighbor(localPos[axis], sign))
          continue;

        const glm::ivec3 neighborPos = chunkPos + offset;

        if (world.isImplicitSolid(neighborPos.x, neighborPos.y, neighborPos.z))
          world.ensureChunk(neighborPos.x, neighborPos.y, neighborPos.z)->isEdited = true;
      }
    }
  }

  markVoxelDirty(voxelPos, dirtyChunks);
}

void ChunkSystem::markVoxelDirty(const glm::ivec3 &voxelPos, std::unordered_set<glm::ivec3> &dirtyChunks)
{
  const glm::ivec3 chunkPos{
      floorDiv(voxelPos.x, CHUNK_SIZE),
      floorDiv(voxelPos.y, CHUNK_SIZE),
      floorDiv(voxelPos.z, CHUNK_SIZE),
  };

  const glm::ivec3 localPos{
      floorMod(voxelPos.x, CHUNK_SIZE),
      floorMod(voxelPos.y, CHUNK_SIZE),
      floorMod(voxelPos.z, CHUNK_SIZE),
  };

  for (int dx = -1; dx <= 1; dx++)
  {
    for (int dy = -1; dy <= 1; dy++)
    {
      for (int dz = -1; dz <= 1; dz++)
      {
        const glm::ivec3 offset{dx, dy, dz};

        if (offset == glm::ivec3(0) || !touchesNeighbor(localPos.x, dx) || !touchesNeighbor(localPos.y, dy) || !touchesNeighbor(localPos.z, dz))
          continue;

        dirtyChunks.insert(chunkPos + offset);
      }
    }
  }

  dirtyChunks.insert(chunkPos);
}

void ChunkSystem::remeshDirty(const std::unordered_set<glm::ivec3> &dirtyChunks)
{
  for (const glm::ivec3 &pos : dirtyChunks)
  {
    if (Chunk *chunk = world.getChunk(pos.x, pos.y, pos.z))
      remeshChunk(*chunk, false);
  }
}

void ChunkSystem::stepWaterFlow()
{
  const auto now = std::chrono::steady_clock::now();

  if (waterFlow.empty())
  {
    nextFlowStep = now + WATER_FLOW_INTERVAL;
    return;
  }

  if (now < nextFlowStep)
    return;

  nextFlowStep = now + WATER_FLOW_INTERVAL;

  std::unordered_set<glm::ivec3> dirtyChunks;

  for (const glm::ivec3 &voxel : waterFlow.step(world))
    markVoxelDirty(voxel, dirtyChunks);

  remeshDirty(dirtyChunks);
}

void ChunkSystem::updateViewerInWater(const glm::vec3 &position)
{
  const Voxel *voxel = world.getVoxel(
      static_cast<int>(std::floor(position.x / VOXEL_SIZE)),
      static_cast<int>(std::floor(position.y / VOXEL_SIZE)),
      static_cast<int>(std::floor(position.z / VOXEL_SIZE)));

  viewerInWater.store(voxel && voxel->type == BLOCK_WATER, std::memory_order_relaxed);
}

void ChunkSystem::updateViewerClimate(const glm::vec3 &position)
{
  const Climate climate = world.getGenerator().getClimate(
      static_cast<int>(std::floor(position.x / VOXEL_SIZE)),
      static_cast<int>(std::floor(position.z / VOXEL_SIZE)));

  viewerTemperature.store(climate.temperature, std::memory_order_relaxed);
  viewerHumidity.store(climate.humidity, std::memory_order_relaxed);
  viewerJungleWeight.store(climate.jungleWeight, std::memory_order_relaxed);
  viewerDesertWeight.store(climate.desertWeight, std::memory_order_relaxed);
  viewerColdWeight.store(climate.coldWeight, std::memory_order_relaxed);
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

  stepWaterFlow();

  const auto desiredCells = lodQuadtree.update(viewer);
  const auto deadline = std::chrono::steady_clock::now() + UPDATE_BUDGET;

  ChunkWorkerResults results = workers.takeResults();

  for (auto &result : results.cells)
    readyResults.push_back(std::move(result));

  integrateMeshResults(results.meshes);

  const std::vector<glm::ivec2> newColumns = integrateResults(desiredCells, viewer, deadline);

  if (!newColumns.empty())
  {
    const auto meshStart = std::chrono::steady_clock::now();

    remeshColumns(newColumns);

    for (const auto &column : newColumns)
      finishColumnIfMeshed(column);

    const double millis = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - meshStart).count();
    columnMeshMillis += (millis / static_cast<double>(newColumns.size()) - columnMeshMillis) * COLUMN_COST_SMOOTHING;
  }

  unloadStaleCells(desiredCells);
  submitMeshRequests(viewer);
  requestMissingCells(desiredCells, viewer);
  flushUploads();
  updateViewerInWater(position);
  updateViewerClimate(position);

  std::lock_guard lock(statsMutex);
  meshMemoryStats = meshAllocator.getStats();
}

std::vector<glm::ivec2> ChunkSystem::integrateResults(const std::unordered_set<LodCell> &desiredCells, const glm::vec2 &viewer, std::chrono::steady_clock::time_point deadline)
{
  std::stable_sort(readyResults.begin(), readyResults.end(), [&viewer](const ChunkJobResult &a, const ChunkJobResult &b)
                   { return lodCellLoadsBefore(a.cell, b.cell, viewer); });

  const auto columnCost = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double, std::milli>(columnMeshMillis));
  std::vector<glm::ivec2> newColumns;
  std::vector<ChunkJobResult> kept;
  bool uploadFailed = false;
  bool progressed = false;

  for (auto &result : readyResults)
  {
    const LodCell cell = result.cell;

    if (!desiredCells.contains(cell) || isCellPresent(cell))
    {
      inFlightCells.erase(cell);
      continue;
    }

    const bool isColumn = cell.level == 0;
    const auto pendingColumnCost = columnCost * static_cast<long long>(newColumns.size() + (isColumn ? 1 : 0));
    const bool overBudget = progressed && std::chrono::steady_clock::now() + pendingColumnCost >= deadline;
    const bool deferred = overBudget || (!isColumn && (uploadFailed || allocationFailed));

    if (deferred)
    {
      kept.push_back(std::move(result));
      continue;
    }

    progressed = true;
    processEdits();

    if (isColumn)
    {
      world.insertColumn(std::move(std::get<GeneratedColumn>(result.data)));
      meshingColumns.insert({cell.x, cell.z});
      newColumns.push_back({cell.x, cell.z});
      inFlightCells.erase(cell);
      continue;
    }

    if (!uploadCoarseCell(cell, std::get<std::vector<CoarseChunkMesh>>(result.data)))
    {
      uploadFailed = true;
      kept.push_back(std::move(result));
      continue;
    }

    loadedCells.insert(cell);
    inFlightCells.erase(cell);

    if (std::chrono::steady_clock::now() - lastFlush >= UPLOAD_FLUSH_INTERVAL)
      flushUploads();
  }

  readyResults = std::move(kept);
  return newColumns;
}

void ChunkSystem::integrateMeshResults(std::vector<MeshJobResult> &results)
{
  bool uploadFailed = false;

  for (auto &result : results)
  {
    processEdits();

    auto it = pendingMeshes.find(result.pos);

    if (it == pendingMeshes.end() || it->second != result.revision)
      continue;

    Chunk *chunk = world.getChunk(result.pos.x, result.pos.y, result.pos.z);

    if (chunk && (uploadFailed || allocationFailed || !uploadMesh(makeChunkMeshKey(result.pos, 0), result.mesh, result.fade)))
    {
      uploadFailed = true;
      deferRemesh(result.pos, result.fade);
    }
    else if (chunk)
    {
      chunk->isMeshed = true;
      deferredRemeshes.erase(result.pos);
    }

    cancelMeshRequest(result.pos);

    if (std::chrono::steady_clock::now() - lastFlush >= UPLOAD_FLUSH_INTERVAL)
      flushUploads();
  }
}

bool ChunkSystem::isCellPresent(const LodCell &cell) const
{
  return loadedCells.contains(cell) || (cell.level == 0 && world.hasColumn(cell.x, cell.z));
}

void ChunkSystem::requestMesh(const Chunk &chunk, bool fade)
{
  const uint64_t revision = ++nextMeshRevision;

  if (pendingMeshes.insert_or_assign(chunk.pos, revision).second)
    pendingColumnMeshes[{chunk.pos.x, chunk.pos.z}]++;

  meshRequests.push_back({
      .revision = revision,
      .fade = fade,
      .chunk = chunk,
      .borders = chunkMeshGenerator.getWorldBorders(chunk),
  });
}

void ChunkSystem::cancelMeshRequest(const glm::ivec3 &pos)
{
  if (!pendingMeshes.erase(pos))
    return;

  const glm::ivec2 column{pos.x, pos.z};
  auto it = pendingColumnMeshes.find(column);

  if (it != pendingColumnMeshes.end() && --it->second <= 0)
  {
    pendingColumnMeshes.erase(it);
    finishColumnIfMeshed(column);
  }
}

void ChunkSystem::finishColumnIfMeshed(const glm::ivec2 &column)
{
  if (pendingColumnMeshes.contains(column) || !meshingColumns.erase(column))
    return;

  loadedCells.insert(LodCell{column.x, column.y, 0});
}

void ChunkSystem::requestMissingCells(const std::unordered_set<LodCell> &desiredCells, const glm::vec2 &viewer)
{
  for (const auto &cell : workers.cancelPending())
    inFlightCells.erase(cell);

  const size_t capacity = JOBS_PER_WORKER * workers.getThreadCount();
  const size_t blockedUploads = static_cast<size_t>(std::count_if(readyResults.begin(), readyResults.end(), [](const ChunkJobResult &result)
                                                                  { return result.cell.level != 0; }));
  const size_t columnBusy = inFlightCells.size() - std::min(inFlightCells.size(), blockedUploads);

  if (columnBusy >= capacity)
    return;

  std::vector<LodCell> missing;

  for (const auto &cell : desiredCells)
  {
    if (!isCellPresent(cell) && !inFlightCells.contains(cell))
      missing.push_back(cell);
  }

  const size_t columnSlots = capacity - columnBusy;
  size_t coarseSlots = capacity - std::min(capacity, inFlightCells.size());

  std::sort(missing.begin(), missing.end(), [&viewer](const LodCell &a, const LodCell &b)
            { return lodCellLoadsBefore(a, b, viewer); });

  std::vector<LodCell> requests;
  requests.reserve(std::min(missing.size(), columnSlots));

  for (const LodCell &cell : missing)
  {
    if (requests.size() >= columnSlots)
      break;

    if (cell.level != 0)
    {
      if (coarseSlots == 0)
        continue;

      coarseSlots--;
    }

    requests.push_back(cell);
    inFlightCells.insert(cell);
  }

  workers.submit(requests);
}

void ChunkSystem::submitMeshRequests(const glm::vec2 &viewer)
{
  std::stable_sort(meshRequests.begin(), meshRequests.end(), [&viewer](const MeshJob &a, const MeshJob &b)
                   { return lodCellDistance(LodCell{a.chunk.pos.x, a.chunk.pos.z, 0}, viewer) <
                            lodCellDistance(LodCell{b.chunk.pos.x, b.chunk.pos.z, 0}, viewer); });

  workers.submitMeshes(std::move(meshRequests));
  meshRequests.clear();
}

void ChunkSystem::remeshColumns(const std::vector<glm::ivec2> &newColumns)
{
  std::unordered_set<glm::ivec2> dirtyColumns(newColumns.begin(), newColumns.end());

  for (const auto &column : newColumns)
  {
    for (const auto &offset : COLUMN_NEIGHBOR_OFFSETS)
    {
      const glm::ivec2 neighbor = column + offset;

      if (world.hasColumn(neighbor.x, neighbor.y))
        dirtyColumns.insert(neighbor);
    }
  }

  for (const auto &column : dirtyColumns)
  {
    processEdits();

    for (auto *chunk : world.getColumnChunks(column.x, column.y))
      requestMesh(*chunk, true);
  }
}

void ChunkSystem::unloadStaleCells(const std::unordered_set<LodCell> &desiredCells)
{
  std::vector<glm::ivec2> abandoned;

  for (const auto &column : meshingColumns)
  {
    if (!desiredCells.contains(LodCell{column.x, column.y, 0}))
      abandoned.push_back(column);
  }

  for (const auto &column : abandoned)
  {
    meshingColumns.erase(column);
    unloadCell(LodCell{column.x, column.y, 0});
  }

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

bool ChunkSystem::uploadCoarseCell(const LodCell &cell, const std::vector<CoarseChunkMesh> &meshes)
{
  std::vector<int> chunkYs;
  chunkYs.reserve(meshes.size());

  for (const auto &[y, mesh] : meshes)
  {
    if (!uploadMesh({cell.x, y, cell.z, cell.level}, mesh, true))
    {
      for (int uploadedY : chunkYs)
        unloadMesh({cell.x, uploadedY, cell.z, cell.level}, false);

      return false;
    }

    chunkYs.push_back(y);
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
    {
      keys.push_back(makeChunkMeshKey(chunk->pos, 0));
      cancelMeshRequest(chunk->pos);
      deferredRemeshes.erase(chunk->pos);
    }

    waterFlow.dropColumn(cell.x, cell.z);
    world.unloadColumn(cell.x, cell.z);

    for (const auto &offset : COLUMN_NEIGHBOR_OFFSETS)
    {
      const glm::ivec2 neighbor{cell.x + offset.x, cell.z + offset.y};

      if (!world.hasColumn(neighbor.x, neighbor.y))
        continue;

      for (auto *chunk : world.getColumnChunks(neighbor.x, neighbor.y))
        requestMesh(*chunk, true);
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
  cancelMeshRequest(chunk.pos);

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
  queueMessage(ChunkMeshLoad{*meshAllocation, fade, biomeCornersForKey(world.getGenerator(), key)});
  return true;
}
