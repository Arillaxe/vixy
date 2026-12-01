#include <core/shadow_cascades.hpp>
#include <algorithm>
#include <cmath>

namespace
{
  struct SliceSphere
  {
    float centerDistance;
    float radius;
  };

  SliceSphere sliceSphere(const Camera &camera, float aspectRatio, float nearDistance, float farDistance)
  {
    const float tanY = std::tan(glm::radians(camera.fieldOfView) * 0.5f);
    const float tanX = tanY * aspectRatio;
    const float spread = tanX * tanX + tanY * tanY;
    const float center = std::min((farDistance + nearDistance) * (1.0f + spread) * 0.5f, farDistance);
    const float radius = std::sqrt((farDistance - center) * (farDistance - center) + farDistance * farDistance * spread);

    return {center, std::ceil(radius)};
  }

  float quantize(float value, float step)
  {
    return std::round(value / step) * step;
  }
} // namespace

glm::vec3 shadowLightDirection(const glm::vec3 &lightDirection)
{
  const glm::vec3 direction = glm::normalize(lightDirection);
  const float step = glm::radians(SHADOW_LIGHT_STEP_DEGREES);
  const float elevation = quantize(std::max(std::asin(std::clamp(direction.y, -1.0f, 1.0f)), glm::radians(SHADOW_MIN_ELEVATION_DEGREES)), step);
  const float azimuth = quantize(std::atan2(direction.z, direction.x), step);

  return {std::cos(elevation) * std::cos(azimuth), std::sin(elevation), std::cos(elevation) * std::sin(azimuth)};
}

float cascadeRadius(const Camera &camera, float aspectRatio, float nearDistance, float farDistance)
{
  return sliceSphere(camera, aspectRatio, nearDistance, farDistance).radius;
}

ShadowCascades computeShadowCascades(const Camera &camera, float aspectRatio, const glm::vec3 &lightDirection)
{
  ShadowCascades result{};
  result.lightDirection = shadowLightDirection(lightDirection);

  const glm::vec3 up = std::abs(result.lightDirection.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
  const glm::mat4 lightView = glm::lookAt(glm::vec3(0.0f), -result.lightDirection, up);
  const glm::vec3 forward = camera.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
  float nearDistance = camera.nearPlane;

  for (uint32_t i = 0; i < SHADOW_CASCADE_COUNT; i++)
  {
    const float farDistance = SHADOW_CASCADE_SPLITS[i];
    const SliceSphere sphere = sliceSphere(camera, aspectRatio, nearDistance, farDistance);
    const float texelSize = 2.0f * sphere.radius / static_cast<float>(SHADOW_MAP_RESOLUTION);
    const glm::vec3 center = camera.position + forward * sphere.centerDistance;
    const glm::vec4 lightCenter = lightView * glm::vec4(center, 1.0f);
    const float x = std::floor(lightCenter.x / texelSize) * texelSize;
    const float y = std::floor(lightCenter.y / texelSize) * texelSize;
    const float depth = -lightCenter.z;
    const glm::mat4 projection = glm::orthoRH_ZO(
        x - sphere.radius,
        x + sphere.radius,
        y - sphere.radius,
        y + sphere.radius,
        depth - sphere.radius - SHADOW_CASTER_DISTANCE,
        depth + sphere.radius);

    result.cascades[i] = {
        .viewProjection = projection * lightView,
        .splitFar = farDistance,
        .texelSize = texelSize,
    };

    nearDistance = farDistance;
  }

  return result;
}

uint32_t ShadowCascadeSchedule::next(const glm::vec3 &lightDirection)
{
  uint32_t mask = (1u << SHADOW_NEAR_CASCADE_COUNT) - 1;
  const uint32_t farCount = SHADOW_CASCADE_COUNT - SHADOW_NEAR_CASCADE_COUNT;

  for (uint32_t i = 0; i < farCount; i++)
  {
    const uint32_t offset = i * SHADOW_FAR_CASCADE_INTERVAL / farCount;

    if ((frame + SHADOW_FAR_CASCADE_INTERVAL - offset) % SHADOW_FAR_CASCADE_INTERVAL == 0)
      mask |= 1u << (SHADOW_NEAR_CASCADE_COUNT + i);
  }

  if (redrawAll || lightDirection != lastLightDirection)
    mask = SHADOW_ALL_CASCADES;

  redrawAll = false;
  lastLightDirection = lightDirection;
  frame = (frame + 1) % SHADOW_FAR_CASCADE_INTERVAL;

  return mask;
}
