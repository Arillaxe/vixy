#include <core/chunk_mesh_generator.hpp>
#include <bit>
#include <cassert>
#include <core/block.hpp>
#include <core/chunk_generator.hpp>

namespace
{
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

void ChunkMeshGenerator::applyBorders(BinaryGrids &grids, const ChunkBorders &borders)
{
  constexpr uint32_t high = 1u << (CHUNK_SIZE + 1);

  for (int i = 0; i < CHUNK_SIZE; i++)
  {
    for (int j = 0; j < CHUNK_SIZE; j++)
    {
      const uint32_t bit = 1u << j;

      if (borders.faces[FACE_POS_X][i] & bit)
        grids.yz[i + 1][j + 1] |= high;
      if (borders.faces[FACE_NEG_X][i] & bit)
        grids.yz[i + 1][j + 1] |= 1u;
      if (borders.faces[FACE_POS_Y][i] & bit)
        grids.xz[i + 1][j + 1] |= high;
      if (borders.faces[FACE_NEG_Y][i] & bit)
        grids.xz[i + 1][j + 1] |= 1u;
      if (borders.faces[FACE_POS_Z][i] & bit)
        grids.xy[i + 1][j + 1] |= high;
      if (borders.faces[FACE_NEG_Z][i] & bit)
        grids.xy[i + 1][j + 1] |= 1u;
    }
  }
}

ChunkBorders ChunkMeshGenerator::getWorldBorders(const Chunk &chunk)
{
  assert(world);
  ChunkBorders borders{};

  constexpr uint16_t fullRow = 0xffff;
  const glm::ivec3 &pos = chunk.pos;

  auto fillFace = [&](uint32_t face, glm::ivec3 offset, auto &&voxelAt)
  {
    const glm::ivec3 neighborPos = pos + offset;

    if (Chunk *neighbor = world->getChunk(neighborPos.x, neighborPos.y, neighborPos.z))
    {
      for (int i = 0; i < CHUNK_SIZE; i++)
      {
        for (int j = 0; j < CHUNK_SIZE; j++)
        {
          if (isOpaqueBlock(voxelAt(*neighbor, i, j).type))
            borders.faces[face][i] |= static_cast<uint16_t>(1u << j);
        }
      }
    }
    else if (world->isImplicitSolid(neighborPos.x, neighborPos.y, neighborPos.z))
    {
      borders.faces[face].fill(fullRow);
    }
  };

  constexpr int last = CHUNK_SIZE - 1;

  fillFace(FACE_POS_X, {1, 0, 0}, [](Chunk &c, int y, int z) -> Voxel & { return c.getVoxel(0, y, z); });
  fillFace(FACE_NEG_X, {-1, 0, 0}, [](Chunk &c, int y, int z) -> Voxel & { return c.getVoxel(last, y, z); });
  fillFace(FACE_POS_Y, {0, 1, 0}, [](Chunk &c, int x, int z) -> Voxel & { return c.getVoxel(x, 0, z); });
  fillFace(FACE_NEG_Y, {0, -1, 0}, [](Chunk &c, int x, int z) -> Voxel & { return c.getVoxel(x, last, z); });
  fillFace(FACE_POS_Z, {0, 0, 1}, [](Chunk &c, int x, int y) -> Voxel & { return c.getVoxel(x, y, 0); });
  fillFace(FACE_NEG_Z, {0, 0, -1}, [](Chunk &c, int x, int y) -> Voxel & { return c.getVoxel(x, y, last); });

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
    const Heightmap *smoothHeights)
{
  const bool positive = axisDirection == AxisDirection::Positive;
  const auto [v0, v1, v2, v3] = quadCorners(axis, positive, slice, row, bit, width, height);

  uint32_t face = static_cast<uint32_t>(axis) * 2 + (positive ? 0 : 1);

  assert(material < BLOCK_TYPE_COUNT);
  const BlockFaceTextures &faces = BLOCK_FACE_TEXTURES[material];
  uint32_t textureId = axis != Axis::Y ? faces.side
                       : positive      ? faces.top
                                       : faces.bottom;

  if (axis != Axis::Y && faces.sideBelow != faces.side)
    textureId = ChunkVertex::packTexture(textureId, faces.sideBelow + 1);

  uint32_t baseVertex = static_cast<uint32_t>(vertices.size());

  auto pushVertex = [&](const glm::ivec3 &p)
  {
    assert(glm::all(glm::greaterThanEqual(p, glm::ivec3(0))) && glm::all(glm::lessThanEqual(p, glm::ivec3(CHUNK_SIZE))));
    uint32_t data = ChunkVertex::pack(p.x, p.y, p.z, face);

    if (smoothHeights)
      data |= ChunkVertex::packNormal(smoothTerrainNormal(*smoothHeights, p.x, p.z));

    vertices.push_back({
        data,
        textureId,
    });
  };

  pushVertex(v0);
  pushVertex(v1);
  pushVertex(v2);
  pushVertex(v3);

  if (positive)
  {
    indices.insert(indices.end(), {baseVertex + 0, baseVertex + 2, baseVertex + 1,
                                   baseVertex + 1, baseVertex + 2, baseVertex + 3});
  }
  else
  {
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

        emitQuad(axis, axisDirection, j, i, bit, 1, 1, vertices, indices, material, &heights);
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
    uint32_t material)
{
  for (int i = 0; i < CHUNK_SIZE; i++)
  {
    for (int j = 0; j < CHUNK_SIZE; j++)
    {
      uint32_t &row = swizzledFaces[i + 1][j + 1];

      while (row > 0)
      {
        uint32_t offset = std::countr_zero(row);
        uint32_t offsetedRow = row >> offset;
        uint32_t height = std::countr_one(offsetedRow);
        uint32_t mask = ((1u << height) - 1) << offset;

        uint32_t width = 1;
        for (int k = i + 1; k < CHUNK_SIZE; k++)
        {
          if ((swizzledFaces[k + 1][j + 1] & mask) != mask)
            break;
          width++;
          swizzledFaces[k + 1][j + 1] &= ~mask;
        }

        emitQuad(axis, axisDirection, j, i, offset, width, height, vertices, indices, material);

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
  applyBorders(solid, borders);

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
      BinaryGrid axisFaces = getAxisFaces(occupancy[material].*plane, solid.*plane, axisDirection == AxisDirection::Positive);
      BinaryGrid axisFacesSwizzled = swizzleFaces(axisFaces);

      if (smoothHeights && isTerrainBlock(material))
        emitSmoothFaces(axisFacesSwizzled, axis, axisDirection, mesh.vertices, mesh.indices, material, *smoothHeights, chunk.pos.y * CHUNK_SIZE);

      greedyMeshFaces(axisFacesSwizzled, axis, axisDirection, mesh.vertices, mesh.indices, material);
    }

    mesh.faceIndexCounts[face] = static_cast<uint32_t>(mesh.indices.size() - firstIndex);
  }

  return mesh;
}
