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
}

HeightfieldCorner getHeightfieldCorner(const CoarseSurface &surface, int cornerX, int cornerZ, int step)
{
  const float dx = (displayHeight(surface, cornerX + 1, cornerZ, step) - displayHeight(surface, cornerX - 1, cornerZ, step)) / (2.0f * step);
  const float dz = (displayHeight(surface, cornerX, cornerZ + 1, step) - displayHeight(surface, cornerX, cornerZ - 1, step)) / (2.0f * step);

  return {
      .height = displayHeight(surface, cornerX, cornerZ, step),
      .tint = tintAt(surface, cornerX, cornerZ, step),
      .rocky = isRocky(surface, cornerX, cornerZ, step),
      .normal = glm::normalize(glm::vec3(-dx, 1.0f, -dz)),
  };
}

ChunkMesh generateHeightfieldMesh(const CoarseSurface &surface, int step)
{
  constexpr int CORNERS = CHUNK_SIZE + 1;

  std::array<HeightfieldCorner, CORNERS * CORNERS> corners;

  for (int x = 0; x < CORNERS; ++x)
  {
    for (int z = 0; z < CORNERS; ++z)
      corners[x * CORNERS + z] = getHeightfieldCorner(surface, x, z, step);
  }

  auto cornerAt = [&corners](int x, int z) -> const HeightfieldCorner &
  {
    return corners[x * CORNERS + z];
  };

  auto quadTexture = [&](int x, int z)
  {
    const int rockyCorners = cornerAt(x, z).rocky + cornerAt(x + 1, z).rocky + cornerAt(x, z + 1).rocky + cornerAt(x + 1, z + 1).rocky;
    const BlockType block = rockyCorners >= 2 ? BLOCK_STONE : BLOCK_GRASS;

    return static_cast<uint32_t>(BLOCK_FACE_TEXTURES[block].top);
  };

  ChunkMesh mesh{};
  float minHeight = cornerAt(0, 0).height;
  float maxHeight = minHeight;

  for (const HeightfieldCorner &corner : corners)
  {
    minHeight = std::min(minHeight, corner.height);
    maxHeight = std::max(maxHeight, corner.height);
  }

  const float skirtDepth = 2.0f * step + FOREST_CANOPY_HEIGHT;

  auto pushVertex = [&](int x, int z, float height, const HeightfieldCorner &corner, uint32_t texture)
  {
    const uint32_t data = ChunkVertex::pack(static_cast<uint32_t>(x), ChunkVertex::packTint(corner.tint), static_cast<uint32_t>(z), ChunkVertex::HEIGHTFIELD_FACE) |
                          ChunkVertex::packNormal(corner.normal);

    mesh.vertices.push_back({data, ChunkVertex::packTexture(texture, ChunkVertex::packHeight(height))});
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
      const uint32_t texture = quadTexture(x, z);

      pushVertex(x, z, cornerAt(x, z).height, cornerAt(x, z), texture);
      pushVertex(x + 1, z, cornerAt(x + 1, z).height, cornerAt(x + 1, z), texture);
      pushVertex(x, z + 1, cornerAt(x, z + 1).height, cornerAt(x, z + 1), texture);
      pushVertex(x + 1, z + 1, cornerAt(x + 1, z + 1).height, cornerAt(x + 1, z + 1), texture);
      pushIndices(false);
    }
  }

  auto pushSkirt = [&](glm::ivec2 a, glm::ivec2 b, uint32_t texture, bool flip)
  {
    const HeightfieldCorner &cornerA = cornerAt(a.x, a.y);
    const HeightfieldCorner &cornerB = cornerAt(b.x, b.y);

    pushVertex(a.x, a.y, cornerA.height - skirtDepth, cornerA, texture);
    pushVertex(b.x, b.y, cornerB.height - skirtDepth, cornerB, texture);
    pushVertex(a.x, a.y, cornerA.height, cornerA, texture);
    pushVertex(b.x, b.y, cornerB.height, cornerB, texture);
    pushIndices(flip);
  };

  for (int i = 0; i < CHUNK_SIZE; ++i)
  {
    pushSkirt({0, i}, {0, i + 1}, quadTexture(0, i), true);
    pushSkirt({CHUNK_SIZE, i}, {CHUNK_SIZE, i + 1}, quadTexture(CHUNK_SIZE - 1, i), false);
    pushSkirt({i, 0}, {i + 1, 0}, quadTexture(i, 0), false);
    pushSkirt({i, CHUNK_SIZE}, {i + 1, CHUNK_SIZE}, quadTexture(i, CHUNK_SIZE - 1), true);
  }

  mesh.faceIndexCounts[TOP_FACE] = static_cast<uint32_t>(mesh.indices.size());
  mesh.minY = (minHeight - skirtDepth) * VOXEL_SIZE;
  mesh.maxY = (maxHeight + 1.0f) * VOXEL_SIZE;

  return mesh;
}
