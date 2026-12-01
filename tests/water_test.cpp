#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/chunk_mesh_generator.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <core/raycast.hpp>
#include <core/water_flow.hpp>
#include <world_fixture.hpp>
#include <optional>
#include <set>

namespace
{
constexpr uint32_t WORLD_SEED = 123456u;
constexpr int SEARCH_RADIUS = 1600;
constexpr int SEARCH_STEP = 16;

std::optional<glm::ivec2> findRiverBed(const ChunkGenerator &generator)
{
  for (int x = -SEARCH_RADIUS; x <= SEARCH_RADIUS; x += SEARCH_STEP)
  {
    for (int z = -SEARCH_RADIUS; z <= SEARCH_RADIUS; z += SEARCH_STEP)
    {
      if (generator.getRiverDistance(x, z) > 2.0)
        continue;

      const int height = generator.getWorldHeight(x, z);
      bool inland = true;

      for (int offset : {-60, 60})
        inland = inland && generator.getWorldHeight(x + offset, z) > WATER_LEVEL && generator.getWorldHeight(x, z + offset) > WATER_LEVEL;

      if (height < WATER_LEVEL - 1 && inland)
        return glm::ivec2(x, z);
    }
  }

  return std::nullopt;
}

int countWaterVertices(const ChunkMesh &mesh)
{
  uint32_t opaque = 0;

  for (uint32_t count : mesh.faceIndexCounts)
    opaque += count;

  return static_cast<int>(mesh.indices.size()) - static_cast<int>(opaque);
}

Chunk makeChunk(glm::ivec3 pos, auto &&type)
{
  Chunk chunk;
  chunk.pos = pos;

  for (int x = 0; x < CHUNK_SIZE; ++x)
  {
    for (int y = 0; y < CHUNK_SIZE; ++y)
    {
      for (int z = 0; z < CHUNK_SIZE; ++z)
        chunk.getVoxel(x, y, z).type = static_cast<uint8_t>(type(x, y, z));
    }
  }

  return chunk;
}

uint32_t blockAt(World &world, glm::ivec3 voxel)
{
  Voxel *v = world.getVoxel(voxel.x, voxel.y, voxel.z);
  return v ? v->type : static_cast<uint32_t>(BLOCK_AIR);
}

void runFlow(WaterFlow &flow, World &world, int steps)
{
  for (int i = 0; i < steps && !flow.empty(); ++i)
    flow.step(world);
}
}

TEST_CASE("water surfaces line up at every lod step")
{
  for (int step : {1, 2, 4})
  {
    CAPTURE(step);
    CHECK((waterTopCell(step) + 1) * step == WATER_LEVEL);
    CHECK(isWaterCell(waterTopCell(step), step));
    CHECK_FALSE(isWaterCell(waterTopCell(step) + 1, step));
  }
}

TEST_CASE("rivers carve beds below the water level inland")
{
  ChunkGenerator generator(WORLD_SEED);
  const std::optional<glm::ivec2> bed = findRiverBed(generator);

  REQUIRE(bed);

  double farthest = 0.0;
  int bankHeight = 0;

  for (int offset = 1; offset <= 60; ++offset)
  {
    const double distance = generator.getRiverDistance(bed->x + offset, bed->y);

    if (distance > farthest)
    {
      farthest = distance;
      bankHeight = generator.getWorldHeight(bed->x + offset, bed->y);
    }
  }

  CHECK(farthest > 20.0);
  CHECK(bankHeight > generator.getWorldHeight(bed->x, bed->y));
}

TEST_CASE("river columns match between lod 0, coarse and heightfield levels")
{
  ChunkGenerator generator(WORLD_SEED);
  const std::optional<glm::ivec2> bed = findRiverBed(generator);

  REQUIRE(bed);

  for (int step : {2, 4})
  {
    CAPTURE(step);

    const int cellX = floorDiv(bed->x, CHUNK_SIZE * step);
    const int cellZ = floorDiv(bed->y, CHUNK_SIZE * step);
    const Heightmap coarse = generator.getCoarseHeightmap(cellX, cellZ, step);
    const int localX = floorDiv(bed->x - cellX * CHUNK_SIZE * step, step);
    const int localZ = floorDiv(bed->y - cellZ * CHUNK_SIZE * step, step);
    const int sampleX = cellX * CHUNK_SIZE * step + step / 2 + localX * step;
    const int sampleZ = cellZ * CHUNK_SIZE * step + step / 2 + localZ * step;
    const int height = generator.getWorldHeight(sampleX, sampleZ);

    CHECK(coarse.at(localX, localZ) == quantizeSurfaceTop(height, step) / step - 1);
    CHECK(isWaterCell(coarse.at(localX, localZ) + 1, step) == (height + 1 < WATER_LEVEL));
  }

  for (int step : {8, 16, 32})
  {
    CAPTURE(step);

    const int width = heightfieldColumnWidth(step);
    const int size = CHUNK_SIZE * step;
    const int cellX = floorDiv(bed->x, size);
    const int cellZ = floorDiv(bed->y, size);
    const HeightfieldCell cell = generator.getHeightfieldCell(cellX, cellZ, step);
    const int columnX = floorDiv(bed->x - cellX * size, width);
    const int columnZ = floorDiv(bed->y - cellZ * size, width);
    const int height = generator.getWorldHeight(cellX * size + columnX * width + HEIGHTFIELD_SAMPLE_OFFSET, cellZ * size + columnZ * width + HEIGHTFIELD_SAMPLE_OFFSET);

    CHECK(cell.top(columnX, columnZ) == quantizeSurfaceTop(height, width));
    CHECK((cell.top(columnX, columnZ) < WATER_LEVEL) == (height + 1 < WATER_LEVEL));
  }
}

TEST_CASE("generated chunks fill water up to the water level over sand")
{
  ChunkGenerator generator(1);
  Heightmap heightmap;
  heightmap.heights.fill(20);

  const Chunk chunk = generator.generateChunk(0, 1, 0, heightmap);

  CHECK(chunk.voxels[4 * CHUNK_SIZE * CHUNK_SIZE + 4 * CHUNK_SIZE + 4].type == BLOCK_SAND);
  CHECK(chunk.voxels[4 * CHUNK_SIZE * CHUNK_SIZE + 3 * CHUNK_SIZE + 4].type == BLOCK_DIRT);

  for (int y = 5; y < CHUNK_SIZE; ++y)
    CHECK(chunk.voxels[4 * CHUNK_SIZE * CHUNK_SIZE + y * CHUNK_SIZE + 4].type == BLOCK_WATER);

  CHECK(chunk.voxelCount == CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE);

  const Chunk above = generator.generateChunk(0, 2, 0, heightmap);

  CHECK(above.voxelCount == 0);

  const std::vector<int> chunkYs = generator.getRenderChunksYs(heightmap);

  REQUIRE_FALSE(chunkYs.empty());
  CHECK(chunkYs.front() == 1);
  CHECK(chunkYs.back() == 1);

  heightmap.heights.fill(5);
  CHECK(generator.getRenderChunksYs(heightmap).back() == 1);
}

TEST_CASE("beaches are sand and grass never generates under water")
{
  ChunkGenerator generator(1);

  for (int height = WATER_LEVEL - 6; height <= WATER_LEVEL + 6; ++height)
  {
    CAPTURE(height);

    Heightmap heightmap;
    heightmap.heights.fill(height);

    const int chunkY = floorDiv(height, CHUNK_SIZE);
    const Chunk chunk = generator.generateChunk(0, chunkY, 0, heightmap);
    const uint32_t top = chunk.voxels[4 * CHUNK_SIZE * CHUNK_SIZE + floorMod(height, CHUNK_SIZE) * CHUNK_SIZE + 4].type;

    CHECK(top == (height + 1 <= WATER_LEVEL + BEACH_HEIGHT ? BLOCK_SAND : BLOCK_GRASS));
  }

  Heightmap coarse;
  coarse.heights.fill(14);

  const Chunk coarseChunk = generator.generateChunk(0, 0, 0, coarse, 2);

  CHECK(coarseChunk.voxels[4 * CHUNK_SIZE * CHUNK_SIZE + 14 * CHUNK_SIZE + 4].type == BLOCK_SAND);
  CHECK(coarseChunk.voxels[4 * CHUNK_SIZE * CHUNK_SIZE + 15 * CHUNK_SIZE + 4].type == BLOCK_WATER);

  ChunkGenerator world(WORLD_SEED);

  for (int chunkX = -4; chunkX <= 4; ++chunkX)
  {
    for (int chunkZ = -4; chunkZ <= 4; ++chunkZ)
    {
      const Heightmap heights = world.getHeightmap(chunkX, chunkZ);

      for (int y : world.getRenderChunksYs(heights))
      {
        Chunk chunk = world.generateChunk(chunkX, y, chunkZ, heights);

        for (int x = 0; x < CHUNK_SIZE; ++x)
        {
          for (int localY = 0; localY < CHUNK_SIZE - 1; ++localY)
          {
            for (int z = 0; z < CHUNK_SIZE; ++z)
            {
              if (chunk.getVoxel(x, localY, z).type == BLOCK_GRASS)
                CHECK(chunk.getVoxel(x, localY + 1, z).type == BLOCK_AIR);
            }
          }
        }
      }
    }
  }
}

TEST_CASE("trees never stand on sand or in water")
{
  ChunkGenerator generator(WORLD_SEED);
  const std::optional<glm::ivec2> bed = findRiverBed(generator);

  REQUIRE(bed);

  int trees = 0;
  int sandColumns = 0;
  const int firstChunkX = floorDiv(bed->x, CHUNK_SIZE) - 6;
  const int firstChunkZ = floorDiv(bed->y, CHUNK_SIZE) - 6;

  for (int chunkX = firstChunkX; chunkX < firstChunkX + 12; ++chunkX)
  {
    for (int chunkZ = firstChunkZ; chunkZ < firstChunkZ + 12; ++chunkZ)
    {
      const Heightmap heights = generator.getHeightmap(chunkX, chunkZ);

      for (int x = 0; x < CHUNK_SIZE; ++x)
      {
        for (int z = 0; z < CHUNK_SIZE; ++z)
          sandColumns += isSandColumnTop(heights.at(x, z) + 1) ? 1 : 0;
      }

      for (const Tree &tree : generator.getTrees(chunkX, chunkZ))
      {
        ++trees;
        CHECK_FALSE(isSandColumnTop(tree.y));
        CHECK(generator.getWorldHeight(tree.x, tree.z) == tree.y - 1);
      }
    }
  }

  CHECK(trees > 0);
  CHECK(sandColumns > 0);
}

TEST_CASE("water faces are emitted only against air in their own index section")
{
  ChunkMeshGenerator generator;
  Chunk chunk = makeChunk({0, 0, 0}, [](int, int y, int)
                          { return y < 8 ? BLOCK_WATER : BLOCK_AIR; });

  ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});

  for (uint32_t count : mesh.faceIndexCounts)
    CHECK(count == 0);

  CHECK(mesh.waterIndexCount == (2 + 4 * 2) * 6);
  CHECK(countWaterVertices(mesh) == static_cast<int>(mesh.waterIndexCount));

  for (const ChunkVertex &vertex : mesh.vertices)
  {
    CHECK(ChunkVertex::ao(vertex.textureId) == ChunkVertex::AO_OPEN);

    const uint32_t face = (vertex.data >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK;
    const uint32_t texture = ChunkVertex::texture(vertex.textureId);

    CHECK(texture == (face == FACE_POS_Y || face == FACE_NEG_Y ? BLOCK_TEXTURE_WATER_STILL : BLOCK_TEXTURE_WATER_FLOW));
  }

  ChunkBorders closed{};

  for (BorderFace &face : closed.filled)
    face.fill(0xffff);

  ChunkMesh enclosed = generator.getChunkMesh(chunk, closed);

  CHECK(enclosed.waterIndexCount == 6);
}

TEST_CASE("solid faces next to water are opaque and water does not occlude")
{
  ChunkMeshGenerator generator;
  Chunk chunk = makeChunk({0, 0, 0}, [](int, int y, int)
                          { return y < 4 ? BLOCK_STONE : y < 8 ? BLOCK_WATER : BLOCK_AIR; });

  ChunkBorders closed{};

  for (BorderFace &face : closed.filled)
    face.fill(0xffff);

  for (BorderFace &face : closed.faces)
    face.fill(0xffff);

  ChunkMesh mesh = generator.getChunkMesh(chunk, closed);

  CHECK(mesh.faceIndexCounts[FACE_POS_Y] == 6);
  CHECK(mesh.waterIndexCount == 6);

  const uint32_t opaque = static_cast<uint32_t>(mesh.indices.size()) - mesh.waterIndexCount;

  for (uint32_t i = 0; i < opaque; ++i)
    CHECK(ChunkVertex::ao(mesh.vertices[mesh.indices[i]].textureId) == ChunkVertex::AO_OPEN);
}

TEST_CASE("water side faces are hidden toward unloaded columns")
{
  World world(0);
  Chunk water = makeChunk({0, 0, 0}, [](int, int y, int)
                          { return y == 0 ? BLOCK_WATER : BLOCK_AIR; });

  GeneratedColumn column{.pos = {0, 0}, .chunks = {}, .minSurfaceChunkY = 0};
  column.chunks.push_back(water);
  world.insertColumn(std::move(column));

  ChunkMeshGenerator generator(world);
  ChunkMesh mesh = generator.getChunkMesh(*world.getChunk(0, 0, 0));

  CHECK(mesh.waterIndexCount == 6);
}

TEST_CASE("heightfield water covers only columns below the water level")
{
  const int step = 8;
  const int dry = WATER_LEVEL + 8;

  HeightfieldCell cell;
  cell.columnWidth = heightfieldColumnWidth(step);
  cell.tops.assign(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE, dry);

  ChunkMesh dryMesh = generateHeightfieldMesh(cell, step, {0, 0});

  CHECK(dryMesh.waterIndexCount == 0);

  for (int x = 4; x < 12; ++x)
  {
    for (int z = 4; z < 12; ++z)
      cell.tops[HeightfieldCell::index(x, z)] = WATER_LEVEL - 8;
  }

  ChunkMesh mesh = generateHeightfieldMesh(cell, step, {0, 0});

  CHECK(mesh.waterIndexCount == 6);

  const size_t firstWater = mesh.indices.size() - mesh.waterIndexCount;

  for (size_t i = firstWater; i < mesh.indices.size(); ++i)
  {
    const ChunkVertex &vertex = mesh.vertices[mesh.indices[i]];
    const int x = static_cast<int>(vertex.data & ChunkVertex::HEIGHTFIELD_X_MASK);
    const int z = static_cast<int>((vertex.data >> ChunkVertex::HEIGHTFIELD_Z_SHIFT) & ChunkVertex::HEIGHTFIELD_X_MASK);

    CHECK(ChunkVertex::unpackHeight(ChunkVertex::packedHeight(vertex.textureId)) == doctest::Approx(WATER_LEVEL));
    CHECK(ChunkVertex::texture(vertex.textureId) == BLOCK_TEXTURE_WATER_STILL);
    CHECK((x == 4 || x == 12));
    CHECK((z == 4 || z == 12));
  }

  CHECK(mesh.maxY >= WATER_LEVEL * VOXEL_SIZE);
}

TEST_CASE("heightfield columns near the water level are sand")
{
  const int step = 8;
  HeightfieldCell cell;
  cell.columnWidth = heightfieldColumnWidth(step);
  cell.tops.assign(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE, WATER_LEVEL);

  ChunkMesh mesh = generateHeightfieldMesh(cell, step, {0, 0});

  REQUIRE(mesh.faceIndexCounts[FACE_POS_Y] > 0);
  CHECK(ChunkVertex::texture(mesh.vertices[mesh.indices[0]].textureId) == BLOCK_TEXTURE_SAND);
}

TEST_CASE("raycast passes through water")
{
  World world(0);

  for (int y = 1; y <= 4; ++y)
    setBlock(world, {3, y, 3}, BLOCK_WATER);

  setBlock(world, {3, 0, 3}, BLOCK_STONE);

  RaycastHit hit = raycast(world, glm::vec3(3.5f, 6.5f, 3.5f) * static_cast<float>(VOXEL_SIZE), {0.0f, -1.0f, 0.0f}, 8.0f);

  REQUIRE(hit.hit);
  CHECK(hit.voxel == glm::ivec3(3, 0, 3));
  CHECK(hit.previousVoxel == glm::ivec3(3, 1, 3));
  CHECK_FALSE(world.isSolid(3, 2, 3));
}

TEST_CASE("a channel dug next to water fills over several flow steps")
{
  World world(0);

  for (int x = 0; x < CHUNK_SIZE; ++x)
  {
    for (int y = 16; y < 32; ++y)
    {
      for (int z = 0; z < CHUNK_SIZE; ++z)
        setBlock(world, {x, y, z}, x == 0 && y > 20 ? BLOCK_WATER : BLOCK_STONE);
    }
  }

  addEmptyChunk(world, {0, 2, 0});

  WaterFlow flow;

  for (int x = 1; x <= 6; ++x)
    setBlock(world, {x, 29, 5}, BLOCK_AIR);

  setBlock(world, {4, 28, 5}, BLOCK_AIR);
  flow.notifyChanged({6, 29, 5});

  runFlow(flow, world, 10);
  CHECK(blockAt(world, {6, 29, 5}) == BLOCK_AIR);

  flow.notifyChanged({1, 29, 5});

  CHECK(flow.step(world).size() == 1);
  CHECK(blockAt(world, {1, 29, 5}) == BLOCK_WATER);
  CHECK(blockAt(world, {3, 29, 5}) == BLOCK_AIR);

  runFlow(flow, world, 3);
  CHECK(blockAt(world, {4, 29, 5}) == BLOCK_WATER);
  CHECK(blockAt(world, {6, 29, 5}) == BLOCK_AIR);

  runFlow(flow, world, 20);

  for (int x = 1; x <= 6; ++x)
    CHECK(blockAt(world, {x, 29, 5}) == BLOCK_WATER);

  CHECK(blockAt(world, {4, 28, 5}) == BLOCK_WATER);
  CHECK(flow.empty());
}

TEST_CASE("water never flows above the water level")
{
  World world(0);
  addEmptyChunk(world, {0, 1, 0});
  addEmptyChunk(world, {0, 2, 0});

  for (int x = 0; x < CHUNK_SIZE; ++x)
  {
    for (int z = 0; z < CHUNK_SIZE; ++z)
      setBlock(world, {x, WATER_LEVEL - 1, z}, x == 0 ? BLOCK_WATER : BLOCK_STONE);
  }

  setBlock(world, {0, WATER_LEVEL, 0}, BLOCK_WATER);

  CHECK_FALSE(WaterFlow::canFill(world, {1, WATER_LEVEL, 0}));
  CHECK_FALSE(WaterFlow::canFill(world, {0, WATER_LEVEL + 1, 0}));

  setBlock(world, {1, WATER_LEVEL - 1, 0}, BLOCK_AIR);

  WaterFlow flow;
  flow.notifyChanged({1, WATER_LEVEL - 1, 0});
  runFlow(flow, world, 50);

  CHECK(blockAt(world, {1, WATER_LEVEL - 1, 0}) == BLOCK_WATER);
  CHECK(blockAt(world, {1, WATER_LEVEL, 0}) == BLOCK_AIR);
}

TEST_CASE("water falls into air below and spreads under the water level")
{
  World world(0);
  addEmptyChunk(world, {0, 1, 0});
  setBlock(world, {5, 30, 5}, BLOCK_WATER);

  WaterFlow flow;
  flow.notifyChanged({5, 29, 5});
  flow.step(world);

  CHECK(blockAt(world, {5, 29, 5}) == BLOCK_WATER);

  runFlow(flow, world, 200);

  CHECK(blockAt(world, {5, 16, 5}) == BLOCK_WATER);
  CHECK(blockAt(world, {0, 16, 0}) == BLOCK_WATER);
  CHECK(blockAt(world, {0, 30, 0}) == BLOCK_AIR);
}

TEST_CASE("water flow stops at unloaded chunks and drops unloaded columns")
{
  World world(0);
  addEmptyChunk(world, {0, 1, 0});
  setBlock(world, {0, 20, 0}, BLOCK_WATER);

  WaterFlow flow;
  flow.notifyChanged({1, 20, 0});
  runFlow(flow, world, 500);

  CHECK(flow.empty());
  CHECK(world.getChunk(-1, 1, 0) == nullptr);
  CHECK(world.getChunk(0, 1, -1) == nullptr);
  CHECK(blockAt(world, {15, 16, 15}) == BLOCK_WATER);

  World other(0);
  addEmptyChunk(other, {0, 1, 0});
  setBlock(other, {0, 20, 0}, BLOCK_WATER);

  WaterFlow dropped;
  dropped.notifyChanged({1, 20, 0});
  dropped.step(other);
  CHECK_FALSE(dropped.empty());

  dropped.dropColumn(0, 0);
  CHECK(dropped.empty());
}

TEST_CASE("each edit can fill only its flow budget")
{
  World world(0);

  for (int y = 0; y < 2; ++y)
  {
    for (int x = -2; x <= 2; ++x)
    {
      for (int z = -2; z <= 2; ++z)
        addEmptyChunk(world, {x, y, z});
    }
  }

  setBlock(world, {0, 31, 0}, BLOCK_WATER);

  WaterFlow flow;
  flow.notifyChanged({1, 31, 0});

  int filled = 0;

  while (!flow.empty())
    filled += static_cast<int>(flow.step(world, 4096).size());

  CHECK(filled == WATER_FLOW_EDIT_BUDGET);
}

namespace
{
struct WaterVertex
{
  uint32_t face;
  int x;
  int y;
  int z;
  bool lowered;
};

std::vector<WaterVertex> waterVertices(const ChunkMesh &mesh)
{
  std::vector<WaterVertex> result;
  const size_t first = mesh.indices.size() - mesh.waterIndexCount - mesh.iceIndexCount;
  std::set<uint32_t> seen;

  for (size_t i = first; i < first + mesh.waterIndexCount; ++i)
  {
    const uint32_t index = mesh.indices[i];

    if (!seen.insert(index).second)
      continue;

    const uint32_t data = mesh.vertices[index].data;

    result.push_back({
        (data >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK,
        static_cast<int>(data & 31),
        static_cast<int>((data >> 5) & 31),
        static_cast<int>((data >> 10) & 31),
        ChunkVertex::isLoweredWater(data),
    });
  }

  return result;
}

bool isSideFace(uint32_t face)
{
  return face != FACE_POS_Y && face != FACE_NEG_Y;
}

Chunk layerChunk(int waterLayers, BlockType above = BLOCK_AIR)
{
  return makeChunk({0, 0, 0}, [&](int, int y, int)
                   { return y < waterLayers ? BLOCK_WATER : y == waterLayers ? above
                                                                              : BLOCK_AIR; });
}
}

TEST_CASE("a single water layer is lowered on its surface and upper side edges")
{
  ChunkMeshGenerator generator;
  Chunk chunk = layerChunk(1);
  const auto vertices = waterVertices(generator.getChunkMesh(chunk, ChunkBorders{}));

  CHECK_FALSE(vertices.empty());

  for (const WaterVertex &vertex : vertices)
  {
    if (vertex.face == FACE_POS_Y)
      CHECK(vertex.lowered);
    else if (vertex.face == FACE_NEG_Y)
      CHECK_FALSE(vertex.lowered);
    else
      CHECK(vertex.lowered == (vertex.y == 1));
  }
}

TEST_CASE("only the top layer of a deep pool is lowered")
{
  ChunkMeshGenerator generator;
  Chunk chunk = layerChunk(2);
  const auto vertices = waterVertices(generator.getChunkMesh(chunk, ChunkBorders{}));

  int loweredEdges = 0;

  for (const WaterVertex &vertex : vertices)
  {
    if (vertex.face == FACE_POS_Y)
    {
      CHECK(vertex.y == 2);
      CHECK(vertex.lowered);
    }
    else if (isSideFace(vertex.face))
    {
      CHECK(vertex.lowered == (vertex.y == 2));
      loweredEdges += vertex.lowered ? 1 : 0;
    }
    else
    {
      CHECK_FALSE(vertex.lowered);
    }
  }

  CHECK(loweredEdges == 4 * 2);
}

TEST_CASE("water under a solid block is lowered but water under water or ice is not")
{
  ChunkMeshGenerator generator;
  ChunkBorders borders{};

  auto loweredSideEdges = [&](BlockType above)
  {
    Chunk chunk = layerChunk(1, above);
    int count = 0;

    for (const WaterVertex &vertex : waterVertices(generator.getChunkMesh(chunk, borders)))
    {
      if (isSideFace(vertex.face) && vertex.y == 1)
        count += vertex.lowered ? 1 : 0;
    }

    return count;
  };

  CHECK(loweredSideEdges(BLOCK_STONE) == 8);
  CHECK(loweredSideEdges(BLOCK_ICE) == 0);
  CHECK(loweredSideEdges(BLOCK_WATER) == 0);
}

TEST_CASE("water in a chunk's top layer reads the cell above from the borders")
{
  ChunkMeshGenerator generator;
  Chunk chunk = makeChunk({0, 0, 0}, [](int, int y, int)
                          { return y == CHUNK_SIZE - 1 ? BLOCK_WATER : BLOCK_AIR; });

  auto lowered = [&](const ChunkBorders &borders)
  {
    int count = 0;

    for (const WaterVertex &vertex : waterVertices(generator.getChunkMesh(chunk, borders)))
    {
      if (isSideFace(vertex.face) && vertex.y == CHUNK_SIZE)
        count += vertex.lowered ? 1 : 0;
    }

    return count;
  };

  ChunkBorders open{};
  ChunkBorders covered{};
  covered.liquidAbove.fill(0xffff);
  covered.filled[FACE_POS_Y].fill(0xffff);

  CHECK(lowered(open) == 8);
  CHECK(lowered(covered) == 0);

  ChunkBorders solidAbove{};
  solidAbove.filled[FACE_POS_Y].fill(0xffff);
  solidAbove.faces[FACE_POS_Y].fill(0xffff);

  CHECK(lowered(solidAbove) == 8);
}

TEST_CASE("world borders record water and ice in the chunk above")
{
  World world(0);

  setBlock(world, {3, CHUNK_SIZE - 1, 5}, BLOCK_WATER);
  setBlock(world, {3, CHUNK_SIZE, 5}, BLOCK_WATER);
  setBlock(world, {4, CHUNK_SIZE, 5}, BLOCK_ICE);
  setBlock(world, {6, CHUNK_SIZE, 5}, BLOCK_STONE);

  Chunk *chunk = world.getChunk(0, 0, 0);

  REQUIRE(chunk);

  ChunkMeshGenerator generator(world);
  const ChunkBorders borders = generator.getWorldBorders(*chunk);

  CHECK(((borders.liquidAbove[3] >> 5) & 1u) == 1u);
  CHECK(((borders.liquidAbove[4] >> 5) & 1u) == 1u);
  CHECK(((borders.liquidAbove[6] >> 5) & 1u) == 0u);
  CHECK(borders.lowerWater);

  const auto vertices = waterVertices(generator.getChunkMesh(*chunk, borders));

  CHECK_FALSE(vertices.empty());

  for (const WaterVertex &vertex : vertices)
  {
    if (isSideFace(vertex.face))
      CHECK_FALSE(vertex.lowered);
  }
}

TEST_CASE("water side quads do not merge across different above states")
{
  ChunkMeshGenerator generator;
  Chunk chunk = makeChunk({0, 0, 0}, [](int x, int y, int z)
                          { return z != 0 ? BLOCK_AIR : y == 0 ? BLOCK_WATER : y == 1 && x >= 4 && x < 8 ? BLOCK_ICE : BLOCK_AIR; });

  const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});
  int vertexCount = 0;
  int loweredTop = 0;
  int topEdge = 0;

  for (const WaterVertex &vertex : waterVertices(mesh))
  {
    if (vertex.face != FACE_NEG_Z)
      continue;

    vertexCount++;

    if (vertex.y == 1)
    {
      topEdge++;
      loweredTop += vertex.lowered ? 1 : 0;
    }
  }

  CHECK(vertexCount == 12);
  CHECK(topEdge == 6);
  CHECK(loweredTop == 4);
}

TEST_CASE("meshes without lowering never flag water vertices")
{
  ChunkMeshGenerator generator;
  Chunk chunk = layerChunk(3);
  ChunkBorders borders{};
  borders.lowerWater = false;

  const ChunkMesh mesh = generator.getChunkMesh(chunk, borders);

  CHECK(mesh.waterIndexCount > 0);

  for (const ChunkVertex &vertex : mesh.vertices)
    CHECK_FALSE(ChunkVertex::isLoweredWater(vertex.data));
}

TEST_CASE("the lowered flag does not touch the smooth normal bits")
{
  ChunkMeshGenerator generator;
  Chunk chunk = layerChunk(1);
  const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});

  for (const ChunkVertex &vertex : mesh.vertices)
    CHECK((vertex.data & ChunkVertex::SMOOTH_NORMAL_BIT) == 0);

  CHECK(ChunkVertex::isLoweredWater(ChunkVertex::withLoweredWater(ChunkVertex::pack(1, 2, 3, FACE_POS_Z))));
  CHECK_FALSE(ChunkVertex::isLoweredWater(ChunkVertex::pack(16, 16, 16, FACE_NEG_Z)));
}

TEST_CASE("the camera is underwater only below the lowered surface")
{
  World world(0);
  addEmptyChunk(world, {0, 0, 0});

  const float top = static_cast<float>(5 * VOXEL_SIZE + VOXEL_SIZE);

  setBlock(world, {2, 5, 2}, BLOCK_WATER);

  auto inWater = [&](float y)
  {
    return isPositionInWater(world, {2.5f * VOXEL_SIZE, y, 2.5f * VOXEL_SIZE});
  };

  CHECK(inWater(5 * VOXEL_SIZE + 1.0f));
  CHECK(inWater(top - WATER_SURFACE_DROP - 0.01f));
  CHECK_FALSE(inWater(top - WATER_SURFACE_DROP + 0.01f));
  CHECK_FALSE(inWater(top - 0.01f));
  CHECK_FALSE(inWater(4.5f * VOXEL_SIZE));

  setBlock(world, {2, 6, 2}, BLOCK_WATER);
  CHECK(inWater(top - 0.01f));

  setBlock(world, {2, 6, 2}, BLOCK_ICE);
  CHECK(inWater(top - 0.01f));

  setBlock(world, {2, 6, 2}, BLOCK_STONE);
  CHECK_FALSE(inWater(top - 0.01f));
  CHECK(inWater(top - WATER_SURFACE_DROP - 0.01f));
}
