#ifndef UBO_HPP
#define UBO_HPP

#include <cstddef>
#include <glm/glm.hpp>

constexpr glm::vec3 SKY_COLOR{0.49f, 0.70f, 1.00f};

struct UniformBufferObject
{
  glm::mat4 view;
  glm::mat4 projection;
  glm::vec3 cameraPosition;
  float deltaTime;
  glm::vec3 fogColor;
  float fogStart;
  float fogEnd;
  float detailFadeStart;
  float detailFadeEnd;
  uint32_t forestTextureId;
};

static_assert(offsetof(UniformBufferObject, view) == 0);
static_assert(offsetof(UniformBufferObject, projection) == 64);
static_assert(offsetof(UniformBufferObject, cameraPosition) == 128);
static_assert(offsetof(UniformBufferObject, deltaTime) == 140);
static_assert(offsetof(UniformBufferObject, fogColor) == 144);
static_assert(offsetof(UniformBufferObject, fogStart) == 156);
static_assert(offsetof(UniformBufferObject, fogEnd) == 160);
static_assert(offsetof(UniformBufferObject, detailFadeStart) == 164);
static_assert(offsetof(UniformBufferObject, detailFadeEnd) == 168);
static_assert(offsetof(UniformBufferObject, forestTextureId) == 172);
static_assert(sizeof(UniformBufferObject) == 176);

#endif // UBO_HPP
