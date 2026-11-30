#include <core/sky.hpp>
#include <algorithm>
#include <array>
#include <cmath>

namespace
{
  constexpr float TWO_PI = 6.28318530718f;

  struct SkyKeyframe
  {
    float time;
    glm::vec3 horizon;
    glm::vec3 zenith;
    glm::vec3 sun;
    glm::vec3 skyAmbient;
    glm::vec3 groundAmbient;
    float stars;
  };

  constexpr glm::vec3 NIGHT_HORIZON{0.035f, 0.045f, 0.09f};
  constexpr glm::vec3 NIGHT_ZENITH{0.008f, 0.012f, 0.035f};
  constexpr glm::vec3 NIGHT_SKY_AMBIENT{0.10f, 0.12f, 0.20f};
  constexpr glm::vec3 NIGHT_GROUND_AMBIENT{0.035f, 0.035f, 0.05f};
  constexpr glm::vec3 TWILIGHT_HORIZON{0.10f, 0.10f, 0.18f};
  constexpr glm::vec3 TWILIGHT_ZENITH{0.03f, 0.04f, 0.10f};
  constexpr glm::vec3 TWILIGHT_SKY_AMBIENT{0.14f, 0.15f, 0.23f};
  constexpr glm::vec3 TWILIGHT_GROUND_AMBIENT{0.05f, 0.05f, 0.07f};
  constexpr glm::vec3 DAY_HORIZON{0.49f, 0.70f, 1.00f};
  constexpr glm::vec3 DAY_ZENITH{0.24f, 0.45f, 0.88f};
  constexpr glm::vec3 DAY_SUN{1.00f, 0.96f, 0.88f};
  constexpr glm::vec3 DAY_SKY_AMBIENT{0.33f, 0.39f, 0.48f};
  constexpr glm::vec3 DAY_GROUND_AMBIENT{0.17f, 0.15f, 0.12f};
  constexpr glm::vec3 GOLDEN_HORIZON{0.66f, 0.70f, 0.82f};
  constexpr glm::vec3 GOLDEN_ZENITH{0.28f, 0.44f, 0.80f};
  constexpr glm::vec3 GOLDEN_SUN{1.00f, 0.80f, 0.58f};
  constexpr glm::vec3 GOLDEN_SKY_AMBIENT{0.30f, 0.33f, 0.40f};
  constexpr glm::vec3 GOLDEN_GROUND_AMBIENT{0.15f, 0.12f, 0.10f};
  constexpr glm::vec3 NIGHT_SUN{1.00f, 0.45f, 0.25f};

  constexpr std::array<SkyKeyframe, 10> SKY_KEYFRAMES = {{
      {0.00f, NIGHT_HORIZON, NIGHT_ZENITH, NIGHT_SUN, NIGHT_SKY_AMBIENT, NIGHT_GROUND_AMBIENT, 1.0f},
      {0.13f, TWILIGHT_HORIZON, TWILIGHT_ZENITH, NIGHT_SUN, TWILIGHT_SKY_AMBIENT, TWILIGHT_GROUND_AMBIENT, 0.7f},
      {SUNRISE_TIME, {0.92f, 0.48f, 0.26f}, {0.26f, 0.32f, 0.56f}, {1.00f, 0.48f, 0.22f}, {0.30f, 0.26f, 0.30f}, {0.12f, 0.09f, 0.08f}, 0.1f},
      {0.21f, GOLDEN_HORIZON, GOLDEN_ZENITH, GOLDEN_SUN, GOLDEN_SKY_AMBIENT, GOLDEN_GROUND_AMBIENT, 0.0f},
      {0.28f, DAY_HORIZON, DAY_ZENITH, DAY_SUN, DAY_SKY_AMBIENT, DAY_GROUND_AMBIENT, 0.0f},
      {0.72f, DAY_HORIZON, DAY_ZENITH, DAY_SUN, DAY_SKY_AMBIENT, DAY_GROUND_AMBIENT, 0.0f},
      {0.79f, GOLDEN_HORIZON, GOLDEN_ZENITH, GOLDEN_SUN, GOLDEN_SKY_AMBIENT, GOLDEN_GROUND_AMBIENT, 0.0f},
      {SUNSET_TIME, {0.95f, 0.40f, 0.18f}, {0.22f, 0.24f, 0.48f}, {1.00f, 0.38f, 0.14f}, {0.30f, 0.23f, 0.27f}, {0.12f, 0.08f, 0.07f}, 0.1f},
      {0.87f, TWILIGHT_HORIZON, TWILIGHT_ZENITH, NIGHT_SUN, TWILIGHT_SKY_AMBIENT, TWILIGHT_GROUND_AMBIENT, 0.7f},
      {1.00f, NIGHT_HORIZON, NIGHT_ZENITH, NIGHT_SUN, NIGHT_SKY_AMBIENT, NIGHT_GROUND_AMBIENT, 1.0f},
  }};

  float wrapTime(float time)
  {
    float wrapped = time - std::floor(time);
    return wrapped >= 1.0f ? 0.0f : wrapped;
  }

  glm::vec3 pathDirection(float angle)
  {
    return glm::normalize(glm::vec3(std::cos(angle), (std::sin(angle) + 0.5f) / 1.5f, SUN_PATH_TILT));
  }

  float sunAngle(float timeOfDay)
  {
    return TWO_PI * (wrapTime(timeOfDay) - 0.25f);
  }

  SkyKeyframe interpolate(float timeOfDay)
  {
    const float time = wrapTime(timeOfDay);
    size_t next = 1;

    while (next < SKY_KEYFRAMES.size() - 1 && SKY_KEYFRAMES[next].time <= time)
      next++;

    const SkyKeyframe &a = SKY_KEYFRAMES[next - 1];
    const SkyKeyframe &b = SKY_KEYFRAMES[next];
    const float t = std::clamp((time - a.time) / (b.time - a.time), 0.0f, 1.0f);

    return {
        time,
        glm::mix(a.horizon, b.horizon, t),
        glm::mix(a.zenith, b.zenith, t),
        glm::mix(a.sun, b.sun, t),
        glm::mix(a.skyAmbient, b.skyAmbient, t),
        glm::mix(a.groundAmbient, b.groundAmbient, t),
        a.stars + (b.stars - a.stars) * t,
    };
  }
} // namespace

glm::vec3 sunDirection(float timeOfDay)
{
  return pathDirection(sunAngle(timeOfDay));
}

glm::vec3 moonDirection(float timeOfDay)
{
  return pathDirection(sunAngle(timeOfDay) + TWO_PI * 0.5f);
}

float sunElevationDegrees(float timeOfDay)
{
  return glm::degrees(std::asin(sunDirection(timeOfDay).y));
}

float morningTimeForElevation(float degrees)
{
  float low = SUNRISE_TIME;
  float high = 0.5f;

  for (int i = 0; i < 40; i++)
  {
    const float middle = (low + high) * 0.5f;

    if (sunElevationDegrees(middle) < degrees)
      low = middle;
    else
      high = middle;
  }

  return (low + high) * 0.5f;
}

SkyState skyStateAt(float timeOfDay)
{
  const SkyKeyframe frame = interpolate(timeOfDay);
  const glm::vec3 sun = sunDirection(timeOfDay);
  const glm::vec3 moon = moonDirection(timeOfDay);
  const bool sunUp = sun.y >= 0.0f;
  const float sunFade = glm::smoothstep(0.0f, LIGHT_FADE_HEIGHT, sun.y);
  const float moonFade = glm::smoothstep(0.0f, LIGHT_FADE_HEIGHT, -sun.y) * glm::smoothstep(0.0f, LIGHT_FADE_HEIGHT, moon.y);

  return {
      .sunDirection = sun,
      .moonDirection = moon,
      .lightDirection = sunUp ? sun : moon,
      .lightColor = sunUp ? frame.sun * (SUN_INTENSITY * sunFade) : MOON_LIGHT * moonFade,
      .sunColor = frame.sun,
      .horizonColor = frame.horizon,
      .zenithColor = frame.zenith,
      .skyAmbient = frame.skyAmbient,
      .groundAmbient = frame.groundAmbient,
      .starVisibility = frame.stars,
      .starRotation = sunAngle(timeOfDay),
  };
}

DayCycle::DayCycle() : timeOfDay(morningTimeForElevation(START_SUN_ELEVATION_DEGREES)) {}

void DayCycle::advance(float seconds)
{
  if (!paused)
    timeOfDay = wrapTime(timeOfDay + seconds / dayLength);
}

void DayCycle::setTimeOfDay(float time)
{
  timeOfDay = wrapTime(time);
}

void DayCycle::setDayLength(float seconds)
{
  dayLength = std::clamp(seconds, MIN_DAY_LENGTH_SECONDS, MAX_DAY_LENGTH_SECONDS);
}
