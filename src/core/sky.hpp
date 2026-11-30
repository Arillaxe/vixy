#ifndef SKY_HPP
#define SKY_HPP

#include <glm/glm.hpp>

constexpr float DEFAULT_DAY_LENGTH_SECONDS = 600.0f;
constexpr float MIN_DAY_LENGTH_SECONDS = 10.0f;
constexpr float MAX_DAY_LENGTH_SECONDS = 3600.0f;
constexpr float START_SUN_ELEVATION_DEGREES = 30.0f;
constexpr float SUN_PATH_TILT = 0.35f;
constexpr float SUNRISE_TIME = 1.0f / 6.0f;
constexpr float SUNSET_TIME = 5.0f / 6.0f;
constexpr float LIGHT_FADE_HEIGHT = 0.12f;
constexpr float SUN_INTENSITY = 0.78f;
constexpr glm::vec3 MOON_LIGHT{0.11f, 0.14f, 0.22f};

struct SkyState
{
  glm::vec3 sunDirection;
  glm::vec3 moonDirection;
  glm::vec3 lightDirection;
  glm::vec3 lightColor;
  glm::vec3 sunColor;
  glm::vec3 horizonColor;
  glm::vec3 zenithColor;
  glm::vec3 skyAmbient;
  glm::vec3 groundAmbient;
  float starVisibility;
  float starRotation;
};

glm::vec3 sunDirection(float timeOfDay);
glm::vec3 moonDirection(float timeOfDay);
float sunElevationDegrees(float timeOfDay);
float morningTimeForElevation(float degrees);
SkyState skyStateAt(float timeOfDay);

class DayCycle
{
private:
  float timeOfDay;
  float dayLength = DEFAULT_DAY_LENGTH_SECONDS;
  bool paused = false;

public:
  DayCycle();

  void advance(float seconds);

  float getTimeOfDay() const { return timeOfDay; }
  void setTimeOfDay(float time);
  float getDayLength() const { return dayLength; }
  void setDayLength(float seconds);
  bool isPaused() const { return paused; }
  void setPaused(bool value) { paused = value; }
};

#endif // SKY_HPP
