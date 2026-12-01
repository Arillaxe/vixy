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
  static constexpr uint32_t BAND_TEXTURE_MASK = 0xffu;
  static constexpr uint32_t AO_SHIFT = 30;
  static constexpr uint32_t AO_MASK = 3;
  static constexpr uint32_t AO_OPEN = 3;
  static constexpr uint32_t LOWERED_WATER_BIT = 1u << 31;

  static constexpr uint32_t FACE_SHIFT = 15;
  static constexpr uint32_t FACE_MASK = 7;
  static constexpr uint32_t HEIGHTFIELD_FACE = 6;
  static constexpr uint32_t BOX_FACE = 7;
  static constexpr uint32_t HEIGHTFIELD_X_MASK = 127;
  static constexpr uint32_t HEIGHTFIELD_Z_SHIFT = 7;
  static constexpr uint32_t HEIGHTFIELD_DIRECTION_SHIFT = 18;
  static constexpr uint32_t HEIGHTFIELD_BAND_SHIFT = 21;
  static constexpr uint32_t HEIGHTFIELD_BAND_MASK = 255;
  static constexpr uint32_t HEIGHTFIELD_WIDTH_SHIFT = 29;
  static constexpr uint32_t BOX_X_MASK = 1023;
  static constexpr uint32_t BOX_DIRECTION_SHIFT = 10;
  static constexpr uint32_t BOX_Z_SHIFT = 18;
  static constexpr uint32_t DIRECTION_MASK = 7;
  static constexpr float HEIGHT_SCALE = 16.0f;
  static constexpr float HEIGHT_OFFSET = 256.0f;
  static constexpr uint32_t HEIGHT_MAX = 0x3fffu;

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

  static constexpr uint32_t packHeightfield(uint32_t x, uint32_t z, uint32_t direction, uint32_t bandTexture, uint32_t widthShift)
  {
    return x | (z << HEIGHTFIELD_Z_SHIFT) | (HEIGHTFIELD_FACE << FACE_SHIFT) | (direction << HEIGHTFIELD_DIRECTION_SHIFT) |
           (bandTexture << HEIGHTFIELD_BAND_SHIFT) | (widthShift << HEIGHTFIELD_WIDTH_SHIFT);
  }

  static constexpr uint32_t packBox(uint32_t x, uint32_t z, uint32_t direction)
  {
    return x | (direction << BOX_DIRECTION_SHIFT) | (BOX_FACE << FACE_SHIFT) | (z << BOX_Z_SHIFT);
  }

  static constexpr uint32_t packTexture(uint32_t texture, uint32_t bandTexture)
  {
    return texture | (bandTexture << BAND_TEXTURE_SHIFT);
  }

  static constexpr uint32_t withAo(uint32_t textureId, uint32_t ao)
  {
    return (textureId & ~(AO_MASK << AO_SHIFT)) | (ao << AO_SHIFT);
  }

  static constexpr uint32_t withLoweredWater(uint32_t data)
  {
    return data | LOWERED_WATER_BIT;
  }

  static constexpr bool isLoweredWater(uint32_t data)
  {
    return (data & LOWERED_WATER_BIT) != 0;
  }

  static constexpr uint32_t texture(uint32_t textureId)
  {
    return textureId & TEXTURE_MASK;
  }

  static constexpr uint32_t bandTexture(uint32_t textureId)
  {
    return (textureId >> BAND_TEXTURE_SHIFT) & BAND_TEXTURE_MASK;
  }

  static constexpr uint32_t packedHeight(uint32_t textureId)
  {
    return (textureId >> BAND_TEXTURE_SHIFT) & HEIGHT_MAX;
  }

  static constexpr uint32_t ao(uint32_t textureId)
  {
    return (textureId >> AO_SHIFT) & AO_MASK;
  }
};

static_assert(sizeof(ChunkVertex) == 8);
static_assert((ChunkVertex::NORMAL_MASK << ChunkVertex::NORMAL_Z_SHIFT) < ChunkVertex::LOWERED_WATER_BIT);
static_assert((ChunkVertex::HEIGHT_MAX << ChunkVertex::BAND_TEXTURE_SHIFT) < (1u << ChunkVertex::AO_SHIFT));

struct ChunkInstance
{
  glm::vec3 origin;
  float scale;
  float dither;
  uint32_t biomeCorners[3];
};

static_assert(sizeof(ChunkInstance) == 32 && offsetof(ChunkInstance, scale) == 12 && offsetof(ChunkInstance, dither) == 16 && offsetof(ChunkInstance, biomeCorners) == 20);

#endif // VERTEX_HPP
