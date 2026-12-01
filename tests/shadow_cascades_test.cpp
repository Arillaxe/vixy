#include <doctest.h>
#include <core/shadow_cascades.hpp>
#include <core/frustum_culler.hpp>
#include <core/sky.hpp>
#include <cmath>

namespace
{
constexpr float ASPECT = 16.0f / 9.0f;

Camera makeCamera(glm::vec3 position, float yawDegrees, float pitchDegrees)
{
  Camera camera{};
  camera.position = position;
  camera.rotation = glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0, 1, 0)) * glm::angleAxis(glm::radians(pitchDegrees), glm::vec3(1, 0, 0));
  return camera;
}

glm::vec3 project(const glm::mat4 &viewProjection, const glm::vec3 &point)
{
  const glm::vec4 clip = viewProjection * glm::vec4(point, 1.0f);
  return glm::vec3(clip) / clip.w;
}

bool insideCascade(const glm::vec3 &ndc)
{
  return std::abs(ndc.x) <= 1.0f && std::abs(ndc.y) <= 1.0f && ndc.z >= 0.0f && ndc.z <= 1.0f;
}

float elevationDegrees(const glm::vec3 &direction)
{
  return glm::degrees(std::asin(direction.y));
}
} // namespace

TEST_CASE("shadows reach about 72 chunks in four growing cascades")
{
  CHECK(SHADOW_DISTANCE == doctest::Approx(72.0f * CHUNK_SIZE * VOXEL_SIZE));
  CHECK(SHADOW_CASCADE_SPLITS.back() == SHADOW_DISTANCE);

  const Camera camera = makeCamera({0, 1000, 0}, 30, -20);
  const ShadowCascades cascades = computeShadowCascades(camera, ASPECT, sunDirection(0.4f));

  for (uint32_t i = 1; i < SHADOW_CASCADE_COUNT; i++)
  {
    CHECK(cascades.cascades[i].splitFar > cascades.cascades[i - 1].splitFar);
    CHECK(cascades.cascades[i].texelSize > cascades.cascades[i - 1].texelSize);
  }
}

TEST_CASE("the shadow light is quantized, unit length and kept above the horizon")
{
  for (float t : {0.2f, 0.3f, 0.5f, 0.8f, 0.0f})
  {
    CAPTURE(t);
    const glm::vec3 light = shadowLightDirection(skyStateAt(t).lightDirection);
    CHECK(glm::length(light) == doctest::Approx(1.0f));
    CHECK(elevationDegrees(light) >= SHADOW_MIN_ELEVATION_DEGREES - 1e-3f);
  }

  CHECK(elevationDegrees(shadowLightDirection(glm::normalize(glm::vec3(1.0f, 0.01f, 0.2f)))) == doctest::Approx(SHADOW_MIN_ELEVATION_DEGREES).epsilon(0.02));

  const glm::vec3 base = shadowLightDirection(sunDirection(0.4f));
  const float nudge = glm::radians(SHADOW_LIGHT_STEP_DEGREES) * 0.1f;
  const glm::vec3 nudged = shadowLightDirection(glm::normalize(base + glm::vec3(0.0f, nudge, nudge)));
  CHECK(glm::length(nudged - base) < 1e-5f);

  const glm::vec3 later = shadowLightDirection(sunDirection(0.45f));
  CHECK(glm::length(later - base) > 0.01f);
}

TEST_CASE("each cascade covers its slice of the view frustum")
{
  const Camera camera = makeCamera({1234, 1500, -987}, 75, -25);
  const ShadowCascades cascades = computeShadowCascades(camera, ASPECT, sunDirection(0.6f));
  const glm::vec3 forward = camera.rotation * glm::vec3(0, 0, -1);
  const glm::vec3 right = camera.rotation * glm::vec3(1, 0, 0);
  const glm::vec3 up = camera.rotation * glm::vec3(0, 1, 0);
  const float tanY = std::tan(glm::radians(camera.fieldOfView) * 0.5f);
  const float tanX = tanY * ASPECT;
  float nearDistance = camera.nearPlane;

  for (uint32_t i = 0; i < SHADOW_CASCADE_COUNT; i++)
  {
    CAPTURE(i);
    const float farDistance = cascades.cascades[i].splitFar;

    for (float depth : {nearDistance, (nearDistance + farDistance) * 0.5f, farDistance})
    {
      for (float sx : {-1.0f, 0.0f, 1.0f})
      {
        for (float sy : {-1.0f, 0.0f, 1.0f})
        {
          const glm::vec3 point = camera.position + forward * depth + right * (sx * depth * tanX) + up * (sy * depth * tanY);
          CHECK(insideCascade(project(cascades.cascades[i].viewProjection, point)));
        }
      }
    }

    nearDistance = farDistance;
  }
}

TEST_CASE("cascades are snapped to whole texels, so a moving camera does not make shadows shimmer")
{
  const glm::vec3 light = sunDirection(0.37f);
  const glm::vec3 worldPoint{512.0f, 1100.0f, -64.0f};

  for (float step : {0.37f, 3.1f, 41.0f})
  {
    CAPTURE(step);
    const ShadowCascades a = computeShadowCascades(makeCamera({0, 1200, 0}, 10, -30), ASPECT, light);
    const ShadowCascades b = computeShadowCascades(makeCamera({step, 1200, step * 0.5f}, 10, -30), ASPECT, light);

    for (uint32_t i = 0; i < SHADOW_CASCADE_COUNT; i++)
    {
      CAPTURE(i);
      CHECK(a.cascades[i].texelSize == b.cascades[i].texelSize);

      const glm::vec2 texelA = (glm::vec2(project(a.cascades[i].viewProjection, worldPoint)) * 0.5f + 0.5f) * static_cast<float>(SHADOW_MAP_RESOLUTION);
      const glm::vec2 texelB = (glm::vec2(project(b.cascades[i].viewProjection, worldPoint)) * 0.5f + 0.5f) * static_cast<float>(SHADOW_MAP_RESOLUTION);
      const glm::vec2 shift = texelA - texelB;

      CHECK(std::abs(shift.x - std::round(shift.x)) < 0.02f);
      CHECK(std::abs(shift.y - std::round(shift.y)) < 0.02f);
    }
  }
}

TEST_CASE("distant casters toward the light stay inside the caster range and the cull frustum")
{
  const Camera camera = makeCamera({0, 1000, 0}, 0, -20);
  const glm::vec3 light = sunDirection(0.3f);
  const ShadowCascades cascades = computeShadowCascades(camera, ASPECT, light);
  const glm::vec3 forward = camera.rotation * glm::vec3(0, 0, -1);

  for (uint32_t i = 0; i < SHADOW_CASCADE_COUNT; i++)
  {
    CAPTURE(i);
    const float sliceDistance = i == 0 ? 100.0f : SHADOW_CASCADE_SPLITS[i - 1];
    const glm::vec3 receiver = camera.position + forward * sliceDistance;
    const glm::vec3 caster = receiver + cascades.lightDirection * 30000.0f;
    const glm::vec3 behind = receiver - cascades.lightDirection * 30000.0f;

    CHECK(insideCascade(project(cascades.cascades[i].viewProjection, caster)));
    CHECK_FALSE(insideCascade(project(cascades.cascades[i].viewProjection, behind)));

    const FrustumCuller culler(cascades.cascades[i].viewProjection);
    const glm::ivec3 casterChunk = glm::ivec3(glm::floor(caster / static_cast<float>(CHUNK_SIZE * VOXEL_SIZE)));
    const glm::ivec3 farAwayChunk = glm::ivec3(glm::floor((receiver + glm::vec3(0, 0, 50000.0f)) / static_cast<float>(CHUNK_SIZE * VOXEL_SIZE)));

    CHECK(culler.isVisible(casterChunk));
    CHECK_FALSE(culler.isVisible(farAwayChunk));
  }
}

TEST_CASE("cascade schedule draws everything on the first frame")
{
  ShadowCascadeSchedule schedule;
  CHECK(schedule.next(glm::vec3(0, 1, 0)) == SHADOW_ALL_CASCADES);
}

TEST_CASE("cascade schedule draws near cascades every frame and far cascades staggered")
{
  ShadowCascadeSchedule schedule;
  const glm::vec3 light = shadowLightDirection(glm::vec3(0.3f, 0.8f, 0.2f));
  schedule.next(light);

  std::array<uint32_t, SHADOW_CASCADE_COUNT> draws{};
  const uint32_t frames = SHADOW_FAR_CASCADE_INTERVAL * 8;

  for (uint32_t frame = 0; frame < frames; frame++)
  {
    const uint32_t mask = schedule.next(light);
    CHECK((mask & 0b11) == 0b11);
    CHECK(mask != SHADOW_ALL_CASCADES);

    for (uint32_t cascade = 0; cascade < SHADOW_CASCADE_COUNT; cascade++)
      draws[cascade] += (mask >> cascade) & 1u;
  }

  CHECK(draws[0] == frames);
  CHECK(draws[1] == frames);
  CHECK(draws[2] == frames / SHADOW_FAR_CASCADE_INTERVAL);
  CHECK(draws[3] == frames / SHADOW_FAR_CASCADE_INTERVAL);
}

TEST_CASE("cascade schedule redraws everything when the light steps or after invalidate")
{
  ShadowCascadeSchedule schedule;
  const glm::vec3 light = shadowLightDirection(glm::vec3(0.3f, 0.8f, 0.2f));
  const glm::vec3 stepped = shadowLightDirection(glm::vec3(0.3f, 0.7f, 0.2f));
  REQUIRE(light != stepped);

  schedule.next(light);
  CHECK(schedule.next(stepped) == SHADOW_ALL_CASCADES);

  for (uint32_t frame = 0; frame < SHADOW_FAR_CASCADE_INTERVAL; frame++)
    CHECK(schedule.next(stepped) != SHADOW_ALL_CASCADES);

  schedule.invalidate();
  CHECK(schedule.next(stepped) == SHADOW_ALL_CASCADES);
  CHECK(schedule.next(stepped) != SHADOW_ALL_CASCADES);
}
