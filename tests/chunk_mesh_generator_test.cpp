#include <doctest.h>
#include <core/chunk_mesh_generator.hpp>
#include <world_fixture.hpp>
#include <core/chunk_generator.hpp>

namespace
{
struct DecodedVertex
{
  glm::ivec3 position;
  uint32_t face;
  uint32_t textureId;
  uint32_t ao;
};

DecodedVertex decode(const ChunkVertex &vertex)
{
  const uint32_t d = vertex.data;
  return {
      {static_cast<int>(d & 31u), static_cast<int>((d >> 5) & 31u), static_cast<int>((d >> 10) & 31u)},
      (d >> 15) & 7u,
      ChunkVertex::withAo(vertex.textureId, 0),
      ChunkVertex::ao(vertex.textureId),
  };
}

struct Quad
{
  uint32_t face;
  uint32_t textureId;
  glm::ivec3 min;
  glm::ivec3 max;

  int area() const
  {
    glm::ivec3 size = max - min;
    int result = 1;
    for (int i = 0; i < 3; i++)
      if (size[i] != 0)
        result *= size[i];
    return result;
  }
};

std::vector<Quad> getQuads(const ChunkMesh &mesh)
{
  REQUIRE(mesh.vertices.size() % 4 == 0);
  REQUIRE(mesh.indices.size() == mesh.vertices.size() / 4 * 6);

  for (uint32_t index : mesh.indices)
    REQUIRE(index < mesh.vertices.size());

  std::vector<Quad> quads;

  for (size_t i = 0; i < mesh.vertices.size(); i += 4)
  {
    DecodedVertex first = decode(mesh.vertices[i]);
    Quad quad{first.face, first.textureId, first.position, first.position};

    for (size_t j = 1; j < 4; j++)
    {
      DecodedVertex v = decode(mesh.vertices[i + j]);
      REQUIRE(v.face == quad.face);
      REQUIRE(v.textureId == quad.textureId);
      quad.min = glm::min(quad.min, v.position);
      quad.max = glm::max(quad.max, v.position);
    }

    const int flatAxis = static_cast<int>(quad.face / 2);
    REQUIRE(quad.min[flatAxis] == quad.max[flatAxis]);

    quads.push_back(quad);
  }

  for (size_t q = 0; q < quads.size(); q++)
  {
    const uint32_t *idx = &mesh.indices[q * 6];
    const uint32_t base = static_cast<uint32_t>(q * 4);
    for (int k = 0; k < 6; k++)
      REQUIRE((idx[k] >= base && idx[k] < base + 4));
  }

  return quads;
}

int countFaces(const std::vector<Quad> &quads, uint32_t face)
{
  int count = 0;
  for (const Quad &quad : quads)
    if (quad.face == face)
      count++;
  return count;
}

int faceArea(const std::vector<Quad> &quads, uint32_t face)
{
  int area = 0;
  for (const Quad &quad : quads)
    if (quad.face == face)
      area += quad.area();
  return area;
}

void fillBox(Chunk &chunk, glm::ivec3 min, glm::ivec3 max, BlockType type)
{
  for (int x = min.x; x < max.x; x++)
    for (int y = min.y; y < max.y; y++)
      for (int z = min.z; z < max.z; z++)
        chunk.getVoxel(x, y, z).type = static_cast<uint8_t>(type);
}

void fillChunk(Chunk &chunk, BlockType type)
{
  fillBox(chunk, {0, 0, 0}, {CHUNK_SIZE, CHUNK_SIZE, CHUNK_SIZE}, type);
}
}

TEST_CASE("an empty chunk produces no mesh")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  ChunkMeshGenerator generator(world);

  ChunkMesh mesh = generator.getChunkMesh(chunk);

  CHECK(mesh.vertices.empty());
  CHECK(mesh.indices.empty());
}

TEST_CASE("a single voxel produces six unit quads")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  chunk.getVoxel(5, 6, 7).type = BLOCK_GRASS;
  ChunkMeshGenerator generator(world);

  ChunkMesh mesh = generator.getChunkMesh(chunk);
  std::vector<Quad> quads = getQuads(mesh);

  REQUIRE(quads.size() == 6);
  CHECK(mesh.vertices.size() == 24);
  CHECK(mesh.indices.size() == 36);

  for (uint32_t face = 0; face < 6; face++)
    CHECK(countFaces(quads, face) == 1);

  for (const Quad &quad : quads)
  {
    CHECK(quad.area() == 1);
    CHECK(glm::all(glm::greaterThanEqual(quad.min, glm::ivec3(5, 6, 7))));
    CHECK(glm::all(glm::lessThanEqual(quad.max, glm::ivec3(6, 7, 8))));

    const int flatAxis = static_cast<int>(quad.face / 2);
    const bool positive = quad.face % 2 == 0;
    const glm::ivec3 voxel(5, 6, 7);
    CHECK(quad.min[flatAxis] == voxel[flatAxis] + (positive ? 1 : 0));
  }
}

TEST_CASE("faces use the block's top, bottom and side textures")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  chunk.getVoxel(1, 1, 1).type = BLOCK_GRASS;
  ChunkMeshGenerator generator(world);

  std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));
  REQUIRE(quads.size() == 6);

  const BlockFaceTextures &textures = BLOCK_FACE_TEXTURES[BLOCK_GRASS];

  for (const Quad &quad : quads)
  {
    CAPTURE(quad.face);
    if (quad.face == FACE_POS_Y)
      CHECK(quad.textureId == textures.top);
    else if (quad.face == FACE_NEG_Y)
      CHECK(quad.textureId == textures.bottom);
    else
      CHECK(quad.textureId == ChunkVertex::packTexture(textures.side, textures.sideBelow + 1));
  }
}

TEST_CASE("a full chunk is merged into one quad per face")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillChunk(chunk, BLOCK_DIRT);
  ChunkMeshGenerator generator(world);

  std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

  REQUIRE(quads.size() == 6);
  for (uint32_t face = 0; face < 6; face++)
  {
    CAPTURE(face);
    CHECK(countFaces(quads, face) == 1);
    CHECK(faceArea(quads, face) == CHUNK_SIZE * CHUNK_SIZE);
  }
}

TEST_CASE("a one-voxel slab is merged into one quad per face")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillBox(chunk, {0, 0, 0}, {CHUNK_SIZE, 1, CHUNK_SIZE}, BLOCK_DIRT);
  ChunkMeshGenerator generator(world);

  std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

  REQUIRE(quads.size() == 6);
  CHECK(faceArea(quads, FACE_POS_Y) == CHUNK_SIZE * CHUNK_SIZE);
  CHECK(faceArea(quads, FACE_NEG_Y) == CHUNK_SIZE * CHUNK_SIZE);
  CHECK(faceArea(quads, FACE_POS_X) == CHUNK_SIZE);
  CHECK(faceArea(quads, FACE_NEG_X) == CHUNK_SIZE);
  CHECK(faceArea(quads, FACE_POS_Z) == CHUNK_SIZE);
  CHECK(faceArea(quads, FACE_NEG_Z) == CHUNK_SIZE);

  for (const Quad &quad : quads)
  {
    if (quad.face == FACE_POS_Y)
      CHECK(quad.min.y == 1);
    if (quad.face == FACE_NEG_Y)
      CHECK(quad.min.y == 0);
  }
}

TEST_CASE("faces between two solid voxels are culled")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  ChunkMeshGenerator generator(world);

  SUBCASE("same material merges into a 1x1x2 box")
  {
    chunk.getVoxel(4, 4, 4).type = BLOCK_DIRT;
    chunk.getVoxel(4, 5, 4).type = BLOCK_DIRT;

    std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

    CHECK(quads.size() == 6);
    CHECK(faceArea(quads, FACE_POS_X) == 2);
    CHECK(faceArea(quads, FACE_POS_Y) == 1);
  }

  SUBCASE("different materials still cull the shared face")
  {
    chunk.getVoxel(4, 4, 4).type = BLOCK_DIRT;
    chunk.getVoxel(4, 5, 4).type = BLOCK_GRASS;

    std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

    CHECK(quads.size() == 10);
    CHECK(countFaces(quads, FACE_POS_Y) == 1);
    CHECK(countFaces(quads, FACE_NEG_Y) == 1);
    CHECK(faceArea(quads, FACE_POS_X) == 2);
  }
}

TEST_CASE("a solid neighbour chunk culls the shared border face")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillChunk(chunk, BLOCK_DIRT);

  struct Neighbour
  {
    glm::ivec3 offset;
    uint32_t culledFace;
  };

  const Neighbour neighbours[] = {
      {{1, 0, 0}, FACE_POS_X},
      {{-1, 0, 0}, FACE_NEG_X},
      {{0, 1, 0}, FACE_POS_Y},
      {{0, -1, 0}, FACE_NEG_Y},
      {{0, 0, 1}, FACE_POS_Z},
      {{0, 0, -1}, FACE_NEG_Z},
  };

  for (const Neighbour &neighbour : neighbours)
  {
    CAPTURE(neighbour.culledFace);

    Chunk &other = addEmptyChunk(world, neighbour.offset);
    fillChunk(other, BLOCK_GRASS);

    ChunkMeshGenerator generator(world);
    std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

    CHECK(quads.size() == 5);
    CHECK(countFaces(quads, neighbour.culledFace) == 0);

    world.getChunks().erase(neighbour.offset);
  }
}

TEST_CASE("an empty neighbour chunk does not cull the border face")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillChunk(chunk, BLOCK_DIRT);
  addEmptyChunk(world, {1, 0, 0});
  ChunkMeshGenerator generator(world);

  std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

  CHECK(quads.size() == 6);
  CHECK(faceArea(quads, FACE_POS_X) == CHUNK_SIZE * CHUNK_SIZE);
}

TEST_CASE("only the touching voxels of a neighbour chunk cull border faces")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillChunk(chunk, BLOCK_DIRT);

  Chunk &west = addEmptyChunk(world, {-1, 0, 0});
  west.getVoxel(CHUNK_SIZE - 1, 3, 4).type = BLOCK_DIRT;
  west.getVoxel(CHUNK_SIZE - 2, 7, 7).type = BLOCK_DIRT;

  ChunkMeshGenerator generator(world);
  std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

  CHECK(faceArea(quads, FACE_NEG_X) == CHUNK_SIZE * CHUNK_SIZE - 1);
  CHECK(faceArea(quads, FACE_POS_X) == CHUNK_SIZE * CHUNK_SIZE);
}

TEST_CASE("indices are grouped by face direction with per-face counts")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  chunk.getVoxel(0, 0, 0).type = BLOCK_DIRT;
  chunk.getVoxel(3, 9, 2).type = BLOCK_GRASS;
  fillBox(chunk, {4, 2, 6}, {9, 5, 8}, BLOCK_DIRT);
  fillBox(chunk, {10, 10, 10}, {12, 11, 13}, BLOCK_GRASS);
  ChunkMeshGenerator generator(world);

  ChunkMesh mesh = generator.getChunkMesh(chunk);
  std::vector<Quad> quads = getQuads(mesh);

  uint32_t total = 0;
  for (uint32_t count : mesh.faceIndexCounts)
    total += count;
  REQUIRE(total == mesh.indices.size());

  uint32_t first = 0;
  for (uint32_t face = 0; face < CHUNK_FACE_COUNT; face++)
  {
    CAPTURE(face);
    const uint32_t count = mesh.faceIndexCounts[face];
    CHECK(count == static_cast<uint32_t>(countFaces(quads, face)) * 6);

    for (uint32_t i = first; i < first + count; i++)
      CHECK(decode(mesh.vertices[mesh.indices[i]]).face == face);

    first += count;
  }
}

TEST_CASE("an empty chunk has no face groups")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  ChunkMeshGenerator generator(world);

  ChunkMesh mesh = generator.getChunkMesh(chunk);

  for (uint32_t count : mesh.faceIndexCounts)
    CHECK(count == 0);
}

TEST_CASE("a chunk's mesh does not depend on its world position")
{
  auto buildMesh = [](glm::ivec3 pos)
  {
    World world(0);
    Chunk &chunk = addEmptyChunk(world, pos);
    chunk.getVoxel(0, 0, 0).type = BLOCK_DIRT;
    chunk.getVoxel(CHUNK_SIZE - 1, CHUNK_SIZE - 1, CHUNK_SIZE - 1).type = BLOCK_GRASS;
    fillBox(chunk, {4, 2, 6}, {9, 5, 8}, BLOCK_DIRT);
    ChunkMeshGenerator generator(world);
    return generator.getChunkMesh(chunk);
  };

  ChunkMesh atOrigin = buildMesh({0, 0, 0});
  ChunkMesh elsewhere = buildMesh({-3, -2, -5});

  REQUIRE(getQuads(atOrigin).size() == 18);
  REQUIRE(atOrigin.vertices.size() == elsewhere.vertices.size());
  for (size_t i = 0; i < atOrigin.vertices.size(); i++)
  {
    CAPTURE(i);
    CHECK(atOrigin.vertices[i].data == elsewhere.vertices[i].data);
    CHECK(atOrigin.vertices[i].textureId == elsewhere.vertices[i].textureId);
  }
  CHECK(atOrigin.indices == elsewhere.indices);
}

TEST_CASE("explicit borders replace world neighbours")
{
  World world(0);
  world.getChunks()[{1, 0, 0}].voxels.fill(Voxel{BLOCK_DIRT});
  Chunk chunk{};
  chunk.pos = {0, 0, 0};
  fillChunk(chunk, BLOCK_DIRT);
  ChunkMeshGenerator generator(world);

  SUBCASE("air borders expose every face")
  {
    std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk, ChunkBorders{}));

    for (uint32_t face = 0; face < CHUNK_FACE_COUNT; face++)
      CHECK(faceArea(quads, face) == CHUNK_SIZE * CHUNK_SIZE);
  }

  SUBCASE("solid borders cull every face")
  {
    ChunkBorders borders{};

    for (auto &face : borders.faces)
      face.fill(0xffff);

    CHECK(generator.getChunkMesh(chunk, borders).vertices.empty());
  }

  SUBCASE("a border bit culls only the face it touches")
  {
    ChunkBorders borders{};
    borders.faces[FACE_POS_Y][3] = static_cast<uint16_t>(1u << 5);
    borders.faces[FACE_NEG_X][7] = static_cast<uint16_t>(1u << 2);

    std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk, borders));

    CHECK(faceArea(quads, FACE_POS_Y) == CHUNK_SIZE * CHUNK_SIZE - 1);
    CHECK(faceArea(quads, FACE_NEG_X) == CHUNK_SIZE * CHUNK_SIZE - 1);
    CHECK(faceArea(quads, FACE_POS_X) == CHUNK_SIZE * CHUNK_SIZE);
  }
}

TEST_CASE("leaves do not cull the faces of neighbouring blocks")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  chunk.getVoxel(4, 4, 4).type = BLOCK_STONE;
  chunk.getVoxel(5, 4, 4).type = BLOCK_OAK_LEAVES;
  chunk.getVoxel(4, 5, 4).type = BLOCK_OAK_LOG;
  ChunkMeshGenerator generator(world);

  std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

  auto hasFace = [&](uint32_t face, uint32_t textureId, glm::ivec3 voxel)
  {
    const int flatAxis = static_cast<int>(face / 2);
    const int plane = voxel[flatAxis] + (face % 2 == 0 ? 1 : 0);

    for (const Quad &quad : quads)
    {
      if (quad.face != face || quad.textureId != textureId || quad.min[flatAxis] != plane)
        continue;

      glm::ivec3 inside = voxel;
      inside[flatAxis] = plane;

      if (glm::all(glm::lessThanEqual(quad.min, inside)) && glm::all(glm::greaterThanEqual(quad.max, inside)))
        return true;
    }

    return false;
  };

  CHECK(hasFace(FACE_POS_X, BLOCK_TEXTURE_STONE, {4, 4, 4}));
  CHECK_FALSE(hasFace(FACE_NEG_X, BLOCK_TEXTURE_OAK_LEAVES, {5, 4, 4}));
  CHECK_FALSE(hasFace(FACE_POS_Y, BLOCK_TEXTURE_STONE, {4, 4, 4}));
  CHECK_FALSE(hasFace(FACE_NEG_Y, BLOCK_TEXTURE_OAK_LOG_TOP, {4, 5, 4}));
}

TEST_CASE("faces between two leaves are kept")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  chunk.getVoxel(4, 4, 4).type = BLOCK_OAK_LEAVES;
  chunk.getVoxel(5, 4, 4).type = BLOCK_OAK_LEAVES;
  ChunkMeshGenerator generator(world);

  std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

  CHECK(countFaces(quads, FACE_POS_X) == 2);
  CHECK(countFaces(quads, FACE_NEG_X) == 2);
}

TEST_CASE("leaves in a neighbour chunk do not cull border faces")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  fillChunk(chunk, BLOCK_DIRT);

  Chunk &east = addEmptyChunk(world, {1, 0, 0});
  fillChunk(east, BLOCK_OAK_LEAVES);
  east.getVoxel(0, 3, 4).type = BLOCK_OAK_LOG;

  ChunkMeshGenerator generator(world);
  std::vector<Quad> quads = getQuads(generator.getChunkMesh(chunk));

  CHECK(faceArea(quads, FACE_POS_X) == CHUNK_SIZE * CHUNK_SIZE - 1);
}

namespace
{
Heightmap flatHeightmap(int height)
{
  Heightmap heightmap;
  heightmap.heights.fill(height);
  return heightmap;
}

Chunk &fillFromHeightmap(World &world, const Heightmap &heightmap)
{
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});

  for (int x = 0; x < CHUNK_SIZE; x++)
    for (int z = 0; z < CHUNK_SIZE; z++)
      for (int y = 0; y <= heightmap.at(x, z) && y < CHUNK_SIZE; y++)
        chunk.getVoxel(x, y, z).type = y == heightmap.at(x, z) ? BLOCK_GRASS : BLOCK_STONE;

  return chunk;
}

ChunkBorders sealedBorders()
{
  ChunkBorders borders{};
  borders.faces[FACE_NEG_Y].fill(0xffff);
  return borders;
}

size_t countSmoothVertices(const ChunkMesh &mesh)
{
  return static_cast<size_t>(std::count_if(mesh.vertices.begin(), mesh.vertices.end(), [](const ChunkVertex &vertex)
                                           { return (vertex.data & ChunkVertex::SMOOTH_NORMAL_BIT) != 0; }));
}
}

TEST_CASE("the worst-case chunk meshes fit 16-bit indices")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  ChunkMeshGenerator generator(world);
  Heightmap heightmap;

  for (int x = -1; x <= CHUNK_SIZE; x++)
    for (int z = -1; z <= CHUNK_SIZE; z++)
      heightmap.at(x, z) = (x * 7 + z * 13) % 11;

  const std::array<BlockType, 3> materials = {BLOCK_AIR, BLOCK_OAK_LEAVES, BLOCK_GRASS};

  auto fill = [&chunk](auto &&type)
  {
    for (int x = 0; x < CHUNK_SIZE; x++)
      for (int y = 0; y < CHUNK_SIZE; y++)
        for (int z = 0; z < CHUNK_SIZE; z++)
          chunk.getVoxel(x, y, z).type = type(x, y, z);
  };

  SUBCASE("leaves and air checkerboard")
  {
    fill([&](int x, int y, int z) { return materials[(x + y + z) % 2]; });
  }

  SUBCASE("grass and air checkerboard")
  {
    fill([&](int x, int y, int z) { return materials[(x + y + z) % 2 * 2]; });
  }

  SUBCASE("air, leaves and grass in a three-way pattern")
  {
    fill([&](int x, int y, int z) { return materials[(x + y + z) % 3]; });
  }

  SUBCASE("leaves rows separated by grass rows")
  {
    fill([&](int, int y, int z) { return materials[(y + z) % 2 + 1]; });
  }

  SUBCASE("leaves and grass checkerboard")
  {
    fill([&](int x, int y, int z) { return materials[(x + y + z) % 2 + 1]; });
  }

  ChunkMesh plain = generator.getChunkMesh(chunk, ChunkBorders{});
  ChunkMesh smooth = generator.getChunkMesh(chunk, ChunkBorders{}, &heightmap);

  CHECK(plain.vertices.size() <= MAX_CHUNK_MESH_VERTICES);
  CHECK(smooth.vertices.size() <= MAX_CHUNK_MESH_VERTICES);
}

TEST_CASE("a zero normal component round-trips exactly")
{
  const uint32_t packed = ChunkVertex::packNormal({0.0f, 1.0f, 0.0f});
  CHECK(((packed >> ChunkVertex::NORMAL_X_SHIFT) & ChunkVertex::NORMAL_MASK) * 2 == ChunkVertex::NORMAL_MAX);
  CHECK(((packed >> ChunkVertex::NORMAL_Z_SHIFT) & ChunkVertex::NORMAL_MASK) * 2 == ChunkVertex::NORMAL_MAX);
}

TEST_CASE("terrain gradient and smooth normal follow the heightmap slope")
{
  Heightmap heightmap;

  for (int x = -1; x <= CHUNK_SIZE; x++)
    for (int z = -1; z <= CHUNK_SIZE; z++)
      heightmap.at(x, z) = 4 + x;

  CHECK(terrainGradient(heightmap, 5, 5) == glm::ivec2(2, 0));

  const glm::vec3 normal = smoothTerrainNormal(heightmap, 5, 5);
  CHECK(normal.x < 0.0f);
  CHECK(normal.y > 0.0f);
  CHECK(normal.z == doctest::Approx(0.0f));
  CHECK(glm::length(normal) == doctest::Approx(1.0f));

  CHECK(terrainGradient(flatHeightmap(3), 5, 5) == glm::ivec2(0));
}

TEST_CASE("flat terrain with smooth heights still merges and has no smooth normals")
{
  World world(0);
  const Heightmap heightmap = flatHeightmap(5);
  Chunk &chunk = fillFromHeightmap(world, heightmap);
  ChunkMeshGenerator generator(world);

  ChunkMesh plain = generator.getChunkMesh(chunk, sealedBorders());
  ChunkMesh smooth = generator.getChunkMesh(chunk, sealedBorders(), &heightmap);

  CHECK(countSmoothVertices(smooth) == 0);
  CHECK(smooth.vertices.size() == plain.vertices.size());
}

TEST_CASE("sloped terrain gets per-vertex smooth normals on exposed faces only")
{
  World world(0);
  Heightmap heightmap;

  for (int x = -1; x <= CHUNK_SIZE; x++)
    for (int z = -1; z <= CHUNK_SIZE; z++)
      heightmap.at(x, z) = 2 + x / 4;

  Chunk &chunk = fillFromHeightmap(world, heightmap);
  ChunkMeshGenerator generator(world);
  ChunkMesh mesh = generator.getChunkMesh(chunk, sealedBorders(), &heightmap);

  REQUIRE(countSmoothVertices(mesh) > 0);

  for (const ChunkVertex &vertex : mesh.vertices)
  {
    if ((vertex.data & ChunkVertex::SMOOTH_NORMAL_BIT) == 0)
      continue;

    const DecodedVertex decoded = decode(vertex);
    CAPTURE(decoded.position);
    CHECK(decoded.face != FACE_NEG_Y);
    CHECK(decoded.face != FACE_POS_X);

    const uint32_t nx = (vertex.data >> ChunkVertex::NORMAL_X_SHIFT) & ChunkVertex::NORMAL_MASK;
    const uint32_t nz = (vertex.data >> ChunkVertex::NORMAL_Z_SHIFT) & ChunkVertex::NORMAL_MASK;
    const glm::vec3 expected = smoothTerrainNormal(heightmap, decoded.position.x, decoded.position.z);
    CHECK(nx / static_cast<float>(ChunkVertex::NORMAL_MAX) * 2.0f - 1.0f == doctest::Approx(expected.x).epsilon(0.05));
    CHECK(nz / static_cast<float>(ChunkVertex::NORMAL_MAX) * 2.0f - 1.0f == doctest::Approx(expected.z).epsilon(0.05));
  }
}

TEST_CASE("smooth faces cover the same area as the greedy mesh without duplicates")
{
  World world(0);
  Heightmap heightmap;

  for (int x = -1; x <= CHUNK_SIZE; x++)
    for (int z = -1; z <= CHUNK_SIZE; z++)
      heightmap.at(x, z) = 2 + (x + z) / 5;

  Chunk &chunk = fillFromHeightmap(world, heightmap);
  ChunkMeshGenerator generator(world);

  std::vector<Quad> plain = getQuads(generator.getChunkMesh(chunk, sealedBorders()));
  std::vector<Quad> smooth = getQuads(generator.getChunkMesh(chunk, sealedBorders(), &heightmap));

  CHECK(smooth.size() > plain.size());

  for (uint32_t face = 0; face < 6; face++)
  {
    CAPTURE(face);
    CHECK(faceArea(smooth, face) == faceArea(plain, face));
  }
}

TEST_CASE("only side faces with a different sideBelow texture carry a band texture")
{
  World world(0);
  Chunk &chunk = addEmptyChunk(world, {0, 0, 0});
  chunk.getVoxel(1, 1, 1).type = BLOCK_DIRT;
  chunk.getVoxel(5, 5, 5).type = BLOCK_STONE;
  ChunkMeshGenerator generator(world);

  for (const Quad &quad : getQuads(generator.getChunkMesh(chunk)))
    CHECK(ChunkVertex::bandTexture(quad.textureId) == 0);
}
