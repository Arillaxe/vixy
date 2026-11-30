#include <doctest.h>
#include <core/chunk_mesh_generator.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/chunk_workers.hpp>
#include <world_fixture.hpp>
#include <map>
#include <tuple>

namespace
{
constexpr std::array<glm::vec3, 6> FACE_NORMALS = {{
    {1.0f, 0.0f, 0.0f},
    {-1.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f},
    {0.0f, -1.0f, 0.0f},
    {0.0f, 0.0f, 1.0f},
    {0.0f, 0.0f, -1.0f},
}};

struct VoxelCorner
{
  glm::ivec3 position;
  uint32_t face;
  uint32_t ao;
};

VoxelCorner decodeVoxel(const ChunkVertex &vertex)
{
  const uint32_t d = vertex.data;

  return {
      {static_cast<int>(d & 31u), static_cast<int>((d >> 5) & 31u), static_cast<int>((d >> 10) & 31u)},
      (d >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK,
      ChunkVertex::ao(vertex.textureId),
  };
}

using CornerKey = std::tuple<uint32_t, int, int, int>;

std::map<CornerKey, std::vector<uint32_t>> cornerAo(const ChunkMesh &mesh)
{
  std::map<CornerKey, std::vector<uint32_t>> result;

  for (const ChunkVertex &vertex : mesh.vertices)
  {
    const VoxelCorner corner = decodeVoxel(vertex);
    result[{corner.face, corner.position.x, corner.position.y, corner.position.z}].push_back(corner.ao);
  }

  return result;
}

uint32_t aoAt(const ChunkMesh &mesh, uint32_t face, glm::ivec3 position)
{
  const auto corners = cornerAo(mesh);
  const auto it = corners.find({face, position.x, position.y, position.z});

  REQUIRE(it != corners.end());

  for (uint32_t ao : it->second)
    CHECK(ao == it->second.front());

  return it->second.front();
}

void fillFloor(Chunk &chunk, int y, BlockType type)
{
  for (int x = 0; x < CHUNK_SIZE; x++)
    for (int z = 0; z < CHUNK_SIZE; z++)
      chunk.getVoxel(x, y, z).type = static_cast<uint8_t>(type);
}

void checkQuadDiagonalsAndWinding(const ChunkMesh &mesh)
{
  REQUIRE(mesh.indices.size() == mesh.vertices.size() / 4 * 6);

  for (size_t quad = 0; quad < mesh.vertices.size() / 4; quad++)
  {
    const uint32_t base = static_cast<uint32_t>(quad * 4);
    const uint32_t *indices = &mesh.indices[quad * 6];
    std::array<uint32_t, 4> ao{};
    std::array<int, 4> uses{};

    for (uint32_t i = 0; i < 4; i++)
      ao[i] = ChunkVertex::ao(mesh.vertices[base + i].textureId);

    for (int k = 0; k < 6; k++)
      uses[indices[k] - base]++;

    const bool flipped = uses[0] == 2 && uses[3] == 2;

    CAPTURE(quad);
    CHECK(flipped == flipsQuadDiagonal(ao[0], ao[1], ao[2], ao[3]));
    CHECK((flipped || (uses[1] == 2 && uses[2] == 2)));

    for (int t = 0; t < 2; t++)
    {
      const VoxelCorner v0 = decodeVoxel(mesh.vertices[indices[t * 3]]);
      const VoxelCorner v1 = decodeVoxel(mesh.vertices[indices[t * 3 + 1]]);
      const VoxelCorner v2 = decodeVoxel(mesh.vertices[indices[t * 3 + 2]]);
      const glm::vec3 geometric = glm::cross(glm::vec3(v1.position - v0.position), glm::vec3(v2.position - v0.position));

      CHECK(glm::dot(geometric, FACE_NORMALS[v0.face]) > 0.0f);
    }
  }
}
} // namespace

TEST_CASE("voxel AO levels for open, one side, corner only, side and corner, and two sides")
{
  CHECK(voxelAo(false, false, false) == 3);
  CHECK(voxelAo(true, false, false) == 2);
  CHECK(voxelAo(false, true, false) == 2);
  CHECK(voxelAo(false, false, true) == 2);
  CHECK(voxelAo(true, false, true) == 1);
  CHECK(voxelAo(true, true, false) == 0);
  CHECK(voxelAo(true, true, true) == 0);
}

TEST_CASE("an isolated voxel is fully unoccluded")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  chunk.getVoxel(4, 4, 4).type = BLOCK_DIRT;
  ChunkMeshGenerator generator(world);

  for (const ChunkVertex &vertex : generator.getChunkMesh(chunk).vertices)
    CHECK(ChunkVertex::ao(vertex.textureId) == ChunkVertex::AO_OPEN);
}

TEST_CASE("a block on a floor darkens the floor around it and its own wall bottoms")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillFloor(chunk, 0, BLOCK_DIRT);
  chunk.getVoxel(5, 1, 5).type = BLOCK_DIRT;
  ChunkMeshGenerator generator(world);
  const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});

  SUBCASE("floor corners next to the block")
  {
    CHECK(aoAt(mesh, FACE_POS_Y, {5, 1, 5}) == 2);
    CHECK(aoAt(mesh, FACE_POS_Y, {6, 1, 5}) == 2);
    CHECK(aoAt(mesh, FACE_POS_Y, {5, 1, 6}) == 2);
    CHECK(aoAt(mesh, FACE_POS_Y, {6, 1, 6}) == 2);
    CHECK(aoAt(mesh, FACE_POS_Y, {4, 1, 4}) == ChunkVertex::AO_OPEN);
    CHECK(aoAt(mesh, FACE_POS_Y, {5, 1, 7}) == ChunkVertex::AO_OPEN);
    CHECK(aoAt(mesh, FACE_POS_Y, {0, 1, 0}) == ChunkVertex::AO_OPEN);
    CHECK(aoAt(mesh, FACE_POS_Y, {16, 1, 16}) == ChunkVertex::AO_OPEN);
  }

  SUBCASE("block walls are dark at the bottom and open at the top")
  {
    CHECK(aoAt(mesh, FACE_POS_X, {6, 1, 5}) == 1);
    CHECK(aoAt(mesh, FACE_POS_X, {6, 1, 6}) == 1);
    CHECK(aoAt(mesh, FACE_POS_X, {6, 2, 5}) == ChunkVertex::AO_OPEN);
    CHECK(aoAt(mesh, FACE_POS_X, {6, 2, 6}) == ChunkVertex::AO_OPEN);
  }

  SUBCASE("the floor is not merged across different AO, and quads flip their diagonal")
  {
    int floorQuads = 0;

    for (size_t i = 0; i < mesh.vertices.size(); i += 4)
    {
      const VoxelCorner corner = decodeVoxel(mesh.vertices[i]);

      if (corner.face == FACE_POS_Y && corner.position.y == 1)
        floorQuads++;
    }

    CHECK(floorQuads > 4);
    checkQuadDiagonalsAndWinding(mesh);
  }
}

TEST_CASE("an inside corner between two walls is fully dark")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillFloor(chunk, 0, BLOCK_STONE);

  for (int i = 0; i < CHUNK_SIZE; i++)
  {
    chunk.getVoxel(i, 1, 8).type = BLOCK_STONE;
    chunk.getVoxel(8, 1, i).type = BLOCK_STONE;
  }

  ChunkMeshGenerator generator(world);
  const ChunkMesh mesh = generator.getChunkMesh(chunk, ChunkBorders{});

  CHECK(aoAt(mesh, FACE_POS_Y, {9, 1, 9}) == 0);
  CHECK(aoAt(mesh, FACE_POS_Y, {8, 1, 8}) == 0);
  CHECK(aoAt(mesh, FACE_POS_Y, {10, 1, 8}) == 1);
  checkQuadDiagonalsAndWinding(mesh);
}

TEST_CASE("leaves occlude, so the ground under a canopy edge is darkened")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillFloor(chunk, 0, BLOCK_DIRT);
  chunk.getVoxel(5, 1, 5).type = BLOCK_OAK_LEAVES;
  ChunkMeshGenerator generator(world);

  const auto corners = cornerAo(generator.getChunkMesh(chunk, ChunkBorders{}));
  const auto it = corners.find({FACE_POS_Y, 5, 1, 5});

  REQUIRE(it != corners.end());
  CHECK(std::count(it->second.begin(), it->second.end(), 2u) > 0);
}

TEST_CASE("AO reads edge and corner neighbour chunks through the world borders")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillFloor(chunk, 0, BLOCK_DIRT);
  setBlock(world, {-1, 1, -1}, BLOCK_DIRT);
  setBlock(world, {16, 1, 8}, BLOCK_DIRT);
  setBlock(world, {16, 1, 16}, BLOCK_DIRT);
  setBlock(world, {8, 1, -1}, BLOCK_DIRT);
  ChunkMeshGenerator generator(world);

  const ChunkBorders borders = generator.getWorldBorders(chunk);
  CHECK(borders.isOccluder(-1, 1, -1));
  CHECK(borders.isOccluder(16, 1, 16));
  CHECK(borders.isOccluder(16, 1, 8));
  CHECK_FALSE(borders.isOccluder(16, 1, 7));
  CHECK_FALSE(borders.isOccluder(-1, -1, -1));

  const ChunkMesh mesh = generator.getChunkMesh(chunk);

  CHECK(aoAt(mesh, FACE_POS_Y, {0, 1, 0}) == 2);
  CHECK(aoAt(mesh, FACE_POS_Y, {16, 1, 16}) == 2);
  CHECK(aoAt(mesh, FACE_POS_Y, {16, 1, 8}) == 2);
  CHECK(aoAt(mesh, FACE_POS_Y, {16, 1, 9}) == 2);
  CHECK(aoAt(mesh, FACE_POS_Y, {8, 1, 0}) == 2);
  CHECK(aoAt(mesh, FACE_POS_Y, {9, 1, 0}) == 2);
  CHECK(aoAt(mesh, FACE_POS_Y, {16, 1, 0}) == ChunkVertex::AO_OPEN);
  checkQuadDiagonalsAndWinding(mesh);
}

TEST_CASE("an implicit solid chunk occludes like a solid neighbour")
{
  World world(0);
  world.loadColumn(0, 0);
  ChunkMeshGenerator generator(world);
  int checkedChunks = 0;

  for (Chunk *chunk : world.getColumnChunks(0, 0))
  {
    if (!world.isImplicitSolid(0, chunk->pos.y - 1, 0))
      continue;

    const ChunkBorders borders = generator.getWorldBorders(*chunk);
    checkedChunks++;

    for (int x = 0; x < CHUNK_SIZE; x++)
    {
      for (int z = 0; z < CHUNK_SIZE; z++)
        CHECK(borders.isOccluder(x, -1, z));
    }
  }

  CHECK(checkedChunks > 0);
}

TEST_CASE("coarse voxel cells get AO from their coarse voxels and the heightmap margin")
{
  ChunkGenerator generator(7);

  for (int level : {1, 2})
  {
    CAPTURE(level);
    const ChunkJobResult result = runChunkJob(generator, LodCell{3, -2, level});
    const auto &meshes = std::get<std::vector<CoarseChunkMesh>>(result.data);
    size_t occluded = 0;
    size_t total = 0;

    for (const auto &[y, mesh] : meshes)
    {
      checkQuadDiagonalsAndWinding(mesh);

      for (const ChunkVertex &vertex : mesh.vertices)
      {
        occluded += ChunkVertex::ao(vertex.textureId) != ChunkVertex::AO_OPEN;
        total++;
      }
    }

    CHECK(total > 0);
    CHECK(occluded > 0);
  }
}

TEST_CASE("heightfield tops darken next to taller columns, like LOD 2 voxels")
{
  const int step = 8;
  HeightfieldCell cell;
  cell.columnWidth = heightfieldColumnWidth(step);
  cell.tops.assign(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE, 40);
  cell.tops[HeightfieldCell::index(10, 10)] = 40 + cell.columnWidth;
  cell.tops[HeightfieldCell::index(-1, 20)] = 40 + cell.columnWidth;


  CHECK(heightfieldTopAoKey(cell, 5, 5) == OPEN_AO_KEY);
  CHECK(heightfieldTopAoKey(cell, 10, 10) == OPEN_AO_KEY);
  CHECK(aoKeyCorner(heightfieldTopAoKey(cell, 11, 10), false, false) == 2);
  CHECK(aoKeyCorner(heightfieldTopAoKey(cell, 11, 10), false, true) == 2);
  CHECK(aoKeyCorner(heightfieldTopAoKey(cell, 11, 10), true, true) == 3);
  CHECK(aoKeyCorner(heightfieldTopAoKey(cell, 11, 11), false, false) == 2);
  CHECK(aoKeyCorner(heightfieldTopAoKey(cell, 11, 11), true, true) == 3);
  CHECK(aoKeyCorner(heightfieldTopAoKey(cell, 0, 20), false, false) == 2);

  const int w = cell.columnWidth;
  CHECK(heightfieldWallAo(cell, {11, 10}, {11, 9}, 40, true) == 1);
  CHECK(heightfieldWallAo(cell, {11, 10}, {11, 9}, 40 + w, false) == 3);

  cell.tops[HeightfieldCell::index(11, 9)] = 40 + 2 * w;
  CHECK(heightfieldWallAo(cell, {11, 10}, {11, 9}, 40, true) == 0);
  CHECK(heightfieldWallAo(cell, {11, 10}, {11, 9}, 40 + w, false) == 1);

  const ChunkMesh mesh = generateHeightfieldMesh(cell, step, glm::ivec2(0));

  for (size_t i = 0; i + 5 < mesh.indices.size(); i += 6)
  {
    const uint32_t base = std::min({mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2], mesh.indices[i + 3], mesh.indices[i + 4], mesh.indices[i + 5]});
    std::array<int, 4> uses{};

    for (int k = 0; k < 6; k++)
      uses[mesh.indices[i + k] - base]++;

    CHECK((uses[0] == 2 && uses[3] == 2) == flipsQuadDiagonal(
                                                ChunkVertex::ao(mesh.vertices[base].textureId),
                                                ChunkVertex::ao(mesh.vertices[base + 1].textureId),
                                                ChunkVertex::ao(mesh.vertices[base + 2].textureId),
                                                ChunkVertex::ao(mesh.vertices[base + 3].textureId)));
  }
}

TEST_CASE("tree boxes are dark at the ground and the trunk is shaded under the canopy")
{
  const int step = 8;
  HeightfieldCell cell;
  cell.columnWidth = heightfieldColumnWidth(step);
  cell.tops.assign(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE, 40);
  cell.trees.push_back(Tree{.x = 20, .y = 40, .z = 20, .trunkHeight = 5, .canopyRadiusSquared = 6, .seed = 1});

  const ChunkMesh mesh = generateHeightfieldMesh(cell, step, glm::ivec2(0));
  const uint32_t leafTexture = BLOCK_FACE_TEXTURES[BLOCK_OAK_LEAVES].side;
  bool sawTrunk = false;
  bool sawLeaves = false;

  for (const ChunkVertex &vertex : mesh.vertices)
  {
    const uint32_t face = (vertex.data >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK;

    if (face != ChunkVertex::BOX_FACE)
      continue;

    const uint32_t direction = (vertex.data >> ChunkVertex::BOX_DIRECTION_SHIFT) & ChunkVertex::DIRECTION_MASK;
    const float height = ChunkVertex::unpackHeight(ChunkVertex::packedHeight(vertex.textureId));
    const uint32_t ao = ChunkVertex::ao(vertex.textureId);

    if (ChunkVertex::texture(vertex.textureId) != leafTexture)
    {
      sawTrunk = true;
      CHECK(ao < ChunkVertex::AO_OPEN);
    }
    else if (direction == 2)
    {
      sawLeaves = true;
      CHECK(ao == ChunkVertex::AO_OPEN);
    }
    else if (height > 41.0f + TREE_CANOPY_RADIUS * 2)
    {
      CHECK(ao == ChunkVertex::AO_OPEN);
    }
    else
    {
      CHECK(ao < ChunkVertex::AO_OPEN);
    }
  }

  CHECK(sawTrunk);
  CHECK(sawLeaves);
}
