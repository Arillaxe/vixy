#include <core/chunk_workers.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/thread_priority.hpp>
#include <core/math.hpp>

namespace
{
  ChunkBorders getCoarseBorders(const ChunkGenerator &generator, const LodCell &cell, const Heightmap &heightmap, int chunkY, int step, const Chunk *above, const Chunk *below)
  {
    ChunkBorders borders{};
    borders.lowerWater = false;

    const int aboveY = (chunkY + 1) * CHUNK_SIZE;
    const int belowY = chunkY * CHUNK_SIZE - 1;

    auto filled = [&](int x, int y, int z)
    {
      return y <= heightmap.at(x, z) || isWaterCell(y, step);
    };

    auto verticalFilled = [&](const Chunk *neighbor, int x, int y, int z, int localY)
    {
      return neighbor ? neighbor->voxels[x * CHUNK_SIZE * CHUNK_SIZE + localY * CHUNK_SIZE + z].type != BLOCK_AIR : filled(x, y, z);
    };

    for (int x = 0; x < CHUNK_SIZE; x++)
    {
      for (int z = 0; z < CHUNK_SIZE; z++)
      {
        const int height = heightmap.at(x, z);
        const uint16_t bit = static_cast<uint16_t>(1u << z);

        if (aboveY <= height)
          borders.faces[FACE_POS_Y][x] |= bit;
        if (belowY <= height)
          borders.faces[FACE_NEG_Y][x] |= bit;
        if (verticalFilled(above, x, aboveY, z, 0))
          borders.filled[FACE_POS_Y][x] |= bit;
        if (verticalFilled(below, x, belowY, z, CHUNK_SIZE - 1))
          borders.filled[FACE_NEG_Y][x] |= bit;
      }
    }

    for (int i = 0; i < CHUNK_SIZE; i++)
    {
      for (int j = 0; j < CHUNK_SIZE; j++)
      {
        const int bottom = chunkY * CHUNK_SIZE;
        const uint16_t bit = static_cast<uint16_t>(1u << j);

        if (filled(CHUNK_SIZE, bottom + i, j))
          borders.filled[FACE_POS_X][i] |= bit;
        if (filled(-1, bottom + i, j))
          borders.filled[FACE_NEG_X][i] |= bit;
        if (filled(i, bottom + j, CHUNK_SIZE))
          borders.filled[FACE_POS_Z][i] |= bit;
        if (filled(i, bottom + j, -1))
          borders.filled[FACE_NEG_Z][i] |= bit;
      }
    }

    const int iceCell = waterTopCell(step);

    if (floorDiv(iceCell, CHUNK_SIZE) == chunkY)
    {
      const int iceY = iceCell - chunkY * CHUNK_SIZE;

      auto iceAt = [&](int x, int z)
      {
        return heightmap.at(x, z) < iceCell && generator.isIceColumn(cell.x * CHUNK_SIZE * step + step / 2 + x * step, cell.z * CHUNK_SIZE * step + step / 2 + z * step);
      };

      for (int k = 0; k < CHUNK_SIZE; k++)
      {
        const uint16_t bit = static_cast<uint16_t>(1u << k);

        if (iceAt(CHUNK_SIZE, k))
          borders.ice[FACE_POS_X][iceY] |= bit;
        if (iceAt(-1, k))
          borders.ice[FACE_NEG_X][iceY] |= bit;
        if (iceAt(k, CHUNK_SIZE))
          borders.ice[FACE_POS_Z][k] |= static_cast<uint16_t>(1u << iceY);
        if (iceAt(k, -1))
          borders.ice[FACE_NEG_Z][k] |= static_cast<uint16_t>(1u << iceY);
      }
    }

    for (int x = -1; x <= CHUNK_SIZE; x++)
    {
      for (int z = -1; z <= CHUNK_SIZE; z++)
      {
        const bool inside = x >= 0 && x < CHUNK_SIZE && z >= 0 && z < CHUNK_SIZE;
        const int height = heightmap.at(x, z);

        for (int y = -1; y <= CHUNK_SIZE; y++)
        {
          const bool vertical = y < 0 || y >= CHUNK_SIZE;

          if (inside && !vertical)
            continue;

          const Chunk *neighbor = !inside ? nullptr : y < 0 ? below
                                                            : above;
          const bool occluded = neighbor ? isAoOccluderBlock(neighbor->voxels[x * CHUNK_SIZE * CHUNK_SIZE + (y < 0 ? CHUNK_SIZE - 1 : 0) * CHUNK_SIZE + z].type)
                                         : chunkY * CHUNK_SIZE + y <= height;

          if (occluded)
            borders.setOccluder(x, y, z);
        }
      }
    }

    return borders;
  }

  std::vector<CoarseChunkMesh> generateCoarseCell(const ChunkGenerator &generator, const LodCell &cell)
  {
    const int step = cell.size();

    if (cell.level >= LOD_HEIGHTFIELD_MIN_LEVEL)
    {
      std::vector<CoarseChunkMesh> meshes;
      meshes.push_back({0, generateHeightfieldMesh(generator.getHeightfieldCell(cell.x, cell.z, step), step, glm::ivec2(cell.x, cell.z) * (CHUNK_SIZE * step))});
      return meshes;
    }

    ChunkMeshGenerator meshGenerator;
    Heightmap heightmap = generator.getCoarseHeightmap(cell.x, cell.z, step);
    std::vector<Tree> trees = generator.getCoarseTrees(cell.x, cell.z, step);
    std::vector<int> chunkYs = generator.getRenderChunksYs(heightmap, trees, step);
    const Heightmap *smoothHeights = cell.level <= LOD_SMOOTH_NORMAL_MAX_LEVEL ? &heightmap : nullptr;

    std::vector<Chunk> chunks;
    chunks.reserve(chunkYs.size());

    for (int y : chunkYs)
    {
      chunks.push_back(generator.generateChunk(cell.x, y, cell.z, heightmap, step));
      placeTrees(chunks.back(), trees, step);
    }

    auto chunkAt = [&](int y) -> const Chunk *
    {
      for (const Chunk &chunk : chunks)
      {
        if (chunk.pos.y == y)
          return &chunk;
      }

      return nullptr;
    };

    std::vector<CoarseChunkMesh> meshes;
    meshes.reserve(chunks.size());

    for (Chunk &chunk : chunks)
    {
      const int y = chunk.pos.y;
      meshes.push_back({y, meshGenerator.getChunkMesh(chunk, getCoarseBorders(generator, cell, heightmap, y, step, chunkAt(y + 1), chunkAt(y - 1)), smoothHeights)});
    }

    return meshes;
  }
} // namespace

ChunkJobResult runChunkJob(const ChunkGenerator &generator, const LodCell &cell)
{
  if (cell.level == 0)
    return {cell, generateColumn(generator, cell.x, cell.z)};

  return {cell, generateCoarseCell(generator, cell)};
}

ChunkWorkers::ChunkWorkers(const ChunkGenerator &g, unsigned threadCount) : generator(g)
{
  threads.reserve(threadCount);

  try
  {
    for (unsigned i = 0; i < threadCount; i++)
      threads.emplace_back(&ChunkWorkers::work, this);
  }
  catch (...)
  {
    stop();
    throw;
  }
}

ChunkWorkers::~ChunkWorkers()
{
  stop();
}

void ChunkWorkers::stop()
{
  {
    std::lock_guard lock(mutex);
    stopping = true;
    meshJobs.clear();
    cellJobs.clear();
  }

  condition.notify_all();

  for (auto &thread : threads)
  {
    if (thread.joinable())
      thread.join();
  }
}

std::vector<LodCell> ChunkWorkers::cancelPending()
{
  std::lock_guard lock(mutex);
  std::vector<LodCell> cancelled(cellJobs.begin(), cellJobs.end());
  cellJobs.clear();
  return cancelled;
}

void ChunkWorkers::submit(const std::vector<LodCell> &cells)
{
  if (cells.empty())
    return;

  {
    std::lock_guard lock(mutex);

    if (stopping)
      return;

    cellJobs.insert(cellJobs.end(), cells.begin(), cells.end());
  }

  condition.notify_all();
}

void ChunkWorkers::submitMeshes(std::vector<MeshJob> &&jobs)
{
  if (jobs.empty())
    return;

  {
    std::lock_guard lock(mutex);

    if (stopping)
      return;

    for (auto &job : jobs)
      meshJobs.push_back(std::move(job));
  }

  condition.notify_all();
}

ChunkWorkerResults ChunkWorkers::takeResults()
{
  ChunkWorkerResults taken;

  {
    std::lock_guard lock(mutex);

    if (error)
      std::rethrow_exception(error);

    std::swap(taken, results);
  }

  return taken;
}

void ChunkWorkers::work()
{
  lowerCurrentThreadPriority();

  ChunkMeshGenerator meshGenerator;

  while (true)
  {
    std::optional<MeshJob> meshJob;
    LodCell cell{};

    {
      std::unique_lock lock(mutex);
      condition.wait(lock, [this]
                     { return stopping || !meshJobs.empty() || !cellJobs.empty(); });

      if (stopping)
        return;

      if (!meshJobs.empty())
      {
        meshJob.emplace(std::move(meshJobs.front()));
        meshJobs.pop_front();
      }
      else
      {
        cell = cellJobs.front();
        cellJobs.pop_front();
      }
    }

    try
    {
      if (meshJob)
      {
        MeshJobResult result{
            .pos = meshJob->chunk.pos,
            .revision = meshJob->revision,
            .fade = meshJob->fade,
            .mesh = meshGenerator.getChunkMesh(meshJob->chunk, meshJob->borders),
        };

        std::lock_guard lock(mutex);
        results.meshes.push_back(std::move(result));
      }
      else
      {
        ChunkJobResult result = runChunkJob(generator, cell);

        std::lock_guard lock(mutex);
        results.cells.push_back(std::move(result));
      }
    }
    catch (...)
    {
      std::lock_guard lock(mutex);

      if (!error)
        error = std::current_exception();

      stopping = true;
      meshJobs.clear();
      cellJobs.clear();
      condition.notify_all();
      return;
    }
  }
}
