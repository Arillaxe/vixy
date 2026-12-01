#ifndef SHADOW_CASCADES_HPP
#define SHADOW_CASCADES_HPP

#include <array>
#include <core/camera.hpp>
#include <core/chunk.hpp>
#include <core/lod.hpp>

constexpr uint32_t SHADOW_CASCADE_COUNT = 4;
constexpr uint32_t SHADOW_MAP_RESOLUTION = 2048;
constexpr float SHADOW_DISTANCE = lodSplitDistance(3) * CHUNK_SIZE * VOXEL_SIZE;
constexpr std::array<float, SHADOW_CASCADE_COUNT> SHADOW_CASCADE_SPLITS = {500.0f, 1500.0f, 4500.0f, SHADOW_DISTANCE};
constexpr float SHADOW_CASTER_DISTANCE = LOD_COVERAGE_WORLD_RADIUS;
constexpr float SHADOW_LIGHT_STEP_DEGREES = 0.2f;
constexpr float SHADOW_MIN_ELEVATION_DEGREES = 10.0f;
constexpr uint32_t SHADOW_NEAR_CASCADE_COUNT = 2;
constexpr uint32_t SHADOW_FAR_CASCADE_INTERVAL = 4;
constexpr uint32_t SHADOW_ALL_CASCADES = (1u << SHADOW_CASCADE_COUNT) - 1;

struct ShadowCascade
{
  glm::mat4 viewProjection;
  float splitFar;
  float texelSize;
};

struct ShadowCascades
{
  glm::vec3 lightDirection;
  std::array<ShadowCascade, SHADOW_CASCADE_COUNT> cascades;
};

glm::vec3 shadowLightDirection(const glm::vec3 &lightDirection);
float cascadeRadius(const Camera &camera, float aspectRatio, float nearDistance, float farDistance);
ShadowCascades computeShadowCascades(const Camera &camera, float aspectRatio, const glm::vec3 &lightDirection);

class ShadowCascadeSchedule
{
private:
  uint32_t frame = 0;
  bool redrawAll = true;
  glm::vec3 lastLightDirection{0.0f};

public:
  void invalidate() { redrawAll = true; }
  uint32_t next(const glm::vec3 &lightDirection);
};

#endif // SHADOW_CASCADES_HPP
