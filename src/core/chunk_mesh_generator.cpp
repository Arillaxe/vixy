#include <core/chunk_mesh_generator.hpp>
#include <bit>
#include <cassert>
#include <core/block.hpp>
#include <core/chunk_generator.hpp>

namespace
{
  constexpr int ROW_AXIS[3] = {1, 0, 0};
  constexpr int BIT_AXIS[3] = {2, 2, 1};

  glm::ivec3 faceVoxel(Axis axis, int slice, int row, int bit)
  {
    switch (axis)
    {
    case Axis::X:
      return {slice, row, bit};
    case Axis::Y:
      return {row, slice, bit};
    case Axis::Z:
    default:
      return {row, bit, slice};
    }
  }

  bool uniformAlongBit(uint32_t key)
  {
    return aoKeyCorner(key, false, false) == aoKeyCorner(key, false, true) && aoKeyCorner(key, true, false) == aoKeyCorner(key, true, true);
  }

  bool uniformAlongRow(uint32_t key)
  {
    return aoKeyCorner(key, false, false) == aoKeyCorner(key, true, false) && aoKeyCorner(key, false, true) == aoKeyCorner(key, true, true);
  }

  void setBorderFace(std::array<BorderFace, CHUNK_FACE_COUNT> &faces, int dx, int dy, int dz, int x, int y, int z)
  {
    if (dx != 0)
      faces[dx > 0 ? FACE_POS_X : FACE_NEG_X][y] |= static_cast<uint16_t>(1u << z);
    else if (dy != 0)
      faces[dy > 0 ? FACE_POS_Y : FACE_NEG_Y][x] |= static_cast<uint16_t>(1u << z);
    else
      faces[dz > 0 ? FACE_POS_Z : FACE_NEG_Z][x] |= static_cast<uint16_t>(1u << y);
  }

  std::array<glm::ivec3, 4> quadCorners(Axis axis, bool positive, int slice, int row, int bit, int width, int height)
  {
    switch (axis)
    {
    case Axis::X:
    {
      int x = positive ? slice + 1 : slice;
      return {{{x, row, bit}, {x, row, bit + height}, {x, row + width, bit}, {x, row + width, bit + height}}};
    }

    case Axis::Y:
    {
      int y = positive ? slice + 1 : slice;
      return {{{row, y, bit}, {row + width, y, bit}, {row, y, bit + height}, {row + width, y, bit + height}}};
    }

    case Axis::Z:
    default:
    {
      int z = positive ? slice + 1 : slice;
      return {{{row, bit, z}, {row, bit + height, z}, {row + width, bit, z}, {row + width, bit + height, z}}};
    }
    }
  }
}

glm::ivec2 terrainGradient(const Heightmap &heights, int cornerX, int cornerZ)
{
  const int h00 = heights.at(cornerX - 1, cornerZ - 1);
  const int h10 = heights.at(cornerX, cornerZ - 1);
  const int h01 = heights.at(cornerX - 1, cornerZ);
  const int h11 = heights.at(cornerX, cornerZ);

  return {h10 + h11 - h00 - h01, h01 + h11 - h00 - h10};
}

glm::vec3 smoothTerrainNormal(const Heightmap &heights, int cornerX, int cornerZ)
{
  const glm::vec2 gradient = glm::vec2(terrainGradient(heights, cornerX, cornerZ)) * 0.5f;

  return glm::normalize(glm::vec3(-gradient.x, 1.0f, -gradient.y));
}

ChunkMeshGenerator::ChunkMeshGenerator(World &w) : world(&w) {}

BinaryGrids ChunkMeshGenerator::getBinaryGrids(Chunk &chunk, uint32_t material)
{
  BinaryGrids grids{};

  for (int x = 0; x < CHUNK_SIZE; x++)
  {
    for (int y = 0; y < CHUNK_SIZE; y++)
    {
      for (int z = 0; z < CHUNK_SIZE; z++)
      {
        auto &voxel = chunk.getVoxel(x, y, z);

        if (material == BLOCK_AIR ? !isOpaqueBlock(voxel.type) : voxel.type != material)
          continue;

        grids.xy[x + 1][y + 1] |= (1u << (z + 1));
        grids.xz[x + 1][z + 1] |= (1u << (y + 1));
        grids.yz[y + 1][z + 1] |= (1u << (x + 1));
      }
    }
  }

  return grids;
}

BinaryGrids ChunkMeshGenerator::getFilledGrids(Chunk &chunk)
{
  BinaryGrids grids{};

  for (int x = 0; x < CHUNK_SIZE; x++)
  {
    for (int y = 0; y < CHUNK_SIZE; y++)
    {
      for (int z = 0; z < CHUNK_SIZE; z++)
      {
        if (chunk.getVoxel(x, y, z).type == BLOCK_AIR)
          continue;

        grids.xy[x + 1][y + 1] |= (1u << (z + 1));
        grids.xz[x + 1][z + 1] |= (1u << (y + 1));
        grids.yz[y + 1][z + 1] |= (1u << (x + 1));
      }
    }
  }

  return grids;
}

void ChunkMeshGenerator::buildOccluders(Chunk &chunk, const ChunkBorders &borders)
{
  occluders = borders.occluders;

  constexpr uint32_t interior = ((1u << CHUNK_SIZE) - 1) << 1;

  for (int x = 0; x < CHUNK_SIZE; x++)
  {
    for (int y = 0; y < CHUNK_SIZE; y++)
    {
      uint32_t &row = occluders[paddedIndex(x, y)];
      row &= ~interior;

      for (int z = 0; z < CHUNK_SIZE; z++)
      {
        if (isAoOccluderBlock(chunk.getVoxel(x, y, z).type))
          row |= 1u << (z + 1);
      }
    }
  }
}

uint32_t ChunkMeshGenerator::aoKey(Axis axis, bool positive, int slice, int row, int bit) const
{
  const int normalAxis = static_cast<int>(axis);
  const int rowAxis = ROW_AXIS[normalAxis];
  const int bitAxis = BIT_AXIS[normalAxis];

  glm::ivec3 front = faceVoxel(axis, slice, row, bit);
  front[normalAxis] += positive ? 1 : -1;

  auto occluded = [this](const glm::ivec3 &p)
  {
    return (occluders[paddedIndex(p.x, p.y)] >> (p.z + 1)) & 1u;
  };

  uint32_t key = 0;

  for (int rowSign = 0; rowSign < 2; rowSign++)
  {
    for (int bitSign = 0; bitSign < 2; bitSign++)
    {
      glm::ivec3 rowOffset(0);
      glm::ivec3 bitOffset(0);
      rowOffset[rowAxis] = rowSign ? 1 : -1;
      bitOffset[bitAxis] = bitSign ? 1 : -1;

      const uint32_t ao = voxelAo(occluded(front + rowOffset), occluded(front + bitOffset), occluded(front + rowOffset + bitOffset));
      key |= packAoKeyCorner(ao, rowSign != 0, bitSign != 0);
    }
  }

  return key;
}

void ChunkMeshGenerator::buildLiquidAbove(Chunk &chunk, const ChunkBorders &borders)
{
  lowerWater = borders.lowerWater;
  liquidAbove.fill(0);

  if (!lowerWater)
    return;

  auto isLiquid = [](uint32_t type)
  {
    return type == BLOCK_WATER || type == BLOCK_ICE;
  };

  for (int x = 0; x < CHUNK_SIZE; x++)
  {
    for (int y = 0; y < CHUNK_SIZE; y++)
    {
      uint16_t &row = liquidAbove[x * CHUNK_SIZE + y];

      for (int z = 0; z < CHUNK_SIZE; z++)
      {
        const bool covered = y + 1 < CHUNK_SIZE ? isLiquid(chunk.getVoxel(x, y + 1, z).type) : ((borders.liquidAbove[x] >> z) & 1u) != 0;

        if (covered)
          row |= static_cast<uint16_t>(1u << z);
      }
    }
  }
}

bool ChunkMeshGenerator::isLoweredWater(Axis axis, bool positive, int slice, int row, int bit) const
{
  if (!lowerWater)
    return false;

  if (axis == Axis::Y)
    return positive;

  const glm::ivec3 voxel = faceVoxel(axis, slice, row, bit);

  return ((liquidAbove[voxel.x * CHUNK_SIZE + voxel.y] >> voxel.z) & 1u) == 0;
}

uint32_t ChunkMeshGenerator::quadAoKey(bool openAo, uint32_t material, Axis axis, bool positive, int slice, int row, int bit) const
{
  if (!openAo)
    return aoKey(axis, positive, slice, row, bit);

  return material == BLOCK_WATER && isLoweredWater(axis, positive, slice, row, bit) ? OPEN_AO_KEY | LOWERED_WATER_KEY : OPEN_AO_KEY;
}

void ChunkMeshGenerator::applyBorders(BinaryGrids &grids, const std::array<BorderFace, CHUNK_FACE_COUNT> &faces)
{
  constexpr uint32_t high = 1u << (CHUNK_SIZE + 1);

  for (int i = 0; i < CHUNK_SIZE; i++)
  {
    for (int j = 0; j < CHUNK_SIZE; j++)
    {
      const uint32_t bit = 1u << j;

      if (faces[FACE_POS_X][i] & bit)
        grids.yz[i + 1][j + 1] |= high;
      if (faces[FACE_NEG_X][i] & bit)
        grids.yz[i + 1][j + 1] |= 1u;
      if (faces[FACE_POS_Y][i] & bit)
        grids.xz[i + 1][j + 1] |= high;
      if (faces[FACE_NEG_Y][i] & bit)
        grids.xz[i + 1][j + 1] |= 1u;
      if (faces[FACE_POS_Z][i] & bit)
        grids.xy[i + 1][j + 1] |= high;
      if (faces[FACE_NEG_Z][i] & bit)
        grids.xy[i + 1][j + 1] |= 1u;
    }
  }
}

ChunkBorders ChunkMeshGenerator::getWorldBorders(const Chunk &chunk)
{
  assert(world);
  ChunkBorders borders{};

  struct Neighbor
  {
    Chunk *chunk = nullptr;
    bool solid = false;
    bool unloaded = false;
  };

  std::array<Neighbor, 27> neighbors{};

  auto neighborIndex = [](int dx, int dy, int dz)
  {
    return (dx + 1) * 9 + (dy + 1) * 3 + (dz + 1);
  };

  for (int dx = -1; dx <= 1; dx++)
  {
    for (int dy = -1; dy <= 1; dy++)
    {
      for (int dz = -1; dz <= 1; dz++)
      {
        if (dx == 0 && dy == 0 && dz == 0)
          continue;

        const glm::ivec3 pos = chunk.pos + glm::ivec3(dx, dy, dz);
        Neighbor &neighbor = neighbors[neighborIndex(dx, dy, dz)];

        neighbor.chunk = world->getChunk(pos.x, pos.y, pos.z);
        neighbor.solid = !neighbor.chunk && world->isImplicitSolid(pos.x, pos.y, pos.z);
        neighbor.unloaded = !world->hasColumn(pos.x, pos.z);
      }
    }
  }

  auto chunkOffset = [](int v)
  {
    return v < 0 ? -1 : v >= CHUNK_SIZE ? 1
                                         : 0;
  };

  for (int x = -1; x <= CHUNK_SIZE; x++)
  {
    for (int y = -1; y <= CHUNK_SIZE; y++)
    {
      for (int z = -1; z <= CHUNK_SIZE; z++)
      {
        const int dx = chunkOffset(x);
        const int dy = chunkOffset(y);
        const int dz = chunkOffset(z);

        if (dx == 0 && dy == 0 && dz == 0)
        {
          z = CHUNK_SIZE - 1;
          continue;
        }

        const Neighbor &neighbor = neighbors[neighborIndex(dx, dy, dz)];
        uint32_t type = BLOCK_AIR;

        if (neighbor.chunk)
          type = neighbor.chunk->getVoxel(x - dx * CHUNK_SIZE, y - dy * CHUNK_SIZE, z - dz * CHUNK_SIZE).type;
        else if (neighbor.solid)
          type = BLOCK_DIRT;

        const bool faceNeighbor = std::abs(dx) + std::abs(dy) + std::abs(dz) == 1;

        if (faceNeighbor && (type != BLOCK_AIR || neighbor.unloaded))
          setBorderFace(borders.filled, dx, dy, dz, x, y, z);

        if (type == BLOCK_AIR)
          continue;

        if (isAoOccluderBlock(type))
          borders.setOccluder(x, y, z);

        if (faceNeighbor && isOpaqueBlock(type))
          setBorderFace(borders.faces, dx, dy, dz, x, y, z);

        if (faceNeighbor && type == BLOCK_ICE)
          setBorderFace(borders.ice, dx, dy, dz, x, y, z);

        if (dy == 1 && faceNeighbor && (type == BLOCK_WATER || type == BLOCK_ICE))
          borders.liquidAbove[x] |= static_cast<uint16_t>(1u << z);
      }
    }
  }

  return borders;
}

BinaryGrid ChunkMeshGenerator::getAxisFaces(BinaryGrid &material, BinaryGrid &solid, bool positive)
{
  BinaryGrid axisFaces{};

  for (int i = 0; i < CHUNK_SIZE; i++)
  {
    for (int j = 0; j < CHUNK_SIZE; j++)
    {
      uint32_t row = material[i + 1][j + 1];
      uint32_t occupancy = solid[i + 1][j + 1];
      uint32_t shifted = positive ? occupancy >> 1 : occupancy << 1;
      axisFaces[i + 1][j + 1] = row & ~(shifted);
    }
  }

  return axisFaces;
}

BinaryGrid ChunkMeshGenerator::swizzleFaces(BinaryGrid &axisFaces)
{
  BinaryGrid swizzledFaces{};

  for (int i = 0; i < CHUNK_SIZE; i++)
  {
    for (int j = 0; j < CHUNK_SIZE; j++)
    {
      uint32_t row = axisFaces[i + 1][j + 1];

      while (row)
      {
        uint32_t k = std::countr_zero(row);
        swizzledFaces[i + 1][k] |= (1u << j);
        row &= row - 1;
      }
    }
  }

  return swizzledFaces;
}

void ChunkMeshGenerator::emitQuad(
    Axis axis,
    AxisDirection axisDirection,
    int slice,
    int row,
    int bit,
    int width,
    int height,
    std::vector<ChunkVertex> &vertices,
    std::vector<uint32_t> &indices,
    uint32_t material,
    uint32_t aoKey,
    const Heightmap *smoothHeights)
{
  const bool positive = axisDirection == AxisDirection::Positive;
  const auto [v0, v1, v2, v3] = quadCorners(axis, positive, slice, row, bit, width, height);
  const bool swapped = axis == Axis::Y;
  const std::array<uint32_t, 4> ao = {
      aoKeyCorner(aoKey, false, false),
      swapped ? aoKeyCorner(aoKey, true, false) : aoKeyCorner(aoKey, false, true),
      swapped ? aoKeyCorner(aoKey, false, true) : aoKeyCorner(aoKey, true, false),
      aoKeyCorner(aoKey, true, true),
  };

  uint32_t face = static_cast<uint32_t>(axis) * 2 + (positive ? 0 : 1);

  assert(material < BLOCK_TYPE_COUNT);
  const BlockFaceTextures &faces = BLOCK_FACE_TEXTURES[material];
  uint32_t textureId = axis != Axis::Y ? faces.side
                       : positive      ? faces.top
                                       : faces.bottom;

  if (axis != Axis::Y && faces.sideBelow != faces.side)
    textureId = ChunkVertex::packTexture(textureId, faces.sideBelow + 1);

  uint32_t baseVertex = static_cast<uint32_t>(vertices.size());

  const bool lowered = (aoKey & LOWERED_WATER_KEY) != 0;
  const int topY = std::max({v0.y, v1.y, v2.y, v3.y});

  auto pushVertex = [&](const glm::ivec3 &p, uint32_t vertexAo)
  {
    assert(glm::all(glm::greaterThanEqual(p, glm::ivec3(0))) && glm::all(glm::lessThanEqual(p, glm::ivec3(CHUNK_SIZE))));
    uint32_t data = ChunkVertex::pack(p.x, p.y, p.z, face);

    if (lowered && p.y == topY)
      data = ChunkVertex::withLoweredWater(data);

    if (smoothHeights)
      data |= ChunkVertex::packNormal(smoothTerrainNormal(*smoothHeights, p.x, p.z));

    vertices.push_back({
        data,
        ChunkVertex::withAo(textureId, vertexAo),
    });
  };

  pushVertex(v0, ao[0]);
  pushVertex(v1, ao[1]);
  pushVertex(v2, ao[2]);
  pushVertex(v3, ao[3]);

  const bool flip = flipsQuadDiagonal(ao[0], ao[1], ao[2], ao[3]);

  if (positive)
  {
    if (flip)
      indices.insert(indices.end(), {baseVertex + 0, baseVertex + 2, baseVertex + 3,
                                     baseVertex + 0, baseVertex + 3, baseVertex + 1});
    else
      indices.insert(indices.end(), {baseVertex + 0, baseVertex + 2, baseVertex + 1,
                                     baseVertex + 1, baseVertex + 2, baseVertex + 3});
  }
  else
  {
    if (flip)
      indices.insert(indices.end(), {baseVertex + 0, baseVertex + 1, baseVertex + 3,
                                     baseVertex + 0, baseVertex + 3, baseVertex + 2});
    else
      indices.insert(indices.end(), {baseVertex + 0, baseVertex + 1, baseVertex + 2,
                                     baseVertex + 1, baseVertex + 3, baseVertex + 2});
  }
}

void ChunkMeshGenerator::emitSmoothFaces(
    BinaryGrid &swizzledFaces,
    Axis axis,
    AxisDirection axisDirection,
    std::vector<ChunkVertex> &vertices,
    std::vector<uint32_t> &indices,
    uint32_t material,
    const Heightmap &heights,
    int chunkBottom)
{
  const bool positive = axisDirection == AxisDirection::Positive;

  if (axis == Axis::Y && !positive)
    return;

  for (int i = 0; i < CHUNK_SIZE; i++)
  {
    for (int j = 0; j < CHUNK_SIZE; j++)
    {
      uint32_t &row = swizzledFaces[i + 1][j + 1];
      uint32_t remaining = row;

      while (remaining)
      {
        const int bit = std::countr_zero(remaining);
        remaining &= remaining - 1;

        const auto corners = quadCorners(axis, positive, j, i, bit, 1, 1);
        bool smooth = false;

        if (axis == Axis::Y)
        {
          for (const glm::ivec3 &corner : corners)
            smooth = smooth || terrainGradient(heights, corner.x, corner.z) != glm::ivec2(0);
        }
        else
        {
          const glm::ivec3 voxel = axis == Axis::X ? glm::ivec3(j, i, bit) : glm::ivec3(i, bit, j);
          const glm::ivec3 offset = axis == Axis::X ? glm::ivec3(positive ? 1 : -1, 0, 0) : glm::ivec3(0, 0, positive ? 1 : -1);
          const glm::ivec3 neighbour = voxel + offset;

          smooth = chunkBottom + voxel.y > heights.at(neighbour.x, neighbour.z);
        }

        if (!smooth)
          continue;

        emitQuad(axis, axisDirection, j, i, bit, 1, 1, vertices, indices, material, aoKey(axis, positive, j, i, bit), &heights);
        row &= ~(1u << bit);
      }
    }
  }
}

void ChunkMeshGenerator::greedyMeshFaces(
    BinaryGrid &swizzledFaces,
    Axis axis,
    AxisDirection axisDirection,
    std::vector<ChunkVertex> &vertices,
    std::vector<uint32_t> &indices,
    uint32_t material,
    bool openAo)
{
  const bool positive = axisDirection == AxisDirection::Positive;

  for (int i = 0; i < CHUNK_SIZE; i++)
  {
    for (int j = 0; j < CHUNK_SIZE; j++)
    {
      uint32_t &row = swizzledFaces[i + 1][j + 1];

      while (row > 0)
      {
        const int offset = std::countr_zero(row);
        const uint32_t key = quadAoKey(openAo, material, axis, positive, j, i, offset);
        int height = 1;

        if (uniformAlongBit(key))
        {
          while (offset + height < CHUNK_SIZE && ((row >> (offset + height)) & 1u) && quadAoKey(openAo, material, axis, positive, j, i, offset + height) == key)
            height++;
        }

        const uint32_t mask = ((1u << height) - 1) << offset;
        uint32_t width = 1;

        if (uniformAlongRow(key))
        {
          for (int k = i + 1; k < CHUNK_SIZE; k++)
          {
            if ((swizzledFaces[k + 1][j + 1] & mask) != mask)
              break;

            bool sameAo = true;

            for (int b = offset; b < offset + height && sameAo; b++)
              sameAo = quadAoKey(openAo, material, axis, positive, j, k, b) == key;

            if (!sameAo)
              break;

            width++;
            swizzledFaces[k + 1][j + 1] &= ~mask;
          }
        }

        emitQuad(axis, axisDirection, j, i, offset, static_cast<int>(width), height, vertices, indices, material, key);

        row &= ~mask;
      }
    }
  }
}

ChunkMesh ChunkMeshGenerator::getChunkMesh(Chunk &chunk)
{
  return getChunkMesh(chunk, getWorldBorders(chunk));
}

ChunkMesh ChunkMeshGenerator::getChunkMesh(Chunk &chunk, const ChunkBorders &borders, const Heightmap *smoothHeights)
{
  ChunkMesh mesh{};

  BinaryGrids solid = getBinaryGrids(chunk, BLOCK_AIR);
  applyBorders(solid, borders.faces);
  buildOccluders(chunk, borders);

  std::array<BinaryGrids, BLOCK_TYPE_COUNT> occupancy{};

  for (uint32_t material = BLOCK_AIR + 1; material < BLOCK_TYPE_COUNT; material++)
    occupancy[material] = getBinaryGrids(chunk, material);

  constexpr std::array<std::pair<Axis, AxisDirection>, CHUNK_FACE_COUNT> faceOrder = {{
      {Axis::X, AxisDirection::Positive},
      {Axis::X, AxisDirection::Negative},
      {Axis::Y, AxisDirection::Positive},
      {Axis::Y, AxisDirection::Negative},
      {Axis::Z, AxisDirection::Positive},
      {Axis::Z, AxisDirection::Negative},
  }};

  for (uint32_t face = 0; face < CHUNK_FACE_COUNT; face++)
  {
    const auto [axis, axisDirection] = faceOrder[face];
    const size_t firstIndex = mesh.indices.size();

    BinaryGrid BinaryGrids::*plane = (axis == Axis::X)   ? &BinaryGrids::yz
                                     : (axis == Axis::Y) ? &BinaryGrids::xz
                                                         : &BinaryGrids::xy;

    for (uint32_t material = BLOCK_AIR + 1; material < BLOCK_TYPE_COUNT; material++)
    {
      if (material == BLOCK_WATER || material == BLOCK_ICE)
        continue;

      BinaryGrid axisFaces = getAxisFaces(occupancy[material].*plane, solid.*plane, axisDirection == AxisDirection::Positive);
      BinaryGrid axisFacesSwizzled = swizzleFaces(axisFaces);

      if (smoothHeights && isTerrainBlock(material))
        emitSmoothFaces(axisFacesSwizzled, axis, axisDirection, mesh.vertices, mesh.indices, material, *smoothHeights, chunk.pos.y * CHUNK_SIZE);

      greedyMeshFaces(axisFacesSwizzled, axis, axisDirection, mesh.vertices, mesh.indices, material);
    }

    mesh.faceIndexCounts[face] = static_cast<uint32_t>(mesh.indices.size() - firstIndex);
  }

  buildLiquidAbove(chunk, borders);

  const size_t firstWaterIndex = mesh.indices.size();
  BinaryGrids filled = getFilledGrids(chunk);
  applyBorders(filled, borders.filled);

  for (uint32_t face = 0; face < CHUNK_FACE_COUNT; face++)
  {
    const auto [axis, axisDirection] = faceOrder[face];

    BinaryGrid BinaryGrids::*plane = (axis == Axis::X)   ? &BinaryGrids::yz
                                     : (axis == Axis::Y) ? &BinaryGrids::xz
                                                         : &BinaryGrids::xy;

    BinaryGrid axisFaces = getAxisFaces(occupancy[BLOCK_WATER].*plane, filled.*plane, axisDirection == AxisDirection::Positive);
    BinaryGrid axisFacesSwizzled = swizzleFaces(axisFaces);

    greedyMeshFaces(axisFacesSwizzled, axis, axisDirection, mesh.vertices, mesh.indices, BLOCK_WATER, true);
  }

  mesh.waterIndexCount = static_cast<uint32_t>(mesh.indices.size() - firstWaterIndex);

  const size_t firstIceIndex = mesh.indices.size();
  BinaryGrids iceCull = solid;

  for (int i = 0; i < PADDED_CHUNK_SIZE; i++)
  {
    for (int j = 0; j < PADDED_CHUNK_SIZE; j++)
    {
      iceCull.xy[i][j] |= occupancy[BLOCK_ICE].xy[i][j];
      iceCull.xz[i][j] |= occupancy[BLOCK_ICE].xz[i][j];
      iceCull.yz[i][j] |= occupancy[BLOCK_ICE].yz[i][j];
    }
  }

  applyBorders(iceCull, borders.ice);

  for (uint32_t face = 0; face < CHUNK_FACE_COUNT; face++)
  {
    const auto [axis, axisDirection] = faceOrder[face];

    BinaryGrid BinaryGrids::*plane = (axis == Axis::X)   ? &BinaryGrids::yz
                                     : (axis == Axis::Y) ? &BinaryGrids::xz
                                                         : &BinaryGrids::xy;

    BinaryGrid axisFaces = getAxisFaces(occupancy[BLOCK_ICE].*plane, iceCull.*plane, axisDirection == AxisDirection::Positive);
    BinaryGrid axisFacesSwizzled = swizzleFaces(axisFaces);

    greedyMeshFaces(axisFacesSwizzled, axis, axisDirection, mesh.vertices, mesh.indices, BLOCK_ICE, true);
  }

  mesh.iceIndexCount = static_cast<uint32_t>(mesh.indices.size() - firstIceIndex);

  return mesh;
}
