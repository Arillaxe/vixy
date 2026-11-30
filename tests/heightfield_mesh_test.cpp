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
  glm::vec3 normal;
};

DecodedHeightfieldVertex decode(const ChunkVertex &vertex)
{
  const bool smooth = (vertex.data & ChunkVertex::SMOOTH_NORMAL_BIT) != 0;
  glm::vec3 normal(0.0f, 1.0f, 0.0f);

  if (smooth)
  {
    const float nx = static_cast<float>((vertex.data >> ChunkVertex::NORMAL_X_SHIFT) & ChunkVertex::NORMAL_MASK) / ChunkVertex::NORMAL_MAX * 2.0f - 1.0f;
    const float nz = static_cast<float>((vertex.data >> ChunkVertex::NORMAL_Z_SHIFT) & ChunkVertex::NORMAL_MASK) / ChunkVertex::NORMAL_MAX * 2.0f - 1.0f;
    normal = glm::vec3(nx, std::sqrt(std::max(1.0f - nx * nx - nz * nz, 0.0f)), nz);
  }

  return {
      static_cast<int>(vertex.data & 31u),
      static_cast<int>((vertex.data >> 10) & 31u),
      (vertex.data >> 15) & 7u,
      vertex.textureId & ChunkVertex::TEXTURE_MASK,
      ChunkVertex::unpackHeight(vertex.textureId >> ChunkVertex::BAND_TEXTURE_SHIFT),
      static_cast<float>((vertex.data >> 5) & 31u) / ChunkVertex::TINT_MAX,
      smooth,
      normal,
  };
}

size_t countFace(const ChunkMesh &mesh, uint32_t face)
{
  size_t count = 0;

  for (const ChunkVertex &vertex : mesh.vertices)
    count += decode(vertex).face == face;

  return count;
}

struct WallQuad
{
  glm::ivec2 a;
  glm::ivec2 b;
  float bottom;
  float top;
  glm::vec3 normal;
  uint32_t texture;
};

std::vector<WallQuad> wallQuads(const ChunkMesh &mesh)
{
  std::vector<WallQuad> walls;

  for (size_t i = 0; i + 3 < mesh.vertices.size(); i += 4)
  {
    const DecodedHeightfieldVertex bottom = decode(mesh.vertices[i]);
    const DecodedHeightfieldVertex other = decode(mesh.vertices[i + 1]);
    const DecodedHeightfieldVertex top = decode(mesh.vertices[i + 2]);

    if (bottom.face != ChunkVertex::HEIGHTFIELD_FACE || !bottom.smooth)
      continue;

    walls.push_back({{bottom.x, bottom.z}, {other.x, other.z}, bottom.height, top.height, bottom.normal, bottom.texture});
  }

  return walls;
}

bool isBorderWall(const WallQuad &wall)
{
  if (wall.a.x == wall.b.x)
    return wall.a.x == 0 || wall.a.x == CHUNK_SIZE;

  return wall.a.y == 0 || wall.a.y == CHUNK_SIZE;
}

bool wallSpans(const WallQuad &wall, glm::ivec2 a, glm::ivec2 b)
{
  if (a.x == b.x)
    return wall.a.x == a.x && wall.b.x == a.x && wall.a.y <= a.y && wall.b.y >= b.y;

  return wall.a.y == a.y && wall.b.y == a.y && wall.a.x <= a.x && wall.b.x >= b.x;
}

float coveredDepth(const std::vector<WallQuad> &walls, glm::ivec2 a, glm::ivec2 b, float top)
{
  float bottom = top;
  bool extended = true;

  while (extended)
  {
    extended = false;

    for (const WallQuad &wall : walls)
    {
      if (wallSpans(wall, a, b) && wall.top >= bottom && wall.bottom < bottom)
      {
        bottom = wall.bottom;
        extended = true;
      }
    }
  }

  return bottom;
}

constexpr size_t SURFACE_QUADS = CHUNK_SIZE * CHUNK_SIZE;
constexpr size_t FLAT_SKIRT_QUADS = 4;
}

TEST_CASE("flat heightfield mesh has one flat quad per cell plus one merged skirt per side in one face group")
{
  const int step = 8;
  CoarseSurface surface = makeSurface([](int, int) { return 40.0f; });
  ChunkMesh mesh = generateHeightfieldMesh(surface, step, glm::ivec2(0));

  CHECK(mesh.vertices.size() == (SURFACE_QUADS + FLAT_SKIRT_QUADS) * 4);
  CHECK(mesh.indices.size() == (SURFACE_QUADS + FLAT_SKIRT_QUADS) * 6);

  for (uint32_t face = 0; face < CHUNK_FACE_COUNT; ++face)
    CHECK(mesh.faceIndexCounts[face] == (face == 2 ? mesh.indices.size() : 0));

  for (uint32_t index : mesh.indices)
    CHECK(index < mesh.vertices.size());

  for (size_t i = 0; i < SURFACE_QUADS * 4; ++i)
  {
    const DecodedHeightfieldVertex vertex = decode(mesh.vertices[i]);
    CHECK(vertex.face == ChunkVertex::HEIGHTFIELD_FACE);
    CHECK_FALSE(vertex.smooth);
    CHECK(vertex.height == 40.0f);
    CHECK(vertex.texture == BLOCK_FACE_TEXTURES[BLOCK_GRASS].top);
    CHECK(vertex.x <= CHUNK_SIZE);
    CHECK(vertex.z <= CHUNK_SIZE);
  }

  CHECK(mesh.minY < 40.0f * VOXEL_SIZE);
  CHECK(mesh.maxY > 40.0f * VOXEL_SIZE);
}

TEST_CASE("heightfield quads are flat and snapped to whole voxels with step walls between them")
{
  const int step = 8;
  CoarseSurface surface = makeSurface([](int x, int) { return 20.3f + x * 1.0f; });
  ChunkMesh mesh = generateHeightfieldMesh(surface, step, glm::ivec2(0));

  for (size_t quad = 0; quad < SURFACE_QUADS; ++quad)
  {
    const DecodedHeightfieldVertex first = decode(mesh.vertices[quad * 4]);
    CAPTURE(quad);
    CHECK(first.height == std::round(first.height));
    CHECK(first.height == heightfieldQuadHeight(surface, first.x, first.z, step));

    for (size_t corner = 1; corner < 4; ++corner)
      CHECK(decode(mesh.vertices[quad * 4 + corner]).height == first.height);
  }

  size_t inner = 0;

  for (const WallQuad &wall : wallQuads(mesh))
  {
    if (isBorderWall(wall))
      continue;

    ++inner;
    CAPTURE(wall.a.x);
    CHECK(wall.a.x == wall.b.x);
    CHECK(wall.a.y == 0);
    CHECK(wall.b.y == CHUNK_SIZE);
    CHECK(wall.normal.x == doctest::Approx(-1.0f));
    CHECK(wall.top - wall.bottom == 1.0f);
    CHECK(wall.texture == BLOCK_FACE_TEXTURES[BLOCK_GRASS].side);
    CHECK(wall.top == heightfieldQuadHeight(surface, wall.a.x, wall.a.y, step));
    CHECK(wall.bottom == heightfieldQuadHeight(surface, wall.a.x - 1, wall.a.y, step));
  }

  CHECK(inner == CHUNK_SIZE - 1);
}

TEST_CASE("one voxel grass steps use the grass side and taller steps use dirt")
{
  const int step = 8;
  CoarseSurface surface = makeSurface([](int x, int) { return x >= 8 ? 30.0f : 26.0f; });
  ChunkMesh mesh = generateHeightfieldMesh(surface, step, glm::ivec2(0));

  int tall = 0;

  for (const WallQuad &wall : wallQuads(mesh))
  {
    if (isBorderWall(wall))
      continue;

    CAPTURE(wall.a.x);
    CHECK(wall.normal.x == doctest::Approx(-1.0f));
    CHECK(wall.a.y == 0);
    CHECK(wall.b.y == CHUNK_SIZE);

    if (wall.a.x == 8)
    {
      ++tall;
      CHECK(wall.top == 30.0f);
      CHECK(wall.bottom == 28.0f);
      CHECK(wall.texture == BLOCK_FACE_TEXTURES[BLOCK_GRASS].sideBelow);
    }
  }

  CHECK(tall == 1);

  CoarseSurface gentle = makeSurface([](int x, int) { return x >= 8 ? 27.0f : 26.0f; });

  for (const WallQuad &wall : wallQuads(generateHeightfieldMesh(gentle, step, glm::ivec2(0))))
  {
    if (!isBorderWall(wall))
      CHECK(wall.texture == BLOCK_FACE_TEXTURES[BLOCK_GRASS].side);
  }
}

TEST_CASE("skirts pick their texture from the step they expose, not their full depth")
{
  const int step = 8;
  CoarseSurface surface = makeSurface([](int x, int) { return 40.0f - x * 0.125f; });
  const std::vector<WallQuad> walls = wallQuads(generateHeightfieldMesh(surface, step, glm::ivec2(0)));
  int eastSkirts = 0;

  for (const WallQuad &wall : walls)
  {
    if (wall.a.x != CHUNK_SIZE || wall.b.x != CHUNK_SIZE)
      continue;

    ++eastSkirts;
    CHECK(wall.top - wall.bottom > 1.0f);
    CHECK(heightfieldQuadHeight(surface, CHUNK_SIZE - 1, wall.a.y, step) - heightfieldQuadHeight(surface, CHUNK_SIZE, wall.a.y, step) <= 1.0f);
    CHECK(wall.texture == BLOCK_FACE_TEXTURES[BLOCK_GRASS].side);
  }

  CHECK(eastSkirts > 0);
}

TEST_CASE("heightfield triangles face along their normals")
{
  ChunkGenerator generator(11);
  const int step = 8;
  ChunkMesh mesh = generateHeightfieldMesh(generator.getCoarseSurface(-3, 4, step), step, glm::ivec2(-3, 4) * (CHUNK_SIZE * step));

  auto position = [step](const DecodedHeightfieldVertex &vertex)
  {
    return glm::vec3(vertex.x * step, vertex.height, vertex.z * step);
  };

  size_t checked = 0;

  for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
  {
    const DecodedHeightfieldVertex v0 = decode(mesh.vertices[mesh.indices[i]]);
    const DecodedHeightfieldVertex v1 = decode(mesh.vertices[mesh.indices[i + 1]]);
    const DecodedHeightfieldVertex v2 = decode(mesh.vertices[mesh.indices[i + 2]]);

    if (v0.face != ChunkVertex::HEIGHTFIELD_FACE)
      continue;

    const glm::vec3 geometric = glm::cross(position(v1) - position(v0), position(v2) - position(v0));

    CAPTURE(i);
    CHECK(glm::dot(geometric, v0.normal) > 0.0f);
    ++checked;
  }

  CHECK(checked > (SURFACE_QUADS + FLAT_SKIRT_QUADS) * 2);
}

TEST_CASE("heightfield corner and quad heights match between neighbouring cells")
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
  }

  for (int i = -1; i <= CHUNK_SIZE; ++i)
  {
    CAPTURE(i);
    CHECK(heightfieldQuadHeight(west, CHUNK_SIZE, i, step) == heightfieldQuadHeight(east, 0, i, step));
    CHECK(heightfieldQuadHeight(west, CHUNK_SIZE - 1, i, step) == heightfieldQuadHeight(east, -1, i, step));
    CHECK(heightfieldQuadHeight(west, i, CHUNK_SIZE, step) == heightfieldQuadHeight(north, i, 0, step));
  }
}

TEST_CASE("steps across a cell border are closed by the skirts")
{
  ChunkGenerator generator(7);
  const int step = 8;

  CoarseSurface westSurface = generator.getCoarseSurface(2, 3, step);
  CoarseSurface eastSurface = generator.getCoarseSurface(3, 3, step);
  const std::vector<WallQuad> westWalls = wallQuads(generateHeightfieldMesh(westSurface, step, glm::ivec2(2, 3) * (CHUNK_SIZE * step)));
  const std::vector<WallQuad> eastWalls = wallQuads(generateHeightfieldMesh(eastSurface, step, glm::ivec2(3, 3) * (CHUNK_SIZE * step)));

  for (int i = 0; i < CHUNK_SIZE; ++i)
  {
    const float westTop = heightfieldQuadHeight(westSurface, CHUNK_SIZE - 1, i, step);
    const float eastTop = heightfieldQuadHeight(eastSurface, 0, i, step);
    CAPTURE(i);

    CHECK(coveredDepth(westWalls, {CHUNK_SIZE, i}, {CHUNK_SIZE, i + 1}, westTop) <= std::min(eastTop, westTop - 2.0f * step));
    CHECK(coveredDepth(eastWalls, {0, i}, {0, i + 1}, eastTop) <= std::min(westTop, eastTop - 2.0f * step));
  }
}

TEST_CASE("heightfield culling bounds contain every vertex")
{
  ChunkGenerator generator(5);

  for (int step : {8, 32})
  {
    CAPTURE(step);
    ChunkMesh mesh = generateHeightfieldMesh(generator.getCoarseSurface(1, -2, step), step, glm::ivec2(1, -2) * (CHUNK_SIZE * step));

    for (const ChunkVertex &vertex : mesh.vertices)
    {
      const DecodedHeightfieldVertex decoded = decode(vertex);

      if (decoded.face != ChunkVertex::HEIGHTFIELD_FACE)
        continue;

      CHECK(decoded.height * VOXEL_SIZE >= mesh.minY);
      CHECK(decoded.height * VOXEL_SIZE <= mesh.maxY);
    }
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

  for (const WallQuad &wall : wallQuads(mesh))
    CHECK(wall.texture == BLOCK_FACE_TEXTURES[BLOCK_STONE].side);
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
  const std::vector<WallQuad> walls = wallQuads(generateHeightfieldMesh(surface, step, glm::ivec2(0)));

  CHECK(walls.size() == FLAT_SKIRT_QUADS);

  for (const WallQuad &wall : walls)
  {
    CHECK(isBorderWall(wall));
    CHECK(coveredDepth(walls, wall.a, wall.b, 50.0f) < 50.0f - 2.0f * step);
  }
}

TEST_CASE("forested heightfield cells get double-sided crossed impostors up to the impostor range")
{
  CoarseSurface forest = makeSurface([](int, int) { return 30.0f; }, 1.0f);
  const size_t baseVertices = (SURFACE_QUADS + FLAT_SKIRT_QUADS) * 4;

  ChunkMesh near = generateHeightfieldMesh(forest, 8, glm::ivec2(1024, -512));
  REQUIRE(near.vertices.size() > baseVertices);
  CHECK(countFace(near, ChunkVertex::IMPOSTOR_FACE) == near.vertices.size() - baseVertices);
  CHECK((near.vertices.size() - baseVertices) % 8 == 0);
  CHECK(near.indices.size() - baseVertices / 4 * 6 == (near.vertices.size() - baseVertices) * 3);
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

TEST_CASE("the worst-case heightfield meshes fit 16-bit indices")
{
  const int step = IMPOSTOR_MAX_STEP;

  CoarseSurface rough = makeSurface([](int x, int z) { return 30.0f + static_cast<float>((x * 7 + z * 13) % 11); }, 1.0f);
  CoarseSurface bumpy = makeSurface([](int x, int z) { return 30.0f + static_cast<float>((x + z) & 1); }, 1.0f);

  for (const CoarseSurface *surface : {&rough, &bumpy})
  {
    ChunkMesh mesh = generateHeightfieldMesh(*surface, step, glm::ivec2(0));
    CHECK(mesh.vertices.size() <= MAX_CHUNK_MESH_VERTICES);
  }

  CHECK(countFace(generateHeightfieldMesh(bumpy, step, glm::ivec2(0)), ChunkVertex::IMPOSTOR_FACE) > 0);
}

TEST_CASE("stone slopes get no impostors even under full forest cover")
{
  const int step = 8;
  CoarseSurface steep = makeSurface([](int x, int) { return 20.0f + x * 2.0f * step; }, 1.0f);

  CHECK(countFace(generateHeightfieldMesh(steep, step, glm::ivec2(0)), ChunkVertex::IMPOSTOR_FACE) == 0);
}
