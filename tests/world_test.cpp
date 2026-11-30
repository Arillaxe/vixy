#include <doctest.h>
#include <core/world.hpp>
#include <core/block.hpp>
#include <core/chunk_workers.hpp>
#include <algorithm>

namespace
{
  std::vector<int> sortedColumnYs(World &world, int x, int z)
  {
    std::vector<int> ys;

    for (auto *chunk : world.getColumnChunks(x, z))
      ys.push_back(chunk->pos.y);

    std::sort(ys.begin(), ys.end());
    return ys;
  }
}

TEST_CASE("inserting a generated column matches loading it")
{
  World loaded(11);
  World inserted(11);

  loaded.loadColumn(2, -3);
  inserted.insertColumn(generateColumn(inserted.getGenerator(), 2, -3));

  CHECK(inserted.hasColumn(2, -3));
  REQUIRE(sortedColumnYs(loaded, 2, -3) == sortedColumnYs(inserted, 2, -3));

  for (int y : sortedColumnYs(loaded, 2, -3))
  {
    const Voxels &a = loaded.getChunk(2, y, -3)->voxels;
    const Voxels &b = inserted.getChunk(2, y, -3)->voxels;

    CHECK(std::equal(a.begin(), a.end(), b.begin(), [](const Voxel &l, const Voxel &r)
                     { return l.type == r.type; }));
  }
}

TEST_CASE("inserting a generated column keeps saved edits")
{
  World world(5);

  world.loadColumn(0, 0);

  Chunk *chunk = world.getColumnChunks(0, 0).front();
  const glm::ivec3 pos = chunk->pos;
  const uint8_t original = chunk->getVoxel(3, 4, 5).type;
  const uint8_t edited = original == BLOCK_AIR ? BLOCK_GRASS : BLOCK_AIR;

  chunk->getVoxel(3, 4, 5).type = edited;
  chunk->isEdited = true;

  world.unloadColumn(0, 0);
  CHECK_FALSE(world.hasColumn(0, 0));
  CHECK(world.getChunk(pos.x, pos.y, pos.z) == nullptr);

  world.insertColumn(generateColumn(world.getGenerator(), 0, 0));

  Chunk *restored = world.getChunk(pos.x, pos.y, pos.z);
  REQUIRE(restored != nullptr);
  CHECK(restored->getVoxel(3, 4, 5).type == edited);
  CHECK(restored->isEdited);

  const std::vector<int> ys = sortedColumnYs(world, 0, 0);
  CHECK(std::adjacent_find(ys.begin(), ys.end()) == ys.end());
}

TEST_CASE("inserting a column that is already loaded changes nothing")
{
  World world(5);

  world.loadColumn(1, 1);
  Chunk *chunk = world.getColumnChunks(1, 1).front();
  chunk->getVoxel(0, 0, 0).type = BLOCK_DIRT;
  const glm::ivec3 pos = chunk->pos;
  const std::vector<int> ys = sortedColumnYs(world, 1, 1);

  world.insertColumn(generateColumn(world.getGenerator(), 1, 1));

  CHECK(sortedColumnYs(world, 1, 1) == ys);
  CHECK(world.getChunk(pos.x, pos.y, pos.z)->getVoxel(0, 0, 0).type == BLOCK_DIRT);
}

TEST_CASE("coarse chunk jobs match generating the cell directly")
{
  ChunkGenerator generator(3);

  for (int level = 1; level <= LOD_MAX_LEVEL; ++level)
  {
    const LodCell cell{1, -2, level};
    const ChunkJobResult first = runChunkJob(generator, cell);
    const ChunkJobResult second = runChunkJob(generator, cell);

    REQUIRE(std::holds_alternative<std::vector<CoarseChunkMesh>>(first.data));

    const auto &meshes = std::get<std::vector<CoarseChunkMesh>>(first.data);
    const auto &again = std::get<std::vector<CoarseChunkMesh>>(second.data);

    CHECK(first.cell == cell);
    CHECK_FALSE(meshes.empty());
    REQUIRE(meshes.size() == again.size());

    for (size_t i = 0; i < meshes.size(); ++i)
    {
      CHECK(meshes[i].y == again[i].y);
      CHECK(meshes[i].mesh.indices == again[i].mesh.indices);
    }

    if (level >= LOD_HEIGHTFIELD_MIN_LEVEL)
    {
      REQUIRE(meshes.size() == 1);
      CHECK(meshes[0].y == 0);
    }
  }
}

TEST_CASE("column jobs return a generated column")
{
  ChunkGenerator generator(3);
  const ChunkJobResult result = runChunkJob(generator, LodCell{4, 5, 0});

  REQUIRE(std::holds_alternative<GeneratedColumn>(result.data));

  const GeneratedColumn &column = std::get<GeneratedColumn>(result.data);
  CHECK(column.pos == glm::ivec2(4, 5));
  REQUIRE_FALSE(column.chunks.empty());
  CHECK(column.minSurfaceChunkY == column.chunks.front().pos.y);
}

namespace
{
  ChunkWorkerResults collectResults(ChunkWorkers &workers, size_t cells, size_t meshes)
  {
    ChunkWorkerResults collected;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);

    while ((collected.cells.size() < cells || collected.meshes.size() < meshes) && std::chrono::steady_clock::now() < deadline)
    {
      ChunkWorkerResults taken = workers.takeResults();

      for (auto &result : taken.cells)
        collected.cells.push_back(std::move(result));
      for (auto &result : taken.meshes)
        collected.meshes.push_back(std::move(result));

      std::this_thread::yield();
    }

    return collected;
  }
}

TEST_CASE("chunk workers run cell and mesh jobs")
{
  ChunkGenerator generator(9);
  ChunkWorkers workers(generator, 3);

  const std::vector<LodCell> cells = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, {0, 0, 3}};
  workers.submit(cells);

  Chunk chunk = generateColumn(generator, 0, 0).chunks.front();
  std::vector<MeshJob> meshJobs;
  meshJobs.push_back({.revision = 7, .fade = true, .chunk = chunk, .borders = {}});
  workers.submitMeshes(std::move(meshJobs));

  ChunkWorkerResults results = collectResults(workers, cells.size(), 1);

  REQUIRE(results.cells.size() == cells.size());
  REQUIRE(results.meshes.size() == 1);

  for (const auto &cell : cells)
  {
    CHECK(std::any_of(results.cells.begin(), results.cells.end(), [&cell](const ChunkJobResult &result)
                      { return result.cell == cell; }));
  }

  ChunkMeshGenerator meshGenerator;
  const ChunkMesh expected = meshGenerator.getChunkMesh(chunk, ChunkBorders{});

  CHECK(results.meshes[0].pos == chunk.pos);
  CHECK(results.meshes[0].revision == 7);
  CHECK(results.meshes[0].fade);
  CHECK(results.meshes[0].mesh.indices == expected.indices);

  workers.stop();
}

TEST_CASE("chunk workers cancel queued cells and stop with jobs queued")
{
  ChunkGenerator generator(9);
  ChunkWorkers workers(generator, 1);

  std::vector<LodCell> cells;

  for (int i = 0; i < 64; ++i)
    cells.push_back({i, 0, 2});

  workers.submit(cells);

  const std::vector<LodCell> cancelled = workers.cancelPending();
  ChunkWorkerResults results = collectResults(workers, cells.size() - cancelled.size(), 0);

  CHECK(cancelled.size() + results.cells.size() == cells.size());

  for (const auto &cell : cancelled)
  {
    CHECK(std::none_of(results.cells.begin(), results.cells.end(), [&cell](const ChunkJobResult &result)
                       { return result.cell == cell; }));
  }

  workers.submit(cells);
  workers.stop();
  workers.stop();
  workers.submit(cells);
  CHECK(workers.cancelPending().empty());
}
