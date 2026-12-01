#include <core/heightfield_mesh.hpp>
#include <core/chunk_mesh.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <core/voxel.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <map>
#include <optional>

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

  constexpr uint32_t AO_OPEN = ChunkVertex::AO_OPEN;
  constexpr uint32_t TREE_GROUND_AO = 1;
  constexpr uint32_t TREE_CANOPY_SHADE_AO = 1;
  constexpr uint32_t LEAF_UNDERSIDE_AO = 2;
  constexpr int CACTUS_MAX_CLUSTER_CELLS = 2;

  enum class QuadKind
  {
    Solid,
    Water,
    Ice,
  };

  using CornerAo = std::array<uint32_t, 4>;

  constexpr CornerAo OPEN_AO = {AO_OPEN, AO_OPEN, AO_OPEN, AO_OPEN};

  struct WallPiece
  {
    int bottom = 0;
    int top = 0;
    uint32_t direction = 0;
    uint32_t texture = 0;
    uint32_t band = 0;
    CornerAo ao = OPEN_AO;

    bool operator==(const WallPiece &other) const = default;
  };

  constexpr int WALL_LAYERS = 4;

  using PieceLine = std::array<WallPiece, HEIGHTFIELD_COLUMNS>;
  using PieceLines = std::array<PieceLine, WALL_LAYERS>;

  bool uniformAlong(const CornerAo &ao)
  {
    return ao[0] == ao[1] && ao[2] == ao[3];
  }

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
    std::vector<uint32_t> waterIndices;
    std::vector<uint32_t> iceIndices;
    float minHeight = 0.0f;
    float maxHeight = 0.0f;
    bool hasHeight = false;

  public:
    void quad(uint32_t direction, const std::array<ChunkVertex, 4> &corners, const std::array<glm::vec3, 3> &positions, const std::array<float, 4> &heights, QuadKind kind = QuadKind::Solid)
    {
      const uint32_t base = static_cast<uint32_t>(vertices.size());
      const glm::vec3 winding = glm::cross(positions[2] - positions[0], positions[1] - positions[0]);
      std::vector<uint32_t> &bucket = kind == QuadKind::Water ? waterIndices : kind == QuadKind::Ice ? iceIndices
                                                                                            : indices[direction];
      const bool flip = flipsQuadDiagonal(
          ChunkVertex::ao(corners[0].textureId),
          ChunkVertex::ao(corners[1].textureId),
          ChunkVertex::ao(corners[2].textureId),
          ChunkVertex::ao(corners[3].textureId));

      vertices.insert(vertices.end(), corners.begin(), corners.end());

      if (glm::dot(winding, DIRECTION_NORMALS[direction]) > 0.0f)
      {
        if (flip)
          bucket.insert(bucket.end(), {base + 0, base + 2, base + 3, base + 0, base + 3, base + 1});
        else
          bucket.insert(bucket.end(), {base + 0, base + 2, base + 1, base + 1, base + 2, base + 3});
      }
      else
      {
        if (flip)
          bucket.insert(bucket.end(), {base + 0, base + 1, base + 3, base + 0, base + 3, base + 2});
        else
          bucket.insert(bucket.end(), {base + 0, base + 1, base + 2, base + 1, base + 3, base + 2});
      }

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

      mesh.waterIndexCount = static_cast<uint32_t>(waterIndices.size());
      mesh.indices.insert(mesh.indices.end(), waterIndices.begin(), waterIndices.end());

      mesh.iceIndexCount = static_cast<uint32_t>(iceIndices.size());
      mesh.indices.insert(mesh.indices.end(), iceIndices.begin(), iceIndices.end());

      mesh.minY = minHeight * VOXEL_SIZE;
      mesh.maxY = maxHeight * VOXEL_SIZE;

      return mesh;
    }
  };

  void pushTreeBox(MeshBuilder &builder, const TreeBox &box, uint32_t texture, bool withTop, uint32_t bottomAo, uint32_t topAo, std::optional<uint32_t> topTexture = std::nullopt)
  {
    auto vertex = [](uint32_t tex, int x, int z, uint32_t direction, int height, uint32_t ao)
    {
      return ChunkVertex{ChunkVertex::packBox(static_cast<uint32_t>(x), static_cast<uint32_t>(z), direction), ChunkVertex::withAo(ChunkVertex::packTexture(tex, ChunkVertex::packHeight(static_cast<float>(height))), ao)};
    };

    auto side = [&](uint32_t direction, glm::ivec2 a, glm::ivec2 b)
    {
      builder.quad(
          direction,
          {vertex(texture, a.x, a.y, direction, box.bottom, bottomAo), vertex(texture, b.x, b.y, direction, box.bottom, bottomAo), vertex(texture, a.x, a.y, direction, box.top, topAo), vertex(texture, b.x, b.y, direction, box.top, topAo)},
          {glm::vec3(a.x, box.bottom, a.y), glm::vec3(b.x, box.bottom, b.y), glm::vec3(a.x, box.top, a.y)},
          {static_cast<float>(box.bottom), static_cast<float>(box.bottom), static_cast<float>(box.top), static_cast<float>(box.top)});
    };

    if (withTop)
    {
      const uint32_t top = topTexture.value_or(texture);

      builder.quad(
          POS_Y,
          {vertex(top, box.minX, box.minZ, POS_Y, box.top, AO_OPEN), vertex(top, box.maxX, box.minZ, POS_Y, box.top, AO_OPEN), vertex(top, box.minX, box.maxZ, POS_Y, box.top, AO_OPEN), vertex(top, box.maxX, box.maxZ, POS_Y, box.top, AO_OPEN)},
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

uint32_t heightfieldTopAoKey(const HeightfieldCell &cell, int columnX, int columnZ)
{
  const int height = cell.top(columnX, columnZ);
  uint32_t key = 0;

  for (int sx = 0; sx < 2; ++sx)
  {
    for (int sz = 0; sz < 2; ++sz)
    {
      const int dx = sx ? 1 : -1;
      const int dz = sz ? 1 : -1;
      const uint32_t ao = voxelAo(cell.top(columnX + dx, columnZ) > height, cell.top(columnX, columnZ + dz) > height, cell.top(columnX + dx, columnZ + dz) > height);

      key |= packAoKeyCorner(ao, sx != 0, sz != 0);
    }
  }

  return key;
}

uint32_t heightfieldWallAo(const HeightfieldCell &cell, glm::ivec2 front, glm::ivec2 lateral, int y, bool bottomVertex)
{
  const int width = cell.columnWidth;
  const int frontTop = cell.top(front.x, front.y);
  const int lateralTop = cell.top(lateral.x, lateral.y);

  if (bottomVertex)
    return voxelAo(frontTop > y - width, lateralTop > y, lateralTop > y - width);

  return voxelAo(frontTop > y, lateralTop > y - width, lateralTop > y);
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

  auto surfaceBlock = [&](int x, int z)
  {
    if (cell.isCap(x, z))
      return BLOCK_SNOW_CAP;

    if (rocky[x * N + z])
      return BLOCK_STONE;

    if (cell.isDesert(x, z) || isSandColumnTop(cell.top(x, z)))
      return BLOCK_SAND;

    return cell.isSnow(x, z) ? BLOCK_SNOW : BLOCK_GRASS;
  };

  MeshBuilder builder;

  auto vertex = [widthShift](glm::ivec2 corner, uint32_t direction, uint32_t texture, uint32_t band, int height, uint32_t ao)
  {
    return ChunkVertex{
        ChunkVertex::packHeightfield(static_cast<uint32_t>(corner.x), static_cast<uint32_t>(corner.y), direction, band, widthShift),
        ChunkVertex::withAo(ChunkVertex::packTexture(texture, ChunkVertex::packHeight(static_cast<float>(height))), ao),
    };
  };

  std::array<uint32_t, N * N> topAo{};

  for (int x = 0; x < N; ++x)
  {
    for (int z = 0; z < N; ++z)
      topAo[x * N + z] = heightfieldTopAoKey(cell, x, z);
  }

  std::array<bool, N * N> merged{};

  auto topTexture = [&](int x, int z)
  {
    return static_cast<uint32_t>(BLOCK_FACE_TEXTURES[surfaceBlock(x, z)].top);
  };

  auto sameTop = [&](int x, int z, int height, uint32_t texture, uint32_t key)
  {
    return !merged[x * N + z] && cell.top(x, z) == height && topTexture(x, z) == texture && topAo[x * N + z] == key;
  };

  for (int x = 0; x < N; ++x)
  {
    for (int z = 0; z < N; ++z)
    {
      if (merged[x * N + z])
        continue;

      const int height = cell.top(x, z);
      const uint32_t texture = topTexture(x, z);
      const uint32_t key = topAo[x * N + z];
      const bool alongZ = aoKeyCorner(key, false, false) == aoKeyCorner(key, false, true) && aoKeyCorner(key, true, false) == aoKeyCorner(key, true, true);
      const bool alongX = aoKeyCorner(key, false, false) == aoKeyCorner(key, true, false) && aoKeyCorner(key, false, true) == aoKeyCorner(key, true, true);
      int endZ = z + 1;

      while (alongZ && endZ < N && sameTop(x, endZ, height, texture, key))
        ++endZ;

      int endX = x + 1;

      while (alongX && endX < N)
      {
        bool rowMatches = true;

        for (int k = z; k < endZ && rowMatches; ++k)
          rowMatches = sameTop(endX, k, height, texture, key);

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
          {vertex({x, z}, POS_Y, texture, 0, height, aoKeyCorner(key, false, false)),
           vertex({endX, z}, POS_Y, texture, 0, height, aoKeyCorner(key, true, false)),
           vertex({x, endZ}, POS_Y, texture, 0, height, aoKeyCorner(key, false, true)),
           vertex({endX, endZ}, POS_Y, texture, 0, height, aoKeyCorner(key, true, true))},
          {glm::vec3(x, h, z), glm::vec3(endX, h, z), glm::vec3(x, h, endZ)},
          {h, h, h, h});
    }
  }

  std::array<bool, N * N> waterMerged{};
  const float waterHeight = static_cast<float>(WATER_LEVEL);

  auto emitWaterTops = [&](QuadKind kind)
  {
    const bool ice = kind == QuadKind::Ice;
    const uint32_t texture = BLOCK_FACE_TEXTURES[ice ? BLOCK_ICE : BLOCK_WATER].top;

    auto isFlatColumn = [&](int x, int z)
    {
      return !waterMerged[x * N + z] && cell.top(x, z) < WATER_LEVEL && cell.isIce(x, z) == ice;
    };

    for (int x = 0; x < N; ++x)
    {
      for (int z = 0; z < N; ++z)
      {
        if (!isFlatColumn(x, z))
          continue;

        int endZ = z + 1;

        while (endZ < N && isFlatColumn(x, endZ))
          ++endZ;

        int endX = x + 1;

        while (endX < N)
        {
          bool rowMatches = true;

          for (int k = z; k < endZ && rowMatches; ++k)
            rowMatches = isFlatColumn(endX, k);

          if (!rowMatches)
            break;

          ++endX;
        }

        for (int i = x; i < endX; ++i)
        {
          for (int k = z; k < endZ; ++k)
            waterMerged[i * N + k] = true;
        }

        builder.quad(
            POS_Y,
            {vertex({x, z}, POS_Y, texture, 0, WATER_LEVEL, AO_OPEN),
             vertex({endX, z}, POS_Y, texture, 0, WATER_LEVEL, AO_OPEN),
             vertex({x, endZ}, POS_Y, texture, 0, WATER_LEVEL, AO_OPEN),
             vertex({endX, endZ}, POS_Y, texture, 0, WATER_LEVEL, AO_OPEN)},
            {glm::vec3(x, waterHeight, z), glm::vec3(endX, waterHeight, z), glm::vec3(x, waterHeight, endZ)},
            {waterHeight, waterHeight, waterHeight, waterHeight},
            kind);
      }
    }
  };

  emitWaterTops(QuadKind::Water);
  emitWaterTops(QuadKind::Ice);

  const uint32_t stoneTexture = BLOCK_FACE_TEXTURES[BLOCK_STONE].side;

  auto wallBand = [](BlockType block)
  {
    const BlockFaceTextures &faces = BLOCK_FACE_TEXTURES[block];

    return faces.side != faces.sideBelow ? faces.sideBelow + 1u : 0u;
  };

  PieceLines lines;

  auto wallPieces = [&](int i, int high, int low, BlockType highBlock, uint32_t direction, glm::ivec2 front, glm::ivec2 along, bool open)
  {
    for (PieceLine &line : lines)
      line[i] = {};

    if (high <= low)
      return;

    const int topBottom = std::max(low, high - width);
    const int bottomTop = std::min(low + width, topBottom);

    auto piece = [&](int layer, int bottom, int top, uint32_t texture, uint32_t band)
    {
      if (top <= bottom)
        return;

      const CornerAo ao = open ? OPEN_AO
                               : CornerAo{
                                     heightfieldWallAo(cell, front, front - along, bottom, true),
                                     heightfieldWallAo(cell, front, front + along, bottom, true),
                                     heightfieldWallAo(cell, front, front - along, top, false),
                                     heightfieldWallAo(cell, front, front + along, top, false),
                                 };

      lines[layer][i] = {bottom, top, direction, texture, band, ao};
    };

    piece(0, topBottom, high, BLOCK_FACE_TEXTURES[highBlock].side, wallBand(highBlock));
    piece(1, bottomTop, topBottom, stoneTexture, 0);
    piece(2, low, bottomTop, stoneTexture, 0);
  };

  auto pushLine = [&](const PieceLine &line, glm::ivec2 start, glm::ivec2 along)
  {
    int i = 0;

    while (i < N)
    {
      const WallPiece &piece = line[i];
      int end = i + 1;

      while (uniformAlong(piece.ao) && end < N && line[end] == piece)
        ++end;

      if (piece.top > piece.bottom)
      {
        const glm::ivec2 a = start + along * i;
        const glm::ivec2 b = start + along * end;
        const float bottom = static_cast<float>(piece.bottom);
        const float top = static_cast<float>(piece.top);

        builder.quad(
            piece.direction,
            {vertex(a, piece.direction, piece.texture, piece.band, piece.bottom, piece.ao[0]),
             vertex(b, piece.direction, piece.texture, piece.band, piece.bottom, piece.ao[1]),
             vertex(a, piece.direction, piece.texture, piece.band, piece.top, piece.ao[2]),
             vertex(b, piece.direction, piece.texture, piece.band, piece.top, piece.ao[3])},
            {glm::vec3(a.x * width, bottom, a.y * width), glm::vec3(b.x * width, bottom, b.y * width), glm::vec3(a.x * width, top, a.y * width)},
            {bottom, bottom, top, top});
      }

      i = end;
    }
  };

  auto pushLines = [&](glm::ivec2 start, glm::ivec2 along)
  {
    for (const PieceLine &line : lines)
      pushLine(line, start, along);
  };

  auto stepPieces = [&](glm::ivec2 first, glm::ivec2 second, uint32_t towardSecond, uint32_t towardFirst, glm::ivec2 along, int i)
  {
    const int firstTop = cell.top(first.x, first.y);
    const int secondTop = cell.top(second.x, second.y);

    if (firstTop > secondTop)
      wallPieces(i, firstTop, secondTop, surfaceBlock(first.x, first.y), towardSecond, second, along, false);
    else
      wallPieces(i, secondTop, firstTop, surfaceBlock(second.x, second.y), towardFirst, first, along, false);
  };

  for (int x = 1; x < N; ++x)
  {
    for (int z = 0; z < N; ++z)
      stepPieces({x - 1, z}, {x, z}, POS_X, NEG_X, {0, 1}, z);

    pushLines({x, 0}, {0, 1});
  }

  for (int z = 1; z < N; ++z)
  {
    for (int x = 0; x < N; ++x)
      stepPieces({x, z - 1}, {x, z}, POS_Z, NEG_Z, {1, 0}, x);

    pushLines({0, z}, {1, 0});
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
      const glm::ivec2 outside = inside + outsideOffset;
      const int high = cell.top(inside.x, inside.y);
      const int visibleBottom = std::clamp(cell.top(outside.x, outside.y), bottom, high);
      const BlockType insideBlock = surfaceBlock(inside.x, inside.y);

      if (visibleBottom >= high)
      {
        wallPieces(i, high, bottom, insideBlock, direction, outside, along, true);
        continue;
      }

      wallPieces(i, high, visibleBottom, insideBlock, direction, outside, along, false);

      if (visibleBottom > bottom)
        lines[WALL_LAYERS - 1][i] = {bottom, visibleBottom, direction, stoneTexture, 0, OPEN_AO};
    }

    pushLines(start, along);
  };

  skirt({0, 0}, {-1, 0}, {0, 1}, {0, 0}, NEG_X);
  skirt({N - 1, 0}, {1, 0}, {0, 1}, {N, 0}, POS_X);
  skirt({0, 0}, {0, -1}, {1, 0}, {0, 0}, NEG_Z);
  skirt({0, N - 1}, {0, 1}, {1, 0}, {0, N}, POS_Z);

  const int size = CHUNK_SIZE * step;
  const int clusterCells = treeClusterCells(step);
  std::map<std::pair<int, int>, TreeBox> clusters;
  std::map<std::pair<int, int>, std::map<uint32_t, int>> clusterVotes;

  for (const Tree &tree : cell.trees)
  {
    const int localX = tree.x - origin.x;
    const int localZ = tree.z - origin.y;

    assert(localX >= 0 && localX < size && localZ >= 0 && localZ < size);

    if (clusterCells > 1 && tree.type == TREE_JUNGLE_BUSH)
      continue;

    const int trunkWidth = tree.trunkWidth();
    const int lift = cell.top(localX / width, localZ / width) - tree.y;
    const int canopyBottom = std::max(tree.trunkTop() - tree.canopyHeight(), tree.y) + lift;
    const uint32_t leafTexture = BLOCK_FACE_TEXTURES[tree.shape().leaves].side;
    const uint32_t trunkTexture = BLOCK_FACE_TEXTURES[tree.shape().log].side;

    if (tree.shape().leaves == BLOCK_AIR)
    {
      if (clusterCells > CACTUS_MAX_CLUSTER_CELLS)
        continue;

      TreeBox body{localX, localZ, localX + trunkWidth, localZ + trunkWidth, tree.y + lift, tree.top() + 1 + lift};

      if (clampBox(body, size))
        pushTreeBox(builder, body, trunkTexture, true, TREE_GROUND_AO, AO_OPEN, static_cast<uint32_t>(BLOCK_FACE_TEXTURES[tree.shape().log].top));

      continue;
    }

    if (tree.type == TREE_SPRUCE && clusterCells == 1)
    {
      const int leafBottom = tree.leafBottom() + lift;
      const int tip = tree.top() + 1 + lift;
      const int middle = leafBottom + (tip - leafBottom) / 2;
      const int upperRadius = (tree.canopyRadius + 1) / 2;
      TreeBox lower{localX - tree.canopyRadius, localZ - tree.canopyRadius, localX + tree.canopyRadius + trunkWidth, localZ + tree.canopyRadius + trunkWidth, leafBottom, middle};
      TreeBox upper{localX - upperRadius, localZ - upperRadius, localX + upperRadius + trunkWidth, localZ + upperRadius + trunkWidth, middle, tip};
      TreeBox trunk{localX, localZ, localX + trunkWidth, localZ + trunkWidth, tree.y + lift, leafBottom};

      if (clampBox(lower, size))
        pushTreeBox(builder, lower, leafTexture, true, LEAF_UNDERSIDE_AO, AO_OPEN);
      if (clampBox(upper, size))
        pushTreeBox(builder, upper, leafTexture, true, TREE_CANOPY_SHADE_AO, AO_OPEN);
      if (clampBox(trunk, size))
        pushTreeBox(builder, trunk, trunkTexture, false, TREE_GROUND_AO, TREE_CANOPY_SHADE_AO);

      continue;
    }

    const TreeBox canopy{
        .minX = localX - tree.canopyRadius,
        .minZ = localZ - tree.canopyRadius,
        .maxX = localX + tree.canopyRadius + trunkWidth,
        .maxZ = localZ + tree.canopyRadius + trunkWidth,
        .bottom = canopyBottom,
        .top = tree.top() + 1 + lift,
    };

    if (clusterCells == 1)
    {
      TreeBox leaves = canopy;
      TreeBox trunk{localX, localZ, localX + trunkWidth, localZ + trunkWidth, tree.y + lift, canopyBottom};

      if (clampBox(leaves, size))
        pushTreeBox(builder, leaves, leafTexture, true, LEAF_UNDERSIDE_AO, AO_OPEN);
      if (clampBox(trunk, size))
        pushTreeBox(builder, trunk, trunkTexture, false, TREE_GROUND_AO, TREE_CANOPY_SHADE_AO);

      continue;
    }

    TreeBox standing = canopy;

    standing.bottom = tree.y + lift;

    if (tree.type == TREE_JUNGLE_GIANT)
    {
      if (clampBox(standing, size))
        pushTreeBox(builder, standing, leafTexture, true, TREE_GROUND_AO, AO_OPEN);

      continue;
    }

    const std::pair<int, int> key{floorDiv(floorDiv(tree.x, TREE_CELL_SIZE), clusterCells), floorDiv(floorDiv(tree.z, TREE_CELL_SIZE), clusterCells)};
    auto [it, inserted] = clusters.try_emplace(key, standing);

    ++clusterVotes[key][leafTexture];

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
    const auto &votes = clusterVotes[key];
    const auto winner = std::max_element(votes.begin(), votes.end(), [](const auto &a, const auto &b) { return a.second < b.second; });

    if (clampBox(box, size))
      pushTreeBox(builder, box, winner->first, true, TREE_GROUND_AO, AO_OPEN);
  }

  ChunkMesh mesh = builder.finish();

  assert(mesh.vertices.size() <= MAX_CHUNK_MESH_VERTICES);

  return mesh;
}
