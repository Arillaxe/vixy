#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <core/voxel.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <map>

namespace
{
  constexpr uint32_t POS_X = 0;
  constexpr uint32_t NEG_X = 1;
  constexpr uint32_t POS_Y = 2;
  constexpr uint32_t POS_Z = 4;
  constexpr uint32_t NEG_Z = 5;
  constexpr uint32_t DIRECTION_COUNT = 6;

  constexpr std::array<glm::vec3, DIRECTION_COUNT> DIRECTION_NORMALS = {{
      {1.0f, 0.0f, 0.0f},
      {-1.0f, 0.0f, 0.0f},
      {0.0f, 1.0f, 0.0f},
      {0.0f, -1.0f, 0.0f},
      {0.0f, 0.0f, 1.0f},
      {0.0f, 0.0f, -1.0f},
  }};

  struct WallPiece
  {
    int bottom = 0;
    int top = 0;
    uint32_t direction = 0;
    uint32_t texture = 0;
    uint32_t band = 0;

    bool operator==(const WallPiece &other) const = default;
  };

  using PieceLine = std::array<WallPiece, HEIGHTFIELD_COLUMNS>;

  struct TreeBox
  {
    int minX;
    int minZ;
    int maxX;
    int maxZ;
    int bottom;
    int top;
  };

  class MeshBuilder
  {
  private:
    std::vector<ChunkVertex> vertices;
    std::array<std::vector<uint32_t>, DIRECTION_COUNT> indices;
    float minHeight = 0.0f;
    float maxHeight = 0.0f;
    bool hasHeight = false;

  public:
    void quad(uint32_t direction, const std::array<ChunkVertex, 4> &corners, const std::array<glm::vec3, 3> &positions, const std::array<float, 4> &heights)
    {
      const uint32_t base = static_cast<uint32_t>(vertices.size());
      const glm::vec3 winding = glm::cross(positions[2] - positions[0], positions[1] - positions[0]);
      std::vector<uint32_t> &bucket = indices[direction];

      vertices.insert(vertices.end(), corners.begin(), corners.end());

      if (glm::dot(winding, DIRECTION_NORMALS[direction]) > 0.0f)
        bucket.insert(bucket.end(), {base + 0, base + 2, base + 1, base + 1, base + 2, base + 3});
      else
        bucket.insert(bucket.end(), {base + 0, base + 1, base + 2, base + 1, base + 3, base + 2});

      for (float height : heights)
      {
        minHeight = hasHeight ? std::min(minHeight, height) : height;
        maxHeight = hasHeight ? std::max(maxHeight, height) : height;
        hasHeight = true;
      }
    }

    ChunkMesh finish()
    {
      ChunkMesh mesh{};

      mesh.vertices = std::move(vertices);

      for (uint32_t direction = 0; direction < DIRECTION_COUNT; ++direction)
      {
        mesh.faceIndexCounts[direction] = static_cast<uint32_t>(indices[direction].size());
        mesh.indices.insert(mesh.indices.end(), indices[direction].begin(), indices[direction].end());
      }

      mesh.minY = minHeight * VOXEL_SIZE;
      mesh.maxY = maxHeight * VOXEL_SIZE;

      return mesh;
    }
  };

  void pushTreeBox(MeshBuilder &builder, const TreeBox &box, uint32_t texture, bool withTop)
  {
    auto vertex = [texture](int x, int z, uint32_t direction, int height)
    {
      return ChunkVertex{ChunkVertex::packBox(static_cast<uint32_t>(x), static_cast<uint32_t>(z), direction), ChunkVertex::packTexture(texture, ChunkVertex::packHeight(static_cast<float>(height)))};
    };

    auto side = [&](uint32_t direction, glm::ivec2 a, glm::ivec2 b)
    {
      builder.quad(
          direction,
          {vertex(a.x, a.y, direction, box.bottom), vertex(b.x, b.y, direction, box.bottom), vertex(a.x, a.y, direction, box.top), vertex(b.x, b.y, direction, box.top)},
          {glm::vec3(a.x, box.bottom, a.y), glm::vec3(b.x, box.bottom, b.y), glm::vec3(a.x, box.top, a.y)},
          {static_cast<float>(box.bottom), static_cast<float>(box.bottom), static_cast<float>(box.top), static_cast<float>(box.top)});
    };

    if (withTop)
    {
      builder.quad(
          POS_Y,
          {vertex(box.minX, box.minZ, POS_Y, box.top), vertex(box.maxX, box.minZ, POS_Y, box.top), vertex(box.minX, box.maxZ, POS_Y, box.top), vertex(box.maxX, box.maxZ, POS_Y, box.top)},
          {glm::vec3(box.minX, box.top, box.minZ), glm::vec3(box.maxX, box.top, box.minZ), glm::vec3(box.minX, box.top, box.maxZ)},
          {static_cast<float>(box.top), static_cast<float>(box.top), static_cast<float>(box.top), static_cast<float>(box.top)});
    }

    side(POS_X, {box.maxX, box.minZ}, {box.maxX, box.maxZ});
    side(NEG_X, {box.minX, box.minZ}, {box.minX, box.maxZ});
    side(POS_Z, {box.minX, box.maxZ}, {box.maxX, box.maxZ});
    side(NEG_Z, {box.minX, box.minZ}, {box.maxX, box.minZ});
  }

  bool clampBox(TreeBox &box, int size)
  {
    box.minX = std::clamp(box.minX, 0, size);
    box.maxX = std::clamp(box.maxX, 0, size);
    box.minZ = std::clamp(box.minZ, 0, size);
    box.maxZ = std::clamp(box.maxZ, 0, size);

    return box.minX < box.maxX && box.minZ < box.maxZ && box.bottom < box.top;
  }
}

int treeClusterCells(int step)
{
  return std::max(1, step / TREE_BOX_BASE_STEP);
}

bool isRockyHeightfieldColumn(const HeightfieldCell &cell, int columnX, int columnZ)
{
  const int width = cell.columnWidth;
  const int height = cell.top(columnX, columnZ) / width - 1;
  const int drop = std::max({
      cell.top(columnX, columnZ) - cell.top(columnX - 1, columnZ),
      cell.top(columnX, columnZ) - cell.top(columnX + 1, columnZ),
      cell.top(columnX, columnZ) - cell.top(columnX, columnZ - 1),
      cell.top(columnX, columnZ) - cell.top(columnX, columnZ + 1),
  });

  return isRockyColumn(height, drop / width, width);
}

ChunkMesh generateHeightfieldMesh(const HeightfieldCell &cell, int step, glm::ivec2 origin)
{
  constexpr int N = HEIGHTFIELD_COLUMNS;

  const int width = cell.columnWidth;

  assert(width > 0 && std::has_single_bit(static_cast<unsigned>(width)));
  assert(width * N == CHUNK_SIZE * step);

  const uint32_t widthShift = static_cast<uint32_t>(std::countr_zero(static_cast<unsigned>(width)));

  std::array<bool, N * N> rocky;

  for (int x = 0; x < N; ++x)
  {
    for (int z = 0; z < N; ++z)
      rocky[x * N + z] = isRockyHeightfieldColumn(cell, x, z);
  }

  auto isRocky = [&rocky](int x, int z)
  {
    return rocky[x * N + z];
  };

  MeshBuilder builder;

  auto vertex = [widthShift](glm::ivec2 corner, uint32_t direction, uint32_t texture, uint32_t band, int height)
  {
    return ChunkVertex{
        ChunkVertex::packHeightfield(static_cast<uint32_t>(corner.x), static_cast<uint32_t>(corner.y), direction, band, widthShift),
        ChunkVertex::packTexture(texture, ChunkVertex::packHeight(static_cast<float>(height))),
    };
  };

  std::array<bool, N * N> merged{};

  auto topTexture = [&](int x, int z)
  {
    return static_cast<uint32_t>(BLOCK_FACE_TEXTURES[isRocky(x, z) ? BLOCK_STONE : BLOCK_GRASS].top);
  };

  auto sameTop = [&](int x, int z, int height, uint32_t texture)
  {
    return !merged[x * N + z] && cell.top(x, z) == height && topTexture(x, z) == texture;
  };

  for (int x = 0; x < N; ++x)
  {
    for (int z = 0; z < N; ++z)
    {
      if (merged[x * N + z])
        continue;

      const int height = cell.top(x, z);
      const uint32_t texture = topTexture(x, z);
      int endZ = z + 1;

      while (endZ < N && sameTop(x, endZ, height, texture))
        ++endZ;

      int endX = x + 1;

      while (endX < N)
      {
        bool rowMatches = true;

        for (int k = z; k < endZ && rowMatches; ++k)
          rowMatches = sameTop(endX, k, height, texture);

        if (!rowMatches)
          break;

        ++endX;
      }

      for (int i = x; i < endX; ++i)
      {
        for (int k = z; k < endZ; ++k)
          merged[i * N + k] = true;
      }

      const float h = static_cast<float>(height);

      builder.quad(
          POS_Y,
          {vertex({x, z}, POS_Y, texture, 0, height), vertex({endX, z}, POS_Y, texture, 0, height), vertex({x, endZ}, POS_Y, texture, 0, height), vertex({endX, endZ}, POS_Y, texture, 0, height)},
          {glm::vec3(x, h, z), glm::vec3(endX, h, z), glm::vec3(x, h, endZ)},
          {h, h, h, h});
    }
  }

  auto pieces = [&](int high, int low, bool highRocky, uint32_t direction, WallPiece &grass, WallPiece &stone)
  {
    grass = {};
    stone = {};

    if (high <= low)
      return;

    const uint32_t stoneTexture = BLOCK_FACE_TEXTURES[BLOCK_STONE].side;

    if (highRocky)
    {
      stone = {low, high, direction, stoneTexture, 0};
      return;
    }

    const int grassBottom = std::max(low, high - width);

    grass = {grassBottom, high, direction, BLOCK_FACE_TEXTURES[BLOCK_GRASS].side, BLOCK_FACE_TEXTURES[BLOCK_GRASS].sideBelow + 1u};

    if (grassBottom > low)
      stone = {low, grassBottom, direction, stoneTexture, 0};
  };

  auto pushLine = [&](const PieceLine &line, glm::ivec2 start, glm::ivec2 along)
  {
    int i = 0;

    while (i < N)
    {
      const WallPiece &piece = line[i];
      int end = i + 1;

      while (end < N && line[end] == piece)
        ++end;

      if (piece.top > piece.bottom)
      {
        const glm::ivec2 a = start + along * i;
        const glm::ivec2 b = start + along * end;
        const float bottom = static_cast<float>(piece.bottom);
        const float top = static_cast<float>(piece.top);

        builder.quad(
            piece.direction,
            {vertex(a, piece.direction, piece.texture, piece.band, piece.bottom), vertex(b, piece.direction, piece.texture, piece.band, piece.bottom), vertex(a, piece.direction, piece.texture, piece.band, piece.top), vertex(b, piece.direction, piece.texture, piece.band, piece.top)},
            {glm::vec3(a.x * width, bottom, a.y * width), glm::vec3(b.x * width, bottom, b.y * width), glm::vec3(a.x * width, top, a.y * width)},
            {bottom, bottom, top, top});
      }

      i = end;
    }
  };

  PieceLine grassLine;
  PieceLine stoneLine;

  auto stepPieces = [&](glm::ivec2 first, glm::ivec2 second, uint32_t towardSecond, uint32_t towardFirst, int i)
  {
    const int firstTop = cell.top(first.x, first.y);
    const int secondTop = cell.top(second.x, second.y);

    if (firstTop > secondTop)
      pieces(firstTop, secondTop, isRocky(first.x, first.y), towardSecond, grassLine[i], stoneLine[i]);
    else
      pieces(secondTop, firstTop, isRocky(second.x, second.y), towardFirst, grassLine[i], stoneLine[i]);
  };

  for (int x = 1; x < N; ++x)
  {
    for (int z = 0; z < N; ++z)
      stepPieces({x - 1, z}, {x, z}, POS_X, NEG_X, z);

    pushLine(grassLine, {x, 0}, {0, 1});
    pushLine(stoneLine, {x, 0}, {0, 1});
  }

  for (int z = 1; z < N; ++z)
  {
    for (int x = 0; x < N; ++x)
      stepPieces({x, z - 1}, {x, z}, POS_Z, NEG_Z, x);

    pushLine(grassLine, {0, z}, {1, 0});
    pushLine(stoneLine, {0, z}, {1, 0});
  }

  auto skirt = [&](glm::ivec2 firstInside, glm::ivec2 outsideOffset, glm::ivec2 along, glm::ivec2 start, uint32_t direction)
  {
    int bottom = cell.top(firstInside.x, firstInside.y);

    for (int i = 0; i < N; ++i)
    {
      const glm::ivec2 inside = firstInside + along * i;
      const glm::ivec2 outside = inside + outsideOffset;

      bottom = std::min({bottom, cell.top(inside.x, inside.y), cell.top(outside.x, outside.y)});
    }

    bottom -= HEIGHTFIELD_SKIRT_COLUMNS * width;

    for (int i = 0; i < N; ++i)
    {
      const glm::ivec2 inside = firstInside + along * i;

      pieces(cell.top(inside.x, inside.y), bottom, isRocky(inside.x, inside.y), direction, grassLine[i], stoneLine[i]);
    }

    pushLine(grassLine, start, along);
    pushLine(stoneLine, start, along);
  };

  skirt({0, 0}, {-1, 0}, {0, 1}, {0, 0}, NEG_X);
  skirt({N - 1, 0}, {1, 0}, {0, 1}, {N, 0}, POS_X);
  skirt({0, 0}, {0, -1}, {1, 0}, {0, 0}, NEG_Z);
  skirt({0, N - 1}, {0, 1}, {1, 0}, {0, N}, POS_Z);

  const int size = CHUNK_SIZE * step;
  const int clusterCells = treeClusterCells(step);
  const uint32_t leafTexture = BLOCK_FACE_TEXTURES[BLOCK_OAK_LEAVES].side;
  const uint32_t trunkTexture = BLOCK_FACE_TEXTURES[BLOCK_OAK_LOG].side;
  std::map<std::pair<int, int>, TreeBox> clusters;

  for (const Tree &tree : cell.trees)
  {
    const int localX = tree.x - origin.x;
    const int localZ = tree.z - origin.y;

    assert(localX >= 0 && localX < size && localZ >= 0 && localZ < size);

    const int lift = cell.top(localX / width, localZ / width) - tree.y;
    const int canopyBottom = tree.trunkTop() - TREE_CANOPY_RADIUS + lift;
    const TreeBox canopy{
        .minX = localX - TREE_CANOPY_RADIUS,
        .minZ = localZ - TREE_CANOPY_RADIUS,
        .maxX = localX + TREE_CANOPY_RADIUS + 1,
        .maxZ = localZ + TREE_CANOPY_RADIUS + 1,
        .bottom = canopyBottom,
        .top = tree.top() + 1 + lift,
    };

    if (clusterCells == 1)
    {
      TreeBox leaves = canopy;
      TreeBox trunk{localX, localZ, localX + 1, localZ + 1, tree.y + lift, canopyBottom};

      if (clampBox(leaves, size))
        pushTreeBox(builder, leaves, leafTexture, true);
      if (clampBox(trunk, size))
        pushTreeBox(builder, trunk, trunkTexture, false);

      continue;
    }

    const std::pair<int, int> key{floorDiv(floorDiv(tree.x, TREE_CELL_SIZE), clusterCells), floorDiv(floorDiv(tree.z, TREE_CELL_SIZE), clusterCells)};
    TreeBox standing = canopy;

    standing.bottom = tree.y + lift;

    auto [it, inserted] = clusters.try_emplace(key, standing);

    if (!inserted)
    {
      TreeBox &box = it->second;

      box.minX = std::min(box.minX, standing.minX);
      box.minZ = std::min(box.minZ, standing.minZ);
      box.maxX = std::max(box.maxX, standing.maxX);
      box.maxZ = std::max(box.maxZ, standing.maxZ);
      box.bottom = std::min(box.bottom, standing.bottom);
      box.top = std::max(box.top, standing.top);
    }
  }

  for (auto &[key, box] : clusters)
  {
    if (clampBox(box, size))
      pushTreeBox(builder, box, leafTexture, true);
  }

  ChunkMesh mesh = builder.finish();

  assert(mesh.vertices.size() <= MAX_CHUNK_MESH_VERTICES);

  return mesh;
}
