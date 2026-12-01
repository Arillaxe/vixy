#include <doctest.h>
#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/lod.hpp>
#include <core/math.hpp>
#include <core/voxel.hpp>
#include <set>
#include <tuple>

namespace
{
HeightfieldCell makeCell(int step, auto &&top, std::vector<Tree> trees = {})
{
  HeightfieldCell cell;

  cell.columnWidth = heightfieldColumnWidth(step);
  cell.tops.resize(HEIGHTFIELD_GRID_SIZE * HEIGHTFIELD_GRID_SIZE);
  cell.trees = std::move(trees);

  for (int x = -1; x <= HEIGHTFIELD_COLUMNS; ++x)
  {
    for (int z = -1; z <= HEIGHTFIELD_COLUMNS; ++z)
      cell.tops[HeightfieldCell::index(x, z)] = top(x, z);
  }

  return cell;
}

struct Decoded
{
  uint32_t face;
  uint32_t direction;
  int x;
  int z;
  uint32_t texture;
  uint32_t band;
  int width;
  float height;
  uint32_t ao;
};

Decoded decode(const ChunkVertex &vertex)
{
  const uint32_t data = vertex.data;
  const uint32_t face = (data >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK;
  const uint32_t texture = vertex.textureId & ChunkVertex::TEXTURE_MASK;
  const float height = ChunkVertex::unpackHeight(ChunkVertex::packedHeight(vertex.textureId));

  if (face == ChunkVertex::BOX_FACE)
  {
    return {
        face,
        (data >> ChunkVertex::BOX_DIRECTION_SHIFT) & ChunkVertex::DIRECTION_MASK,
        static_cast<int>(data & ChunkVertex::BOX_X_MASK),
        static_cast<int>((data >> ChunkVertex::BOX_Z_SHIFT) & ChunkVertex::BOX_X_MASK),
        texture,
        0,
        1,
        height,
        ChunkVertex::ao(vertex.textureId),
    };
  }

  return {
      face,
      (data >> ChunkVertex::HEIGHTFIELD_DIRECTION_SHIFT) & ChunkVertex::DIRECTION_MASK,
      static_cast<int>(data & ChunkVertex::HEIGHTFIELD_X_MASK),
      static_cast<int>((data >> ChunkVertex::HEIGHTFIELD_Z_SHIFT) & ChunkVertex::HEIGHTFIELD_X_MASK),
      texture,
      (data >> ChunkVertex::HEIGHTFIELD_BAND_SHIFT) & ChunkVertex::HEIGHTFIELD_BAND_MASK,
      1 << (data >> ChunkVertex::HEIGHTFIELD_WIDTH_SHIFT),
      height,
      ChunkVertex::ao(vertex.textureId),
  };
}

glm::vec3 blockPosition(const Decoded &vertex)
{
  return glm::vec3(vertex.x * vertex.width, vertex.height, vertex.z * vertex.width);
}

constexpr std::array<glm::vec3, 6> NORMALS = {{
    {1.0f, 0.0f, 0.0f},
    {-1.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f},
    {0.0f, -1.0f, 0.0f},
    {0.0f, 0.0f, 1.0f},
    {0.0f, 0.0f, -1.0f},
}};

struct Quad
{
  Decoded corners[4];

  const Decoded &first() const { return corners[0]; }
  float bottom() const { return std::min({corners[0].height, corners[1].height, corners[2].height, corners[3].height}); }
  float top() const { return std::max({corners[0].height, corners[1].height, corners[2].height, corners[3].height}); }
  glm::ivec2 minCorner() const { return {std::min({corners[0].x, corners[1].x, corners[2].x, corners[3].x}), std::min({corners[0].z, corners[1].z, corners[2].z, corners[3].z})}; }
  glm::ivec2 maxCorner() const { return {std::max({corners[0].x, corners[1].x, corners[2].x, corners[3].x}), std::max({corners[0].z, corners[1].z, corners[2].z, corners[3].z})}; }
};

std::vector<Quad> quads(const ChunkMesh &mesh, uint32_t face)
{
  std::vector<Quad> result;

  for (size_t i = 0; i + 3 < mesh.vertices.size(); i += 4)
  {
    Quad quad{{decode(mesh.vertices[i]), decode(mesh.vertices[i + 1]), decode(mesh.vertices[i + 2]), decode(mesh.vertices[i + 3])}};

    if (quad.first().face == face)
      result.push_back(quad);
  }

  return result;
}

std::vector<Quad> walls(const ChunkMesh &mesh)
{
  std::vector<Quad> result;

  for (const Quad &quad : quads(mesh, ChunkVertex::HEIGHTFIELD_FACE))
  {
    if (quad.first().direction != 2)
      result.push_back(quad);
  }

  return result;
}

float coveredBottom(const std::vector<Quad> &wallQuads, int lineX, int z, float top)
{
  float bottom = top;
  bool extended = true;

  while (extended)
  {
    extended = false;

    for (const Quad &wall : wallQuads)
    {
      const glm::ivec2 low = wall.minCorner();
      const glm::ivec2 high = wall.maxCorner();

      if (low.x == lineX && high.x == lineX && low.y <= z && high.y >= z + 1 && wall.top() >= bottom && wall.bottom() < bottom)
      {
        bottom = wall.bottom();
        extended = true;
      }
    }
  }

  return bottom;
}

int boxQuadCount(const ChunkMesh &mesh)
{
  return static_cast<int>(quads(mesh, ChunkVertex::BOX_FACE).size());
}

Tree makeTree(int x, int y, int z, int trunkHeight = 5)
{
  return Tree{.x = x, .y = y, .z = z, .trunkHeight = trunkHeight, .canopyRadiusSquared = 6, .seed = 1};
}

const uint32_t GRASS_SIDE = BLOCK_FACE_TEXTURES[BLOCK_GRASS].side;
const uint32_t DIRT_BAND = BLOCK_FACE_TEXTURES[BLOCK_GRASS].sideBelow + 1u;
const uint32_t STONE_SIDE = BLOCK_FACE_TEXTURES[BLOCK_STONE].side;
}

TEST_CASE("heightfield columns are narrower than a coarse voxel and match the LOD 2 width at LOD 3")
{
  CHECK(heightfieldColumnWidth(1 << LOD_HEIGHTFIELD_MIN_LEVEL) == 1 << (LOD_HEIGHTFIELD_MIN_LEVEL - 1));

  for (int level = LOD_HEIGHTFIELD_MIN_LEVEL; level <= LOD_MAX_LEVEL; ++level)
  {
    const int step = 1 << level;
    CAPTURE(level);
    CHECK(heightfieldColumnWidth(step) * 2 == step);
    CHECK(heightfieldColumnWidth(step) > HEIGHTFIELD_SAMPLE_OFFSET);
    CHECK(static_cast<uint32_t>(HEIGHTFIELD_COLUMNS) <= ChunkVertex::HEIGHTFIELD_X_MASK);
    CHECK(static_cast<uint32_t>(CHUNK_SIZE * step) <= ChunkVertex::BOX_X_MASK);
  }
}

TEST_CASE("a flat heightfield cell is one merged top and grass-over-stone skirts")
{
  const int step = 8;
  const int width = heightfieldColumnWidth(step);
  ChunkMesh mesh = generateHeightfieldMesh(makeCell(step, [](int, int) { return 40; }), step, glm::ivec2(0));

  const std::vector<Quad> tops = quads(mesh, ChunkVertex::HEIGHTFIELD_FACE);
  const std::vector<Quad> sides = walls(mesh);

  CHECK(tops.size() - sides.size() == 1);
  CHECK(sides.size() == 8);
  CHECK(mesh.vertices.size() == 9 * 4);
  CHECK(mesh.indices.size() == 9 * 6);
  CHECK(mesh.faceIndexCounts[2] == 6);
  CHECK(mesh.faceIndexCounts[3] == 0);

  for (uint32_t face : {0u, 1u, 4u, 5u})
    CHECK(mesh.faceIndexCounts[face] == 12);

  for (uint32_t index : mesh.indices)
    CHECK(index < mesh.vertices.size());

  for (const Quad &quad : tops)
  {
    if (quad.first().direction != 2)
      continue;

    CHECK(quad.minCorner() == glm::ivec2(0));
    CHECK(quad.maxCorner() == glm::ivec2(HEIGHTFIELD_COLUMNS));
    CHECK(quad.top() == 40.0f);
    CHECK(quad.first().texture == BLOCK_FACE_TEXTURES[BLOCK_GRASS].top);
    CHECK(quad.first().band == 0);
    CHECK(quad.first().width == width);
  }

  for (const Quad &wall : sides)
  {
    if (wall.first().texture == GRASS_SIDE)
    {
      CHECK(wall.top() == 40.0f);
      CHECK(wall.bottom() == 40.0f - width);
      CHECK(wall.first().band == DIRT_BAND);
    }
    else
    {
      CHECK(wall.first().texture == STONE_SIDE);
      CHECK(wall.top() == 40.0f - width);
      CHECK(wall.bottom() == 40.0f - (HEIGHTFIELD_SKIRT_COLUMNS * width));
      CHECK(wall.first().band == 0);
    }
  }

  CHECK(mesh.minY == (40.0f - HEIGHTFIELD_SKIRT_COLUMNS * width) * VOXEL_SIZE);
  CHECK(mesh.maxY == 40.0f * VOXEL_SIZE);
}

TEST_CASE("a one-block step is a dirt-banded grass wall and a two-block cliff is stone, merged along the edge")
{
  const int step = 8;
  const int width = heightfieldColumnWidth(step);

  for (int blocks : {1, STEEP_DROP})
  {
    CAPTURE(blocks);
    ChunkMesh mesh = generateHeightfieldMesh(makeCell(step, [width, blocks](int x, int) { return x >= 16 ? 40 + blocks * width : 40; }), step, glm::ivec2(0));
    std::vector<Quad> inner;

    for (const Quad &wall : walls(mesh))
    {
      if (wall.minCorner().x != 16 || wall.maxCorner().x != 16)
        continue;

      inner.push_back(wall);
      CHECK(wall.first().direction == 1);
      CHECK(wall.minCorner().y == 0);
      CHECK(wall.maxCorner().y == HEIGHTFIELD_COLUMNS);
      CHECK(wall.top() - wall.bottom() == static_cast<float>(width));
      CHECK(wall.first().texture == (blocks == 1 ? GRASS_SIDE : STONE_SIDE));
      CHECK(wall.first().band == (blocks == 1 ? DIRT_BAND : 0u));

      for (const Decoded &corner : wall.corners)
        CHECK(corner.ao == (corner.height == 40.0f ? 1u : ChunkVertex::AO_OPEN));
    }

    REQUIRE(inner.size() == static_cast<size_t>(blocks));
    std::sort(inner.begin(), inner.end(), [](const Quad &a, const Quad &b)
              { return a.bottom() < b.bottom(); });
    CHECK(inner.front().bottom() == 40.0f);
    CHECK(inner.back().top() == 40.0f + blocks * width);

    for (size_t i = 1; i < inner.size(); ++i)
      CHECK(inner[i].bottom() == inner[i - 1].top());
  }
}

TEST_CASE("steep heightfield columns and columns above the rock line are bare stone")
{
  const int step = 8;
  const int width = heightfieldColumnWidth(step);
  ChunkMesh steep = generateHeightfieldMesh(makeCell(step, [width](int x, int) { return 40 + x * STEEP_DROP * width; }), step, glm::ivec2(0));

  for (const Quad &quad : quads(steep, ChunkVertex::HEIGHTFIELD_FACE))
  {
    CHECK(quad.first().band == 0);
    CHECK(quad.first().texture == (quad.first().direction == 2 ? BLOCK_FACE_TEXTURES[BLOCK_STONE].top : STONE_SIDE));
  }

  const int high = quantizeColumnTop(ROCK_LINE + width, width);
  ChunkMesh peak = generateHeightfieldMesh(makeCell(step, [high](int, int) { return high; }), step, glm::ivec2(0));

  for (const Quad &quad : quads(peak, ChunkVertex::HEIGHTFIELD_FACE))
    CHECK(quad.first().texture == (quad.first().direction == 2 ? BLOCK_FACE_TEXTURES[BLOCK_STONE].top : STONE_SIDE));

  const int gentle = quantizeColumnTop(ROCK_LINE - 2 * width, width);
  HeightfieldCell grassy = makeCell(step, [gentle, width](int x, int) { return gentle - (x & 1) * width; });

  CHECK_FALSE(isRockyHeightfieldColumn(grassy, 4, 4));
  CHECK(isRockyHeightfieldColumn(makeCell(step, [high](int, int) { return high; }), 4, 4));
}

TEST_CASE("heightfield and tree triangles face along their normals")
{
  ChunkGenerator generator(11);

  for (int step : {8, 32})
  {
    CAPTURE(step);
    const glm::ivec2 cell{-3, 4};
    ChunkMesh mesh = generateHeightfieldMesh(generator.getHeightfieldCell(cell.x, cell.y, step), step, cell * (CHUNK_SIZE * step));
    size_t checked = 0;

    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
      const Decoded v0 = decode(mesh.vertices[mesh.indices[i]]);
      const Decoded v1 = decode(mesh.vertices[mesh.indices[i + 1]]);
      const Decoded v2 = decode(mesh.vertices[mesh.indices[i + 2]]);
      const glm::vec3 geometric = glm::cross(blockPosition(v1) - blockPosition(v0), blockPosition(v2) - blockPosition(v0));

      CAPTURE(i);
      CHECK(glm::dot(geometric, NORMALS[v0.direction]) > 0.0f);
      ++checked;
    }

    CHECK(checked == mesh.indices.size() / 3);
  }
}

TEST_CASE("face index groups hold only quads facing that direction")
{
  ChunkGenerator generator(13);
  const int step = 8;
  ChunkMesh mesh = generateHeightfieldMesh(generator.getHeightfieldCell(2, -1, step), step, glm::ivec2(2, -1) * (CHUNK_SIZE * step));
  uint32_t offset = 0;
  uint32_t total = 0;

  for (uint32_t face = 0; face < CHUNK_FACE_COUNT; ++face)
  {
    for (uint32_t i = offset; i < offset + mesh.faceIndexCounts[face]; ++i)
      CHECK(decode(mesh.vertices[mesh.indices[i]]).direction == face);

    offset += mesh.faceIndexCounts[face];
    total += mesh.faceIndexCounts[face];
  }

  CHECK(total + mesh.waterIndexCount + mesh.iceIndexCount == mesh.indices.size());
  CHECK(mesh.faceIndexCounts[3] == 0);
}

TEST_CASE("heightfield column tops are the full-resolution height quantized to the column width")
{
  ChunkGenerator generator(3);

  for (int step : {8, 16, 32})
  {
    CAPTURE(step);
    const int cellX = -2;
    const int cellZ = 5;
    const int width = heightfieldColumnWidth(step);
    HeightfieldCell cell = generator.getHeightfieldCell(cellX, cellZ, step);

    CHECK(cell.columnWidth == width);

    for (int i = -1; i <= HEIGHTFIELD_COLUMNS; i += 3)
    {
      const int x = cellX * CHUNK_SIZE * step + i * width + HEIGHTFIELD_SAMPLE_OFFSET;
      const int z = cellZ * CHUNK_SIZE * step + (HEIGHTFIELD_COLUMNS - 1 - i) * width + HEIGHTFIELD_SAMPLE_OFFSET;
      CAPTURE(i);
      CHECK(cell.top(i, HEIGHTFIELD_COLUMNS - 1 - i) == quantizeSurfaceTop(generator.getWorldHeight(x, z), width));
      CHECK(cell.top(i, HEIGHTFIELD_COLUMNS - 1 - i) % width == 0);
    }
  }
}

TEST_CASE("coarse voxel heightmaps use the full-resolution height at each coarse column")
{
  ChunkGenerator generator(9);

  for (int step : {2, 4})
  {
    CAPTURE(step);
    Heightmap heightmap = generator.getCoarseHeightmap(3, -4, step);

    for (int i = -1; i <= CHUNK_SIZE; i += 3)
    {
      const int x = 3 * CHUNK_SIZE * step + step / 2 + i * step;
      const int z = -4 * CHUNK_SIZE * step + step / 2 + (CHUNK_SIZE - 1 - i) * step;
      CAPTURE(i);
      CHECK((heightmap.at(i, CHUNK_SIZE - 1 - i) + 1) * step == quantizeSurfaceTop(generator.getWorldHeight(x, z), step));
    }
  }
}

TEST_CASE("LOD 3 heightfield columns have exactly the LOD 2 coarse voxel heights and materials")
{
  ChunkGenerator generator(21);
  const int lod3 = 1 << LOD_HEIGHTFIELD_MIN_LEVEL;
  const int lod2 = lod3 / 2;
  const glm::ivec2 cell{1, -3};
  HeightfieldCell heightfield = generator.getHeightfieldCell(cell.x, cell.y, lod3);

  for (int childX = 0; childX < 2; ++childX)
  {
    for (int childZ = 0; childZ < 2; ++childZ)
    {
      Heightmap heightmap = generator.getCoarseHeightmap(cell.x * 2 + childX, cell.y * 2 + childZ, lod2);

      for (int x = -1; x <= CHUNK_SIZE; ++x)
      {
        for (int z = -1; z <= CHUNK_SIZE; ++z)
        {
          const int columnX = childX * CHUNK_SIZE + x;
          const int columnZ = childZ * CHUNK_SIZE + z;

          if (columnX < -1 || columnX > HEIGHTFIELD_COLUMNS || columnZ < -1 || columnZ > HEIGHTFIELD_COLUMNS)
            continue;

          CAPTURE(columnX);
          CAPTURE(columnZ);
          REQUIRE(heightfield.top(columnX, columnZ) == (heightmap.at(x, z) + 1) * lod2);

          if (x < 0 || x >= CHUNK_SIZE || z < 0 || z >= CHUNK_SIZE || columnX < 0 || columnX >= HEIGHTFIELD_COLUMNS || columnZ < 0 || columnZ >= HEIGHTFIELD_COLUMNS)
            continue;

          Chunk chunk = generator.generateChunk(cell.x * 2 + childX, floorDiv(heightmap.at(x, z), CHUNK_SIZE), cell.y * 2 + childZ, heightmap, lod2);
          const BlockType voxelTop = static_cast<BlockType>(chunk.getVoxel(x, floorMod(heightmap.at(x, z), CHUNK_SIZE), z).type);

          CHECK((voxelTop == BLOCK_STONE) == isRockyHeightfieldColumn(heightfield, columnX, columnZ));
        }
      }
    }
  }
}

TEST_CASE("neighbouring heightfield cells agree on their shared margin columns")
{
  ChunkGenerator generator(7);
  const int step = 16;

  HeightfieldCell west = generator.getHeightfieldCell(2, 3, step);
  HeightfieldCell east = generator.getHeightfieldCell(3, 3, step);
  HeightfieldCell north = generator.getHeightfieldCell(2, 4, step);

  for (int i = 0; i < HEIGHTFIELD_COLUMNS; ++i)
  {
    CAPTURE(i);
    CHECK(west.top(HEIGHTFIELD_COLUMNS, i) == east.top(0, i));
    CHECK(west.top(HEIGHTFIELD_COLUMNS - 1, i) == east.top(-1, i));
    CHECK(west.top(i, HEIGHTFIELD_COLUMNS) == north.top(i, 0));
  }
}

TEST_CASE("steps across a heightfield cell border are closed by the skirts")
{
  ChunkGenerator generator(7);
  const int step = 8;
  const int width = heightfieldColumnWidth(step);

  HeightfieldCell westCell = generator.getHeightfieldCell(2, 3, step);
  HeightfieldCell eastCell = generator.getHeightfieldCell(3, 3, step);
  const std::vector<Quad> westWalls = walls(generateHeightfieldMesh(westCell, step, glm::ivec2(2, 3) * (CHUNK_SIZE * step)));
  const std::vector<Quad> eastWalls = walls(generateHeightfieldMesh(eastCell, step, glm::ivec2(3, 3) * (CHUNK_SIZE * step)));

  for (int i = 0; i < HEIGHTFIELD_COLUMNS; ++i)
  {
    const float westTop = static_cast<float>(westCell.top(HEIGHTFIELD_COLUMNS - 1, i));
    const float eastTop = static_cast<float>(eastCell.top(0, i));
    CAPTURE(i);

    CHECK(coveredBottom(westWalls, HEIGHTFIELD_COLUMNS, i, westTop) <= std::min(eastTop, westTop - 2.0f * width));
    CHECK(coveredBottom(eastWalls, 0, i, eastTop) <= std::min(westTop, eastTop - 2.0f * width));
  }
}

TEST_CASE("heightfield culling bounds contain every vertex, trees included")
{
  ChunkGenerator generator(5);

  for (int step : {8, 16, 32})
  {
    CAPTURE(step);
    ChunkMesh mesh = generateHeightfieldMesh(generator.getHeightfieldCell(1, -2, step), step, glm::ivec2(1, -2) * (CHUNK_SIZE * step));

    for (const ChunkVertex &vertex : mesh.vertices)
    {
      const Decoded decoded = decode(vertex);

      CHECK(decoded.height * VOXEL_SIZE >= mesh.minY);
      CHECK(decoded.height * VOXEL_SIZE <= mesh.maxY);
      CHECK(decoded.x * decoded.width <= CHUNK_SIZE * step);
      CHECK(decoded.z * decoded.width <= CHUNK_SIZE * step);
    }
  }
}

TEST_CASE("heightfield cell trees are exactly the voxel trees whose trunks stand in the cell")
{
  ChunkGenerator generator(18);

  for (int step : {8, 32})
  {
    CAPTURE(step);
    const glm::ivec2 cell{-1, 2};
    const int chunks = step;
    const int size = CHUNK_SIZE * step;
    HeightfieldCell heightfield = generator.getHeightfieldCell(cell.x, cell.y, step);

    std::set<std::tuple<int, int, int>> expected;

    for (int chunkX = 0; chunkX < chunks; ++chunkX)
    {
      for (int chunkZ = 0; chunkZ < chunks; ++chunkZ)
      {
        const glm::ivec2 chunk = cell * chunks + glm::ivec2(chunkX, chunkZ);

        for (const Tree &tree : generator.getTrees(chunk.x, chunk.y))
        {
          if (floorDiv(tree.x, CHUNK_SIZE) == chunk.x && floorDiv(tree.z, CHUNK_SIZE) == chunk.y)
            expected.insert({tree.x, tree.y, tree.z});
        }
      }
    }

    std::set<std::tuple<int, int, int>> actual;

    for (const Tree &tree : heightfield.trees)
    {
      CHECK(tree.x >= cell.x * size);
      CHECK(tree.x < (cell.x + 1) * size);
      CHECK(tree.z >= cell.y * size);
      CHECK(tree.z < (cell.y + 1) * size);
      actual.insert({tree.x, tree.y, tree.z});
    }

    CHECK(actual.size() == heightfield.trees.size());
    CHECK(actual == expected);
    CHECK_FALSE(actual.empty());
  }
}

TEST_CASE("LOD 3 trees are a leaf box and a trunk standing on the displayed ground")
{
  const int step = 8;
  const int ground = 44;
  const Tree tree = makeTree(50, 41, 70);
  ChunkMesh mesh = generateHeightfieldMesh(makeCell(step, [ground](int, int) { return ground; }, {tree}), step, glm::ivec2(0));
  const int lift = ground - tree.y;

  const std::vector<Quad> boxes = quads(mesh, ChunkVertex::BOX_FACE);
  REQUIRE(boxes.size() == 9);

  int leafQuads = 0;
  int trunkQuads = 0;

  for (const Quad &quad : boxes)
  {
    if (quad.first().texture == BLOCK_FACE_TEXTURES[BLOCK_OAK_LEAVES].side)
    {
      ++leafQuads;
      CHECK(glm::all(glm::greaterThanEqual(quad.minCorner(), glm::ivec2(tree.x - TREE_CANOPY_RADIUS, tree.z - TREE_CANOPY_RADIUS))));
      CHECK(glm::all(glm::lessThanEqual(quad.maxCorner(), glm::ivec2(tree.x + TREE_CANOPY_RADIUS + 1, tree.z + TREE_CANOPY_RADIUS + 1))));
      CHECK(quad.top() == static_cast<float>(tree.top() + 1 + lift));

      if (quad.first().direction == 2)
      {
        CHECK(quad.minCorner() == glm::ivec2(tree.x - TREE_CANOPY_RADIUS, tree.z - TREE_CANOPY_RADIUS));
        CHECK(quad.maxCorner() == glm::ivec2(tree.x + TREE_CANOPY_RADIUS + 1, tree.z + TREE_CANOPY_RADIUS + 1));
      }
      else
      {
        CHECK(quad.bottom() == static_cast<float>(tree.trunkTop() - TREE_CANOPY_RADIUS + lift));
      }
    }
    else
    {
      ++trunkQuads;
      CHECK(quad.first().texture == BLOCK_FACE_TEXTURES[BLOCK_OAK_LOG].side);
      CHECK(quad.first().direction != 2);
      CHECK(glm::all(glm::greaterThanEqual(quad.minCorner(), glm::ivec2(tree.x, tree.z))));
      CHECK(glm::all(glm::lessThanEqual(quad.maxCorner(), glm::ivec2(tree.x + 1, tree.z + 1))));
      CHECK(quad.maxCorner() - quad.minCorner() != glm::ivec2(0));
      CHECK(quad.bottom() == static_cast<float>(ground));
      CHECK(quad.top() == static_cast<float>(tree.trunkTop() - TREE_CANOPY_RADIUS + lift));
    }
  }

  CHECK(leafQuads == 5);
  CHECK(trunkQuads == 4);
  CHECK(mesh.maxY == (tree.top() + 1 + lift) * VOXEL_SIZE);
}

TEST_CASE("cacti are one trunk box without a canopy at LOD 3 and 4 and are left out further out")
{
  const int ground = 44;
  const Tree cactus{.x = 50, .y = 41, .z = 70, .trunkHeight = 4, .canopyRadiusSquared = 1, .seed = 1, .type = TREE_CACTUS, .canopyRadius = 0};

  for (int step : {8, 16})
  {
    CAPTURE(step);
    ChunkMesh mesh = generateHeightfieldMesh(makeCell(step, [ground](int, int) { return ground; }, {cactus}), step, glm::ivec2(0));
    const std::vector<Quad> boxes = quads(mesh, ChunkVertex::BOX_FACE);
    const int lift = ground - cactus.y;

    REQUIRE(boxes.size() == 5);

    for (const Quad &quad : boxes)
    {
      CHECK(glm::all(glm::greaterThanEqual(quad.minCorner(), glm::ivec2(cactus.x, cactus.z))));
      CHECK(glm::all(glm::lessThanEqual(quad.maxCorner(), glm::ivec2(cactus.x + 1, cactus.z + 1))));

      if (quad.first().direction == 2)
      {
        CHECK(quad.first().texture == BLOCK_FACE_TEXTURES[BLOCK_CACTUS].top);
        CHECK(quad.top() == static_cast<float>(cactus.trunkTop() + 1 + lift));
      }
      else
      {
        CHECK(quad.first().texture == BLOCK_FACE_TEXTURES[BLOCK_CACTUS].side);
        CHECK(quad.bottom() == static_cast<float>(ground));
        CHECK(quad.top() == static_cast<float>(cactus.trunkTop() + 1 + lift));
      }
    }
  }

  ChunkMesh far = generateHeightfieldMesh(makeCell(32, [ground](int, int) { return ground; }, {cactus}), 32, glm::ivec2(0));

  CHECK(boxQuadCount(far) == 0);
}

TEST_CASE("far trees merge into one leaf box per tree-cell cluster without trunks")
{
  for (int step : {16, 32})
  {
    CAPTURE(step);
    const int clusterSize = treeClusterCells(step) * TREE_CELL_SIZE;
    const Tree a = makeTree(clusterSize * 3 + 2, 31, clusterSize * 2 + 2);
    const Tree b = makeTree(clusterSize * 3 + clusterSize - 3, 31, clusterSize * 2 + clusterSize - 3, 6);
    const Tree c = makeTree(clusterSize * 5 + 2, 31, clusterSize * 2 + 2);
    ChunkMesh mesh = generateHeightfieldMesh(makeCell(step, [](int, int) { return 32; }, {a, b, c}), step, glm::ivec2(0));

    const std::vector<Quad> boxes = quads(mesh, ChunkVertex::BOX_FACE);
    REQUIRE(boxes.size() == 10);

    for (const Quad &quad : boxes)
      CHECK(quad.first().texture == BLOCK_FACE_TEXTURES[BLOCK_OAK_LEAVES].side);

    bool foundMerged = false;

    for (const Quad &quad : boxes)
    {
      if (quad.first().direction != 2 || quad.minCorner().x != a.x - TREE_CANOPY_RADIUS)
        continue;

      foundMerged = true;
      CHECK(quad.maxCorner() == glm::ivec2(b.x + TREE_CANOPY_RADIUS + 1, b.z + TREE_CANOPY_RADIUS + 1));
      CHECK(quad.top() == static_cast<float>(b.top() + 2));
    }

    CHECK(foundMerged);
  }

  CHECK(treeClusterCells(1 << LOD_HEIGHTFIELD_MIN_LEVEL) == 1);
}

TEST_CASE("tree boxes are clamped to their heightfield cell")
{
  const int step = 8;
  const int size = CHUNK_SIZE * step;
  ChunkMesh mesh = generateHeightfieldMesh(makeCell(step, [](int, int) { return 30; }, {makeTree(0, 31, size - 1)}), step, glm::ivec2(0));

  for (const Quad &quad : quads(mesh, ChunkVertex::BOX_FACE))
  {
    CHECK(quad.minCorner().x >= 0);
    CHECK(quad.maxCorner().y <= size);
  }

  CHECK(boxQuadCount(mesh) == 9);
}

TEST_CASE("generated heightfield cells carry no impostors and no forest lift")
{
  ChunkGenerator generator(42);
  const int step = 8;
  const glm::ivec2 cell{-1, 2};
  HeightfieldCell heightfield = generator.getHeightfieldCell(cell.x, cell.y, step);
  ChunkMesh mesh = generateHeightfieldMesh(heightfield, step, cell * (CHUNK_SIZE * step));

  REQUIRE_FALSE(heightfield.trees.empty());
  CHECK(boxQuadCount(mesh) > 0);

  for (const ChunkVertex &vertex : mesh.vertices)
  {
    const Decoded decoded = decode(vertex);

    if (decoded.face == ChunkVertex::HEIGHTFIELD_FACE)
    {
      CHECK(decoded.texture != BLOCK_FACE_TEXTURES[BLOCK_OAK_LEAVES].side);
      CHECK(static_cast<int>(decoded.height) % decoded.width == 0);
    }
    else
    {
      CHECK(decoded.face == ChunkVertex::BOX_FACE);
    }
  }

  for (const Quad &quad : quads(mesh, ChunkVertex::HEIGHTFIELD_FACE))
  {
    if (quad.first().direction != 2 || quad.first().texture == BLOCK_TEXTURE_WATER_STILL)
      continue;

    const glm::ivec2 low = quad.minCorner();
    CHECK(quad.top() == static_cast<float>(heightfield.top(low.x, low.y)));
  }
}

TEST_CASE("the worst-case heightfield meshes fit 16-bit indices")
{
  for (int level = LOD_HEIGHTFIELD_MIN_LEVEL; level <= LOD_MAX_LEVEL; ++level)
  {
    const int step = 1 << level;
    const int size = CHUNK_SIZE * step;
    const int width = heightfieldColumnWidth(step);
    std::vector<Tree> trees;

    for (int x = 1; x < size; x += TREE_CELL_SIZE)
    {
      for (int z = 1; z < size; z += TREE_CELL_SIZE)
        trees.push_back(makeTree(x, 31 + (x + z) % 7, z, 4 + (x % 3)));
    }

    CAPTURE(level);
    ChunkMesh mesh = generateHeightfieldMesh(makeCell(step, [width](int x, int z) { return 32 + ((x + z) & 1) * 3 * width + ((x * 7 + z * 13) % 5) * width; }, std::move(trees)), step, glm::ivec2(0));
    CHECK(mesh.vertices.size() <= MAX_CHUNK_MESH_VERTICES);
  }
}
