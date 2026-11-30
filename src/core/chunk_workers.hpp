#ifndef CHUNK_WORKERS_HPP
#define CHUNK_WORKERS_HPP

#include <core/chunk_generator.hpp>
#include <core/chunk_mesh.hpp>
#include <core/chunk_mesh_generator.hpp>
#include <core/lod.hpp>
#include <core/world.hpp>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <thread>
#include <variant>

struct CoarseChunkMesh
{
  int y;
  ChunkMesh mesh;
};

struct ChunkJobResult
{
  LodCell cell;
  std::variant<GeneratedColumn, std::vector<CoarseChunkMesh>> data;
};

struct MeshJob
{
  uint64_t revision;
  bool fade;
  Chunk chunk;
  ChunkBorders borders;
};

struct MeshJobResult
{
  glm::ivec3 pos;
  uint64_t revision;
  bool fade;
  ChunkMesh mesh;
};

struct ChunkWorkerResults
{
  std::vector<ChunkJobResult> cells;
  std::vector<MeshJobResult> meshes;
};

ChunkJobResult runChunkJob(const ChunkGenerator &generator, const LodCell &cell);

class ChunkWorkers
{
private:
  const ChunkGenerator &generator;
  std::mutex mutex;
  std::condition_variable condition;
  std::deque<MeshJob> meshJobs;
  std::deque<LodCell> cellJobs;
  ChunkWorkerResults results;
  std::exception_ptr error;
  bool stopping = false;
  std::vector<std::thread> threads;

  void work();

public:
  ChunkWorkers(const ChunkGenerator &generator, unsigned threadCount);
  ~ChunkWorkers();

  ChunkWorkers(const ChunkWorkers &) = delete;
  ChunkWorkers &operator=(const ChunkWorkers &) = delete;

  unsigned getThreadCount() const { return static_cast<unsigned>(threads.size()); }

  std::vector<LodCell> cancelPending();
  void submit(const std::vector<LodCell> &cells);
  void submitMeshes(std::vector<MeshJob> &&jobs);
  ChunkWorkerResults takeResults();
  void stop();
};

#endif // CHUNK_WORKERS_HPP
