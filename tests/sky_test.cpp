#include <doctest.h>
#include <core/sky.hpp>

namespace
{
float luminance(const glm::vec3 &color)
{
  return glm::dot(color, glm::vec3(0.2126f, 0.7152f, 0.0722f));
}
} // namespace

TEST_CASE("the sun rises and sets at the keyframe times and is down for a third of the day")
{
  CHECK(sunDirection(SUNRISE_TIME).y == doctest::Approx(0.0f).epsilon(1e-4));
  CHECK(sunDirection(SUNSET_TIME).y == doctest::Approx(0.0f).epsilon(1e-4));

  constexpr int SAMPLES = 3000;
  int below = 0;

  for (int i = 0; i < SAMPLES; i++)
    below += sunDirection(static_cast<float>(i) / SAMPLES).y < 0.0f;

  CHECK(static_cast<float>(below) / SAMPLES == doctest::Approx(1.0f / 3.0f).epsilon(0.01));
  CHECK(sunDirection(0.5f).y > 0.9f);
  CHECK(sunDirection(0.0f).y < 0.0f);
}

TEST_CASE("sun and moon directions are unit vectors and the moon is up at midnight")
{
  for (float t : {0.0f, 0.1f, 0.3f, 0.5f, 0.77f, 0.99f})
  {
    CAPTURE(t);
    CHECK(glm::length(sunDirection(t)) == doctest::Approx(1.0f));
    CHECK(glm::length(moonDirection(t)) == doctest::Approx(1.0f));
  }

  CHECK(moonDirection(0.0f).y > 0.9f);
  CHECK(moonDirection(0.5f).y < 0.0f);
}

TEST_CASE("the day starts in the morning with the sun about 30 degrees up")
{
  DayCycle cycle;

  CHECK(cycle.getTimeOfDay() > SUNRISE_TIME);
  CHECK(cycle.getTimeOfDay() < 0.5f);
  CHECK(sunElevationDegrees(cycle.getTimeOfDay()) == doctest::Approx(START_SUN_ELEVATION_DEGREES).epsilon(0.01));
  CHECK(cycle.getDayLength() == DEFAULT_DAY_LENGTH_SECONDS);
}

TEST_CASE("the day cycle advances, wraps, pauses and clamps its length")
{
  DayCycle cycle;
  cycle.setTimeOfDay(0.9f);
  cycle.advance(DEFAULT_DAY_LENGTH_SECONDS * 0.2f);
  CHECK(cycle.getTimeOfDay() == doctest::Approx(0.1f));

  cycle.setPaused(true);
  cycle.advance(100.0f);
  CHECK(cycle.getTimeOfDay() == doctest::Approx(0.1f));

  cycle.setPaused(false);
  cycle.setDayLength(1.0f);
  CHECK(cycle.getDayLength() == MIN_DAY_LENGTH_SECONDS);
  cycle.setDayLength(1e9f);
  CHECK(cycle.getDayLength() == MAX_DAY_LENGTH_SECONDS);

  cycle.setTimeOfDay(-0.25f);
  CHECK(cycle.getTimeOfDay() == doctest::Approx(0.75f));
  cycle.setTimeOfDay(1.0f);
  CHECK(cycle.getTimeOfDay() == doctest::Approx(0.0f));
}

TEST_CASE("sky keyframes interpolate continuously, including across midnight")
{
  constexpr int SAMPLES = 2000;
  SkyState previous = skyStateAt(0.0f);

  for (int i = 1; i <= SAMPLES; i++)
  {
    const float t = static_cast<float>(i) / SAMPLES;
    const SkyState state = skyStateAt(t);

    CAPTURE(t);
    CHECK(glm::length(state.horizonColor - previous.horizonColor) < 0.05f);
    CHECK(glm::length(state.skyAmbient - previous.skyAmbient) < 0.05f);
    CHECK(glm::length(state.lightColor - previous.lightColor) < 0.05f);
    CHECK(std::abs(state.starVisibility - previous.starVisibility) < 0.05f);
    previous = state;
  }
}

TEST_CASE("dawn and dusk are warm, noon is bright, and night is dim, blue and starry")
{
  const SkyState noon = skyStateAt(0.5f);
  const SkyState midnight = skyStateAt(0.0f);
  const SkyState sunrise = skyStateAt(SUNRISE_TIME);
  const SkyState sunset = skyStateAt(SUNSET_TIME);

  CHECK(sunrise.horizonColor.r > sunrise.horizonColor.b);
  CHECK(sunset.horizonColor.r > sunset.horizonColor.b);
  CHECK(noon.horizonColor.b > noon.horizonColor.r);
  CHECK(luminance(noon.lightColor) > 0.6f);
  CHECK(luminance(midnight.lightColor) > 0.0f);
  CHECK(luminance(midnight.lightColor) < 0.2f);
  CHECK(midnight.lightColor.b > midnight.lightColor.r);
  CHECK(midnight.starVisibility == 1.0f);
  CHECK(noon.starVisibility == 0.0f);
  CHECK(luminance(midnight.skyAmbient) < luminance(noon.skyAmbient));
}

TEST_CASE("only one light casts shadows and it fades out at the horizon handover")
{
  const SkyState noon = skyStateAt(0.5f);
  const SkyState midnight = skyStateAt(0.0f);

  CHECK(noon.lightDirection == noon.sunDirection);
  CHECK(midnight.lightDirection == midnight.moonDirection);

  for (float t : {SUNRISE_TIME, SUNSET_TIME})
  {
    CAPTURE(t);
    CHECK(glm::length(skyStateAt(t).lightColor) < 1e-3f);
    CHECK(glm::length(skyStateAt(t - 0.0005f).lightColor) < 0.02f);
    CHECK(glm::length(skyStateAt(t + 0.0005f).lightColor) < 0.02f);
  }
}
