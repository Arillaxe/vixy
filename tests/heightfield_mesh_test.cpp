#include <doctest.h>
#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/voxel.hpp>

namespace
{
CoarseSurface makeSurface(auto &&height, float forest = 0.0f)
{
  CoarseSurface surface;

  for (int x = -SURFACE_MARGIN; x <= CHUNK_SIZE + SURFACE_MARGIN; ++x)
  {
    for (int z = -SURFACE_MARGIN; z <= CHUNK_SIZE + SURFACE_MARGIN; ++z)
    {
      surface.height(x, z) = height(x, z);
      surface.forestCover(x, z) = forest;
    }
  }

  return surface;
}

struct DecodedHeightfieldVertex
{
  int x;
  int z;
  uint32_t face;
  uint32_t texture;
  float height;
  float tint;
  bool smooth;
};

DecodedHeightfieldVertex decode(const ChunkVertex &vertex)
{
  return {
      static_cast<int>(vertex.data & 31u),
      static_cast<int>((vertex.data >> 10) & 31u),
      (vertex.data >> 15) & 7u,
      vertex.textureId & ChunkVertex::TEXTURE_MASK,
      ChunkVertex::unpackHeight(vertex.textureId >> ChunkVertex::BAND_TEXTURE_SHIFT),
      static_cast<float>((vertex.data >> 5) & 31u) / ChunkVertex::TINT_MAX,
      (vertex.data & ChunkVertex::SMOOTH_NORMAL_BIT) != 0,
  };
}

constexpr size_t SURFACE_QUADS = CHUNK_SIZE * CHUNK_SIZE;
constexpr size_t SKIRT_QUADS = 4 * CHUNK_SIZE;
}

TEST_CASE("heightfield mesh has one quad per cell plus edge skirts in one face group")
{
  const int step = 8;
  CoarseSurface surface = makeSurface([](int, int) { return 40.0f; });
  ChunkMesh mesh = generateHeightfieldMesh(surface, step, glm::ivec2(0));

  CHECK(mesh.vertices.size() == (SURFACE_QUADS + SKIRT_QUADS) * 4);
  CHECK(mesh.indices.size() == (SURFACE_QUADS + SKIRT_QUADS) * 6);

  for (uint32_t face = 0; face < CHUNK_FACE_COUNT; ++face)
    CHECK(mesh.faceIndexCounts[face] == (face == 2 ? mesh.indices.size() : 0));

  for (uint32_t index : mesh.indices)
    CHECK(index < mesh.vertices.size());

  for (size_t i = 0; i < SURFACE_QUADS * 4; ++i)
  {
    const DecodedHeightfieldVertex vertex = decode(mesh.vertices[i]);
    CHECK(vertex.face == ChunkVertex::HEIGHTFIELD_FACE);
    CHECK(vertex.smooth);
    CHECK(vertex.height == doctest::Approx(40.0f).epsilon(0.001));
    CHECK(vertex.texture == BLOCK_FACE_TEXTURES[BLOCK_GRASS].top);
    CHECK(vertex.x <= CHUNK_SIZE);
    CHECK(vertex.z <= CHUNK_SIZE);
  }

  CHECK(mesh.minY < 40.0f * VOXEL_SIZE);
  CHECK(mesh.maxY > 40.0f * VOXEL_SIZE);
}

TEST_CASE("heightfield corner heights match between neighbouring cells")
{
  ChunkGenerator generator(7);
  const int step = 8;

  CoarseSurface west = generator.getCoarseSurface(2, 3, step);
  CoarseSurface east = generator.getCoarseSurface(3, 3, step);
  CoarseSurface north = generator.getCoarseSurface(2, 4, step);

  for (int i = -SURFACE_MARGIN; i <= CHUNK_SIZE + SURFACE_MARGIN; ++i)
  {
    CAPTURE(i);
    CHECK(west.height(CHUNK_SIZE + 1, i) == east.height(1, i));
    CHECK(west.height(CHUNK_SIZE + 2, i) == east.height(2, i));
    CHECK(west.forestCover(CHUNK_SIZE - 1, i) == east.forestCover(-1, i));
  }

  for (int i = 0; i <= CHUNK_SIZE; ++i)
  {
    CAPTURE(i);
    CHECK(west.height(CHUNK_SIZE, i) == east.height(0, i));
    CHECK(west.height(i, CHUNK_SIZE) == north.height(i, 0));

    const HeightfieldCorner a = getHeightfieldCorner(west, CHUNK_SIZE, i, step);
    const HeightfieldCorner b = getHeightfieldCorner(east, 0, i, step);
    CHECK(a.height == b.height);
    CHECK(a.tint == b.tint);
    CHECK(a.normal.x == b.normal.x);
    CHECK(a.normal.z == b.normal.z);
  }
}

TEST_CASE("coarse surface heights follow the full-resolution terrain")
{
  ChunkGenerator generator(3);
  const int step = 16;
  const int cellX = -2;
  const int cellZ = 5;
  CoarseSurface surface = generator.getCoarseSurface(cellX, cellZ, step);

  for (int i = 0; i <= CHUNK_SIZE; i += 4)
  {
    const int x = cellX * CHUNK_SIZE * step + i * step;
    const int z = cellZ * CHUNK_SIZE * step + i * step;
    CAPTURE(i);
    CHECK(std::abs(surface.height(i, i) - generator.getWorldHeight(x, z)) <= 6.0f);
  }
}

TEST_CASE("steep heightfield corners turn to stone and drop the forest tint")
{
  const int step = 8;
  CoarseSurface surface = makeSurface([](int x, int) { return 20.0f + x * 2.0f * step; }, 1.0f);
  ChunkMesh mesh = generateHeightfieldMesh(surface, step, glm::ivec2(0));

  for (size_t i = 0; i < SURFACE_QUADS * 4; ++i)
  {
    const DecodedHeightfieldVertex vertex = decode(mesh.vertices[i]);
    CHECK(vertex.texture == BLOCK_FACE_TEXTURES[BLOCK_STONE].top);
    CHECK(vertex.tint == 0.0f);
  }
}

TEST_CASE("forest cover raises and tints flat heightfield ground")
{
  const int step = 8;
  CoarseSurface surface = makeSurface([](int, int) { return 30.0f; }, 1.0f);
  ChunkMesh mesh = generateHeightfieldMesh(surface, step, glm::ivec2(0));

  const DecodedHeightfieldVertex vertex = decode(mesh.vertices[0]);
  CHECK(vertex.tint == 1.0f);
  CHECK(vertex.height == doctest::Approx(30.0f + FOREST_CANOPY_HEIGHT).epsilon(0.001));
}

TEST_CASE("skirts hang below the surface edge")
{
  const int step = 16;
  CoarseSurface surface = makeSurface([](int, int) { return 50.0f; });
  ChunkMesh mesh = generateHeightfieldMesh(surface, step, glm::ivec2(0));

  for (size_t quad = SURFACE_QUADS; quad < SURFACE_QUADS + SKIRT_QUADS; ++quad)
  {
    const DecodedHeightfieldVertex bottom = decode(mesh.vertices[quad * 4]);
    const DecodedHeightfieldVertex top = decode(mesh.vertices[quad * 4 + 2]);
    CHECK(bottom.height < top.height - step);
    CHECK((bottom.x == 0 || bottom.x == CHUNK_SIZE || bottom.z == 0 || bottom.z == CHUNK_SIZE));
  }
}

TEST_CASE("forested heightfield cells get double-sided crossed impostors up to the impostor range")
{
  CoarseSurface forest = makeSurface([](int, int) { return 30.0f; }, 1.0f);
  const size_t baseVertices = (SURFACE_QUADS + SKIRT_QUADS) * 4;

  ChunkMesh near = generateHeightfieldMesh(forest, 8, glm::ivec2(1024, -512));
  REQUIRE(near.vertices.size() > baseVertices);
  CHECK((near.vertices.size() - baseVertices) % 8 == 0);
  CHECK(near.indices.size() - (SURFACE_QUADS + SKIRT_QUADS) * 6 == (near.vertices.size() - baseVertices) * 3);
  CHECK(near.faceIndexCounts[2] == near.indices.size());

  for (size_t i = baseVertices; i < near.vertices.size(); ++i)
  {
    const ChunkVertex &vertex = near.vertices[i];
    CHECK(((vertex.data >> 15) & 7u) == ChunkVertex::IMPOSTOR_FACE);
    CHECK((vertex.textureId & ChunkVertex::TEXTURE_MASK) == BLOCK_TEXTURE_OAK_IMPOSTOR);
    CHECK(ChunkVertex::unpackHeight(vertex.textureId >> ChunkVertex::BAND_TEXTURE_SHIFT) == doctest::Approx(30.0f + FOREST_CANOPY_HEIGHT * IMPOSTOR_CANOPY_LIFT).epsilon(0.001));
  }

  CHECK(near.maxY >= (30.0f + FOREST_CANOPY_HEIGHT * IMPOSTOR_CANOPY_LIFT + impostorHeight(8)) * VOXEL_SIZE);

  ChunkMesh again = generateHeightfieldMesh(forest, 8, glm::ivec2(1024, -512));
  CHECK(again.vertices.size() == near.vertices.size());

  CHECK(generateHeightfieldMesh(forest, 16, glm::ivec2(0)).vertices.size() == baseVertices);
  CHECK(generateHeightfieldMesh(makeSurface([](int, int) { return 30.0f; }), 8, glm::ivec2(0)).vertices.size() == baseVertices);
}

TEST_CASE("stone slopes get no impostors even under full forest cover")
{
  const int step = 8;
  CoarseSurface steep = makeSurface([](int x, int) { return 20.0f + x * 2.0f * step; }, 1.0f);

  CHECK(generateHeightfieldMesh(steep, step, glm::ivec2(0)).vertices.size() == (SURFACE_QUADS + SKIRT_QUADS) * 4);
}
