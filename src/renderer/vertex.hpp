#ifndef VERTEX_HPP
#define VERTEX_HPP

#include <glm/glm.hpp>
#include <cstddef>

struct Vertex
{
  glm::vec3 position;
  glm::vec2 texCoord;
  glm::vec3 normal;
  uint32_t textureId;
};

struct ChunkVertex
{
  uint32_t data;
  uint32_t textureId;

  static constexpr uint32_t SMOOTH_NORMAL_BIT = 1u << 18;
  static constexpr uint32_t NORMAL_X_SHIFT = 19;
  static constexpr uint32_t NORMAL_Z_SHIFT = 25;
  static constexpr uint32_t NORMAL_MASK = 63;
  static constexpr uint32_t NORMAL_MAX = 62;
  static constexpr uint32_t TEXTURE_MASK = 0xffffu;
  static constexpr uint32_t BAND_TEXTURE_SHIFT = 16;

  static constexpr uint32_t pack(uint32_t x, uint32_t y, uint32_t z, uint32_t face)
  {
    return x | (y << 5) | (z << 10) | (face << 15);
  }

  static uint32_t packNormal(const glm::vec3 &normal)
  {
    auto quantize = [](float value)
    {
      return static_cast<uint32_t>(glm::clamp(std::lround((value + 1.0f) * 0.5f * NORMAL_MAX), 0L, static_cast<long>(NORMAL_MAX)));
    };

    return SMOOTH_NORMAL_BIT | (quantize(normal.x) << NORMAL_X_SHIFT) | (quantize(normal.z) << NORMAL_Z_SHIFT);
  }

  static constexpr uint32_t packTexture(uint32_t texture, uint32_t bandTexture)
  {
    return texture | (bandTexture << BAND_TEXTURE_SHIFT);
  }
};

static_assert(sizeof(ChunkVertex) == 8);

struct ChunkInstance
{
  glm::vec3 origin;
  float scale;
};

static_assert(sizeof(ChunkInstance) == 16 && offsetof(ChunkInstance, scale) == 12);

#endif // VERTEX_HPP
