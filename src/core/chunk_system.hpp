#ifndef CHUNK_SYSTEM_HPP
#define CHUNK_SYSTEM_HPP

#include <core/thread_queue.hpp>
#include <core/world.hpp>
#include <core/chunk_mesh_generator.hpp>
#include <core/block.hpp>
#include <core/lod.hpp>
#include <core/chunk_workers.hpp>
#include <core/water_flow.hpp>
#include <atomic>
#include <exception>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <chrono>
#include <renderer/gpu/gpu_resource.hpp>
#include <renderer/mesh_allocator.hpp>

// A block break/place request from the main thread. The chunk thread runs the
// raycast itself, because it is the only thread allowed to read the World.
struct BlockEdit
{
  enum class Action
  {
    Break,
    Place,
  };

  Action action;
  glm::vec3 origin;
  glm::vec3 direction;
};

// Runs on its own thread and is the sole owner of the World, the MeshAllocator
// and the mesh allocations. Other threads interact with it only through
// pushEdit(), setViewerPosition(), the mesh queue and the free queue.
class ChunkSystem
{
private:
  GpuResource &gpuResource;
  World &world;
  ChunkMeshGenerator chunkMeshGenerator;
  ChunkWorkers workers;
  std::unordered_set<LodCell> inFlightCells;
  std::vector<ChunkJobResult> readyResults;
  double columnMeshMillis = 1.0;
  uint64_t nextMeshRevision = 0;
  std::unordered_map<glm::ivec3, uint64_t> pendingMeshes;
  std::unordered_map<glm::ivec2, int> pendingColumnMeshes;
  std::unordered_set<glm::ivec2> meshingColumns;
  std::vector<MeshJob> meshRequests;
  ThreadQueue<ChunkMeshMessage> &meshQueue;
  ThreadQueue<MeshAllocation> &freeQueue;
  ThreadQueue<BlockEdit> editQueue;
  std::atomic<bool> shouldClose = false;
  std::atomic<bool> failed = false;
  std::exception_ptr error;
  std::mutex wakeMutex;
  std::condition_variable wakeCondition;
  bool wakeRequested = false; // guarded by wakeMutex
  std::mutex viewerMutex;
  glm::vec3 viewerPosition;
  std::unordered_map<ChunkMeshKey, MeshAllocation> meshAllocations;
  std::pair<vk::raii::Buffer &, vk::raii::Buffer &> buffers;
  MeshAllocator meshAllocator;
  std::vector<ChunkMeshMessage> pendingMessages;
  std::chrono::steady_clock::time_point lastFlush;
  std::unordered_set<LodCell> loadedCells;
  std::unordered_map<LodCell, std::vector<int>> coarseChunkYs;
  std::unordered_map<glm::ivec3, bool> deferredRemeshes;
  bool allocationFailed = false;
  LodQuadtree lodQuadtree;
  WaterFlow waterFlow;
  std::chrono::steady_clock::time_point nextFlowStep;
  std::atomic<bool> viewerInWater = false;
  std::atomic<double> viewerTemperature = 0.0;
  std::atomic<double> viewerHumidity = 0.0;
  std::atomic<double> viewerJungleWeight = 0.0;
  std::atomic<double> viewerDesertWeight = 0.0;
  std::atomic<double> viewerColdWeight = 0.0;
  std::mutex statsMutex;
  MeshMemoryStats meshMemoryStats;

  void loop();
  void update();
  void wake();
  void queueMessage(ChunkMeshMessage message);
  void flushUploads();
  void processEdits();
  void processFrees();
  void applyEdit(const BlockEdit &edit);
  void writeVoxel(const glm::ivec3 &voxelPos, BlockType type, std::unordered_set<glm::ivec3> &dirtyChunks);
  void markVoxelDirty(const glm::ivec3 &voxelPos, std::unordered_set<glm::ivec3> &dirtyChunks);
  void remeshDirty(const std::unordered_set<glm::ivec3> &dirtyChunks);
  void stepWaterFlow();
  void updateViewerInWater(const glm::vec3 &position);
  void updateViewerClimate(const glm::vec3 &position);
  void remeshChunk(Chunk &chunk, bool fade);
  void deferRemesh(const glm::ivec3 &pos, bool fade);
  void retryDeferredRemeshes();
  bool uploadMesh(const ChunkMeshKey &key, const ChunkMesh &mesh, bool fade);
  void unloadMesh(const ChunkMeshKey &key, bool fade);
  std::vector<glm::ivec2> integrateResults(const std::unordered_set<LodCell> &desiredCells, const glm::vec2 &viewer, std::chrono::steady_clock::time_point deadline);
  void requestMissingCells(const std::unordered_set<LodCell> &desiredCells, const glm::vec2 &viewer);
  void integrateMeshResults(std::vector<MeshJobResult> &results);
  bool isCellPresent(const LodCell &cell) const;
  void requestMesh(const Chunk &chunk, bool fade);
  void submitMeshRequests(const glm::vec2 &viewer);
  void cancelMeshRequest(const glm::ivec3 &pos);
  void finishColumnIfMeshed(const glm::ivec2 &column);
  bool uploadCoarseCell(const LodCell &cell, const std::vector<CoarseChunkMesh> &meshes);
  void unloadCell(const LodCell &cell);
  void remeshColumns(const std::vector<glm::ivec2> &newColumns);
  void unloadStaleCells(const std::unordered_set<LodCell> &desiredCells);
  glm::vec3 getViewerPosition();

public:
  ChunkSystem(GpuResource &resource, glm::vec3 initialViewerPosition, World &w, ThreadQueue<ChunkMeshMessage> &meshQueue, ThreadQueue<MeshAllocation> &freeQueue, std::pair<vk::raii::Buffer &, vk::raii::Buffer &> buffers);

  // Thread-safe. Queues a block edit and wakes the chunk thread, which applies
  // it within about a millisecond, even in the middle of a streaming pass.
  void pushEdit(BlockEdit edit);

  // Thread-safe. Sets the position chunks are streamed around.
  void setViewerPosition(const glm::vec3 &position);

  // Thread entry point. Streams chunks every tick and applies block edits as
  // soon as they arrive, including in the middle of a streaming pass.
  void run();

  // Thread-safe. Asks run() to return as soon as possible.
  void close();

  void rethrowIfFailed();

  MeshMemoryStats getMeshMemoryStats();
  bool isViewerInWater() const { return viewerInWater.load(std::memory_order_relaxed); }

  Climate getViewerClimate() const
  {
    return {
        .temperature = viewerTemperature.load(std::memory_order_relaxed),
        .humidity = viewerHumidity.load(std::memory_order_relaxed),
        .jungleWeight = viewerJungleWeight.load(std::memory_order_relaxed),
        .desertWeight = viewerDesertWeight.load(std::memory_order_relaxed),
        .coldWeight = viewerColdWeight.load(std::memory_order_relaxed),
    };
  }
};

#endif // CHUNK_SYSTEM_HPP
