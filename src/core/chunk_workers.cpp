#include <core/chunk_workers.hpp>
#include <core/heightfield_mesh.hpp>

namespace
{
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

    std::vector<CoarseChunkMesh> meshes;
    meshes.reserve(chunkYs.size());

    for (int y : chunkYs)
    {
      Chunk chunk = generator.generateChunk(cell.x, y, cell.z, heightmap, step);
      placeTrees(chunk, trees, step);
      meshes.push_back({y, meshGenerator.getChunkMesh(chunk, getCoarseBorders(heightmap, y), smoothHeights)});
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
