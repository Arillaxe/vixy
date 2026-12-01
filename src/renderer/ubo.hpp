#ifndef UBO_HPP
#define UBO_HPP

#include <cstddef>
#include <glm/glm.hpp>
#include <core/shadow_cascades.hpp>

struct UniformBufferObject
{
  glm::mat4 view;
  glm::mat4 projection;
  glm::mat4 skyMatrix;
  glm::mat4 shadowMatrices[SHADOW_CASCADE_COUNT];
  glm::vec4 cascadeSplits;
  glm::vec4 cascadeTexelSizes;
  glm::vec3 cameraPosition;
  float deltaTime;
  glm::vec3 cameraForward;
  float shadowDistance;
  glm::vec3 fogColor;
  float fogStart;
  glm::vec3 zenithColor;
  float fogEnd;
  glm::vec3 lightDirection;
  float detailFadeStart;
  glm::vec3 lightColor;
  float detailFadeEnd;
  glm::vec3 skyAmbient;
  float starVisibility;
  glm::vec3 groundAmbient;
  float starRotation;
  glm::vec3 sunDirection;
  float shadowsEnabled;
  glm::vec3 moonDirection;
  uint32_t cutoutTextureMask;
  glm::vec3 sunColor;
  float time;
  float underwater;
  float cloudCoverage;
  float cloudBottom;
  float cloudTop;
  glm::vec2 cloudCameraCell;
  glm::vec2 cloudCameraFraction;
  float cloudsEnabled;
  float cloudShadowStrength;
  float padding[2];
  glm::vec3 cloudLightDirection;
  float padding2;
};

static_assert(SHADOW_CASCADE_COUNT == 4);
static_assert(offsetof(UniformBufferObject, view) == 0);
static_assert(offsetof(UniformBufferObject, projection) == 64);
static_assert(offsetof(UniformBufferObject, skyMatrix) == 128);
static_assert(offsetof(UniformBufferObject, shadowMatrices) == 192);
static_assert(offsetof(UniformBufferObject, cascadeSplits) == 448);
static_assert(offsetof(UniformBufferObject, cascadeTexelSizes) == 464);
static_assert(offsetof(UniformBufferObject, cameraPosition) == 480);
static_assert(offsetof(UniformBufferObject, deltaTime) == 492);
static_assert(offsetof(UniformBufferObject, cameraForward) == 496);
static_assert(offsetof(UniformBufferObject, shadowDistance) == 508);
static_assert(offsetof(UniformBufferObject, fogColor) == 512);
static_assert(offsetof(UniformBufferObject, fogStart) == 524);
static_assert(offsetof(UniformBufferObject, zenithColor) == 528);
static_assert(offsetof(UniformBufferObject, fogEnd) == 540);
static_assert(offsetof(UniformBufferObject, lightDirection) == 544);
static_assert(offsetof(UniformBufferObject, detailFadeStart) == 556);
static_assert(offsetof(UniformBufferObject, lightColor) == 560);
static_assert(offsetof(UniformBufferObject, detailFadeEnd) == 572);
static_assert(offsetof(UniformBufferObject, skyAmbient) == 576);
static_assert(offsetof(UniformBufferObject, starVisibility) == 588);
static_assert(offsetof(UniformBufferObject, groundAmbient) == 592);
static_assert(offsetof(UniformBufferObject, starRotation) == 604);
static_assert(offsetof(UniformBufferObject, sunDirection) == 608);
static_assert(offsetof(UniformBufferObject, shadowsEnabled) == 620);
static_assert(offsetof(UniformBufferObject, moonDirection) == 624);
static_assert(offsetof(UniformBufferObject, cutoutTextureMask) == 636);
static_assert(offsetof(UniformBufferObject, sunColor) == 640);
static_assert(offsetof(UniformBufferObject, time) == 652);
static_assert(offsetof(UniformBufferObject, underwater) == 656);
static_assert(offsetof(UniformBufferObject, cloudCoverage) == 660);
static_assert(offsetof(UniformBufferObject, cloudBottom) == 664);
static_assert(offsetof(UniformBufferObject, cloudTop) == 668);
static_assert(offsetof(UniformBufferObject, cloudCameraCell) == 672);
static_assert(offsetof(UniformBufferObject, cloudCameraFraction) == 680);
static_assert(offsetof(UniformBufferObject, cloudsEnabled) == 688);
static_assert(offsetof(UniformBufferObject, cloudShadowStrength) == 692);
static_assert(offsetof(UniformBufferObject, cloudLightDirection) == 704);
static_assert(sizeof(UniformBufferObject) == 720);

#endif // UBO_HPP
