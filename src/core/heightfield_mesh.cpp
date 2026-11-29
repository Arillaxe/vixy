#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/voxel.hpp>
#include <algorithm>
#include <array>
#include <cmath>

namespace
{
  constexpr uint32_t TOP_FACE = 2;

  float slopeAt(const CoarseSurface &surface, int cornerX, int cornerZ, int step)
  {
    const float dx = (surface.height(cornerX + 1, cornerZ) - surface.height(cornerX - 1, cornerZ)) / (2.0f * step);
    const float dz = (surface.height(cornerX, cornerZ + 1) - surface.height(cornerX, cornerZ - 1)) / (2.0f * step);

    return std::sqrt(dx * dx + dz * dz);
  }

  bool isRocky(const CoarseSurface &surface, int cornerX, int cornerZ, int step)
  {
    return slopeAt(surface, cornerX, cornerZ, step) >= HEIGHTFIELD_ROCK_SLOPE || surface.height(cornerX, cornerZ) >= ROCK_LINE;
  }

  float tintAt(const CoarseSurface &surface, int cornerX, int cornerZ, int step)
  {
    return isRocky(surface, cornerX, cornerZ, step) ? 0.0f : surface.forestCover(cornerX, cornerZ);
  }

  float displayHeight(const CoarseSurface &surface, int cornerX, int cornerZ, int step)
  {
    return surface.height(cornerX, cornerZ) + tintAt(surface, cornerX, cornerZ, step) * FOREST_CANOPY_HEIGHT;
  }

  struct HeightfieldWall
  {
    float bottom = 0.0f;
    float top = 0.0f;
    float exposed = 0.0f;
    int facing = 0;
    BlockType block = BLOCK_AIR;

    bool operator==(const HeightfieldWall &other) const = default;
  };

  using WallLine = std::array<HeightfieldWall, CHUNK_SIZE>;

  float snapQuadHeight(float h00, float h10, float h01, float h11)
  {
    return std::round((h00 + h10 + h01 + h11) * 0.25f);
  }

  uint32_t hashQuad(int x, int z, int step)
  {
    uint32_t hash = static_cast<uint32_t>(x) * 0x8da6b343u ^ static_cast<uint32_t>(z) * 0xd8163841u ^ static_cast<uint32_t>(step) * 0xcb1ab31fu;

    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;

    return hash;
  }
}

float impostorCluster(int step)
{
  return std::max(1.0f, static_cast<float>(step) / IMPOSTOR_BASE_STEP);
}

float impostorHeight(int step)
{
  return IMPOSTOR_HEIGHT * (0.75f + 0.25f * impostorCluster(step));
}

HeightfieldCorner getHeightfieldCorner(const CoarseSurface &surface, int cornerX, int cornerZ, int step)
{
  return {
      .height = displayHeight(surface, cornerX, cornerZ, step),
      .tint = tintAt(surface, cornerX, cornerZ, step),
      .rocky = isRocky(surface, cornerX, cornerZ, step),
  };
}

float heightfieldQuadHeight(const CoarseSurface &surface, int quadX, int quadZ, int step)
{
  return snapQuadHeight(
      displayHeight(surface, quadX, quadZ, step),
      displayHeight(surface, quadX + 1, quadZ, step),
      displayHeight(surface, quadX, quadZ + 1, step),
      displayHeight(surface, quadX + 1, quadZ + 1, step));
}

ChunkMesh generateHeightfieldMesh(const CoarseSurface &surface, int step, glm::ivec2 origin)
{
  constexpr int CORNERS = CHUNK_SIZE + 3;
  constexpr int QUADS = CHUNK_SIZE + 2;

  std::array<HeightfieldCorner, CORNERS * CORNERS> corners;

  for (int x = -1; x <= CHUNK_SIZE + 1; ++x)
  {
    for (int z = -1; z <= CHUNK_SIZE + 1; ++z)
      corners[(x + 1) * CORNERS + (z + 1)] = getHeightfieldCorner(surface, x, z, step);
  }

  auto cornerAt = [&corners](int x, int z) -> const HeightfieldCorner &
  {
    return corners[(x + 1) * CORNERS + (z + 1)];
  };

  std::array<float, QUADS * QUADS> quadHeights;

  for (int x = -1; x <= CHUNK_SIZE; ++x)
  {
    for (int z = -1; z <= CHUNK_SIZE; ++z)
      quadHeights[(x + 1) * QUADS + (z + 1)] = snapQuadHeight(cornerAt(x, z).height, cornerAt(x + 1, z).height, cornerAt(x, z + 1).height, cornerAt(x + 1, z + 1).height);
  }

  auto quadHeight = [&quadHeights](int x, int z)
  {
    return quadHeights[(x + 1) * QUADS + (z + 1)];
  };

  auto quadBlock = [&](int x, int z)
  {
    const int rockyCorners = cornerAt(x, z).rocky + cornerAt(x + 1, z).rocky + cornerAt(x, z + 1).rocky + cornerAt(x + 1, z + 1).rocky;

    return rockyCorners >= 2 ? BLOCK_STONE : BLOCK_GRASS;
  };

  ChunkMesh mesh{};
  float minHeight = quadHeight(0, 0);
  float maxHeight = minHeight;

  const float skirtDepth = 2.0f * step + FOREST_CANOPY_HEIGHT;

  auto pushVertex = [&](glm::ivec2 corner, float height, uint32_t normalBits, uint32_t texture)
  {
    const uint32_t data = ChunkVertex::pack(static_cast<uint32_t>(corner.x), ChunkVertex::packTint(cornerAt(corner.x, corner.y).tint), static_cast<uint32_t>(corner.y), ChunkVertex::HEIGHTFIELD_FACE) |
                          normalBits;

    mesh.vertices.push_back({data, ChunkVertex::packTexture(texture, ChunkVertex::packHeight(height))});
    minHeight = std::min(minHeight, height);
    maxHeight = std::max(maxHeight, height);
  };

  auto pushIndices = [&](bool flip)
  {
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size()) - 4;

    if (flip)
      mesh.indices.insert(mesh.indices.end(), {base + 0, base + 1, base + 2, base + 1, base + 3, base + 2});
    else
      mesh.indices.insert(mesh.indices.end(), {base + 0, base + 2, base + 1, base + 1, base + 2, base + 3});
  };

  for (int x = 0; x < CHUNK_SIZE; ++x)
  {
    for (int z = 0; z < CHUNK_SIZE; ++z)
    {
      const uint32_t texture = BLOCK_FACE_TEXTURES[quadBlock(x, z)].top;
      const float height = quadHeight(x, z);

      pushVertex({x, z}, height, 0, texture);
      pushVertex({x + 1, z}, height, 0, texture);
      pushVertex({x, z + 1}, height, 0, texture);
      pushVertex({x + 1, z + 1}, height, 0, texture);
      pushIndices(false);
    }
  }

  auto pushWall = [&](glm::ivec2 a, glm::ivec2 b, float bottom, float top, float exposed, glm::vec3 normal, BlockType block, bool flip)
  {
    const BlockFaceTextures &textures = BLOCK_FACE_TEXTURES[block];
    const uint32_t texture = exposed > 1.0f ? textures.sideBelow : textures.side;
    const uint32_t normalBits = ChunkVertex::packNormal(normal);

    pushVertex(a, bottom, normalBits, texture);
    pushVertex(b, bottom, normalBits, texture);
    pushVertex(a, top, normalBits, texture);
    pushVertex(b, top, normalBits, texture);
    pushIndices(flip);
  };

  auto pushWallLine = [&](const WallLine &walls, glm::ivec2 start, glm::ivec2 along, glm::vec3 axis, bool flipPositive)
  {
    int i = 0;

    while (i < CHUNK_SIZE)
    {
      const HeightfieldWall &wall = walls[i];
      int end = i + 1;

      while (end < CHUNK_SIZE && walls[end] == wall)
        ++end;

      if (wall.facing != 0 && wall.top > wall.bottom)
        pushWall(start + along * i, start + along * end, wall.bottom, wall.top, wall.exposed, axis * static_cast<float>(wall.facing), wall.block, wall.facing > 0 ? flipPositive : !flipPositive);

      i = end;
    }
  };

  auto stepWall = [&](glm::ivec2 low, glm::ivec2 high)
  {
    const float lowHeight = quadHeight(low.x, low.y);
    const float highHeight = quadHeight(high.x, high.y);

    if (lowHeight > highHeight)
      return HeightfieldWall{highHeight, lowHeight, lowHeight - highHeight, 1, quadBlock(low.x, low.y)};
    if (highHeight > lowHeight)
      return HeightfieldWall{lowHeight, highHeight, highHeight - lowHeight, -1, quadBlock(high.x, high.y)};

    return HeightfieldWall{};
  };

  auto skirtBottom = [&](glm::ivec2 firstCorner, glm::ivec2 along, glm::ivec2 firstInside, glm::ivec2 firstOutside)
  {
    float bottom = cornerAt(firstCorner.x, firstCorner.y).height - skirtDepth;

    for (int i = 0; i < CHUNK_SIZE; ++i)
    {
      const glm::ivec2 corner = firstCorner + along * (i + 1);
      const glm::ivec2 inside = firstInside + along * i;
      const glm::ivec2 outside = firstOutside + along * i;

      bottom = std::min({bottom, cornerAt(corner.x, corner.y).height - skirtDepth, quadHeight(inside.x, inside.y) - skirtDepth, quadHeight(outside.x, outside.y)});
    }

    return std::floor(bottom);
  };

  WallLine line;

  for (int x = 1; x < CHUNK_SIZE; ++x)
  {
    for (int z = 0; z < CHUNK_SIZE; ++z)
      line[z] = stepWall({x - 1, z}, {x, z});

    pushWallLine(line, {x, 0}, {0, 1}, glm::vec3(1.0f, 0.0f, 0.0f), false);
  }

  for (int z = 1; z < CHUNK_SIZE; ++z)
  {
    for (int x = 0; x < CHUNK_SIZE; ++x)
      line[x] = stepWall({x, z - 1}, {x, z});

    pushWallLine(line, {0, z}, {1, 0}, glm::vec3(0.0f, 0.0f, 1.0f), true);
  }

  const float westBottom = skirtBottom({0, 0}, {0, 1}, {0, 0}, {-1, 0});
  const float eastBottom = skirtBottom({CHUNK_SIZE, 0}, {0, 1}, {CHUNK_SIZE - 1, 0}, {CHUNK_SIZE, 0});
  const float southBottom = skirtBottom({0, 0}, {1, 0}, {0, 0}, {0, -1});
  const float northBottom = skirtBottom({0, CHUNK_SIZE}, {1, 0}, {0, CHUNK_SIZE - 1}, {0, CHUNK_SIZE});

  auto skirtWall = [&](float bottom, glm::ivec2 inside, glm::ivec2 outside, int facing)
  {
    const float top = quadHeight(inside.x, inside.y);

    return HeightfieldWall{bottom, top, top - quadHeight(outside.x, outside.y), facing, quadBlock(inside.x, inside.y)};
  };

  for (int i = 0; i < CHUNK_SIZE; ++i)
    line[i] = skirtWall(westBottom, {0, i}, {-1, i}, -1);

  pushWallLine(line, {0, 0}, {0, 1}, glm::vec3(1.0f, 0.0f, 0.0f), false);

  for (int i = 0; i < CHUNK_SIZE; ++i)
    line[i] = skirtWall(eastBottom, {CHUNK_SIZE - 1, i}, {CHUNK_SIZE, i}, 1);

  pushWallLine(line, {CHUNK_SIZE, 0}, {0, 1}, glm::vec3(1.0f, 0.0f, 0.0f), false);

  for (int i = 0; i < CHUNK_SIZE; ++i)
    line[i] = skirtWall(southBottom, {i, 0}, {i, -1}, -1);

  pushWallLine(line, {0, 0}, {1, 0}, glm::vec3(0.0f, 0.0f, 1.0f), true);

  for (int i = 0; i < CHUNK_SIZE; ++i)
    line[i] = skirtWall(northBottom, {i, CHUNK_SIZE - 1}, {i, CHUNK_SIZE}, 1);

  pushWallLine(line, {0, CHUNK_SIZE}, {1, 0}, glm::vec3(0.0f, 0.0f, 1.0f), true);

  if (step <= IMPOSTOR_MAX_STEP)
  {
    const float cluster = impostorCluster(step);
    const float treesPerArea = static_cast<float>(step * step) / (TREE_CELL_SIZE * TREE_CELL_SIZE) / (cluster * cluster);

    for (int x = 0; x < CHUNK_SIZE; ++x)
    {
      for (int z = 0; z < CHUNK_SIZE; ++z)
      {
        const HeightfieldCorner &c00 = cornerAt(x, z);
        const HeightfieldCorner &c10 = cornerAt(x + 1, z);
        const HeightfieldCorner &c01 = cornerAt(x, z + 1);
        const HeightfieldCorner &c11 = cornerAt(x + 1, z + 1);

        if (quadBlock(x, z) != BLOCK_GRASS)
          continue;

        const float cover = (c00.tint + c10.tint + c01.tint + c11.tint) * 0.25f;
        const float density = static_cast<float>(TREE_MIN_DENSITY + (TREE_MAX_DENSITY - TREE_MIN_DENSITY) * cover);
        const uint32_t hash = hashQuad(origin.x + x * step, origin.y + z * step, step);

        if (cover <= 0.0f || (hash & 0xffffu) / 65536.0f >= density * treesPerArea)
          continue;

        const uint32_t jitterX = (hash >> 16) & ChunkVertex::JITTER_MAX;
        const uint32_t jitterZ = (hash >> 22) & ChunkVertex::JITTER_MAX;
        const float ground = quadHeight(x, z) - cover * FOREST_CANOPY_HEIGHT * (1.0f - IMPOSTOR_CANOPY_LIFT);
        const uint32_t textureId = ChunkVertex::packTexture(BLOCK_TEXTURE_OAK_IMPOSTOR, ChunkVertex::packHeight(ground));

        maxHeight = std::max(maxHeight, ground + impostorHeight(step));

        for (uint32_t plane = 0; plane < 2; ++plane)
        {
          for (uint32_t corner = 0; corner < 4; ++corner)
          {
            uint32_t data = ChunkVertex::pack(static_cast<uint32_t>(x), 0, static_cast<uint32_t>(z), ChunkVertex::IMPOSTOR_FACE) |
                            (jitterX << ChunkVertex::JITTER_X_SHIFT) | (jitterZ << ChunkVertex::JITTER_Z_SHIFT);

            if (corner & 1u)
              data |= ChunkVertex::IMPOSTOR_U_BIT;
            if (corner & 2u)
              data |= ChunkVertex::IMPOSTOR_V_BIT;
            if (plane)
              data |= ChunkVertex::IMPOSTOR_PLANE_BIT;

            mesh.vertices.push_back({data, textureId});
          }

          pushIndices(false);
          pushIndices(true);
        }
      }
    }
  }

  mesh.faceIndexCounts[TOP_FACE] = static_cast<uint32_t>(mesh.indices.size());
  mesh.minY = minHeight * VOXEL_SIZE;
  mesh.maxY = (maxHeight + 1.0f) * VOXEL_SIZE;

  return mesh;
}
