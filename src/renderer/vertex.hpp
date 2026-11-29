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

  static constexpr uint32_t HEIGHTFIELD_FACE = 6;
  static constexpr uint32_t IMPOSTOR_FACE = 7;
  static constexpr uint32_t IMPOSTOR_U_BIT = 1u << 5;
  static constexpr uint32_t IMPOSTOR_V_BIT = 1u << 6;
  static constexpr uint32_t IMPOSTOR_PLANE_BIT = 1u << 7;
  static constexpr uint32_t JITTER_X_SHIFT = 18;
  static constexpr uint32_t JITTER_Z_SHIFT = 24;
  static constexpr uint32_t JITTER_MAX = 63;
  static constexpr uint32_t TINT_MAX = 31;
  static constexpr float HEIGHT_SCALE = 64.0f;
  static constexpr float HEIGHT_OFFSET = 256.0f;
  static constexpr uint32_t HEIGHT_MAX = 0xffffu;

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

  static uint32_t packHeight(float height)
  {
    return static_cast<uint32_t>(glm::clamp(std::lround((height + HEIGHT_OFFSET) * HEIGHT_SCALE), 0L, static_cast<long>(HEIGHT_MAX)));
  }

  static float unpackHeight(uint32_t packed)
  {
    return static_cast<float>(packed) / HEIGHT_SCALE - HEIGHT_OFFSET;
  }

  static uint32_t packTint(float tint)
  {
    return static_cast<uint32_t>(glm::clamp(std::lround(tint * TINT_MAX), 0L, static_cast<long>(TINT_MAX)));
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
  float dither;
  float padding[3];
};

static_assert(sizeof(ChunkInstance) == 32 && offsetof(ChunkInstance, scale) == 12 && offsetof(ChunkInstance, dither) == 16);

#endif // VERTEX_HPP
