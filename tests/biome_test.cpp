#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
constexpr uint32_t WORLD_SEED = 123456u;
constexpr int COVERAGE_RADIUS = 20000;
constexpr int COVERAGE_STEP = 64;
constexpr int SPAWN_SEARCH_RADIUS = 3000;
constexpr int WINDOW_HALF_WIDTH = 120;
constexpr int MAX_WINDOWS = 8;

struct Window
{
  int x;
  int z;
};

int maxStep(const ChunkGenerator &generator, const Window &window)
{
  int result = 0;
  int previous = generator.getWorldHeight(window.x - WINDOW_HALF_WIDTH, window.z);

  for (int x = window.x - WINDOW_HALF_WIDTH + 1; x <= window.x + WINDOW_HALF_WIDTH; ++x)
  {
    const int height = generator.getWorldHeight(x, window.z);

    result = std::max(result, std::abs(height - previous));
    previous = height;
  }

  return result;
}
}

TEST_CASE("climate is deterministic and weights are in range")
{
  ChunkGenerator a(WORLD_SEED);
  ChunkGenerator b(WORLD_SEED);

  for (int x = -5000; x <= 5000; x += 250)
  {
    for (int z = -5000; z <= 5000; z += 250)
    {
      const Climate climate = a.getClimate(x, z);
      const Climate again = b.getClimate(x, z);

      CHECK(climate.temperature == again.temperature);
      CHECK(climate.humidity == again.humidity);
      CHECK(climate.jungleWeight == again.jungleWeight);
      CHECK(climate.temperature >= -1.0);
      CHECK(climate.temperature <= 1.0);
      CHECK(climate.humidity >= -1.0);
      CHECK(climate.humidity <= 1.0);
      CHECK(climate.jungleWeight >= 0.0);
      CHECK(climate.jungleWeight <= 1.0);
    }
  }
}

TEST_CASE("jungle weight changes smoothly between neighbouring columns")
{
  ChunkGenerator generator(WORLD_SEED);
  constexpr double MAX_STEP = 0.03;

  for (int z : {-9000, -37, 0, 4100})
  {
    double previous = generator.getClimate(-12000, z).jungleWeight;

    for (int x = -11999; x <= 12000; ++x)
    {
      const double weight = generator.getClimate(x, z).jungleWeight;

      CHECK(std::abs(weight - previous) <= MAX_STEP);
      previous = weight;
    }
  }
}

TEST_CASE("jungle covers a share of the land and lies near the spawn")
{
  ChunkGenerator generator(WORLD_SEED);
  int land = 0;
  int jungle = 0;

  for (int x = -COVERAGE_RADIUS; x <= COVERAGE_RADIUS; x += COVERAGE_STEP)
  {
    for (int z = -COVERAGE_RADIUS; z <= COVERAGE_RADIUS; z += COVERAGE_STEP)
    {
      if (generator.getWorldHeight(x, z) <= WATER_LEVEL)
        continue;

      ++land;

      if (generator.getClimate(x, z).jungleWeight > BIOME_JUNGLE_WEIGHT)
        ++jungle;
    }
  }

  REQUIRE(land > 0);

  const double fraction = static_cast<double>(jungle) / land;

  MESSAGE("jungle fraction of land: ", fraction);
  CHECK(fraction >= 0.10);
  CHECK(fraction <= 0.25);

  bool found = false;

  for (int x = -SPAWN_SEARCH_RADIUS; x <= SPAWN_SEARCH_RADIUS && !found; x += COVERAGE_STEP)
  {
    for (int z = -SPAWN_SEARCH_RADIUS; z <= SPAWN_SEARCH_RADIUS; z += COVERAGE_STEP)
    {
      if (generator.getClimate(x, z).jungleWeight > 0.8)
      {
        found = true;
        break;
      }
    }
  }

  CHECK(found);
}

TEST_CASE("jungle terrain is low and does not add steps at the border")
{
  ChunkGenerator generator(WORLD_SEED);
  std::vector<Window> borders;
  std::vector<Window> others;

  for (int z = -6000; z <= 6000 && borders.size() < MAX_WINDOWS; z += 500)
  {
    bool inside = false;

    for (int x = -12000; x <= 12000 && borders.size() < MAX_WINDOWS; x += 16)
    {
      const double weight = generator.getClimate(x, z).jungleWeight;
      const bool nowInside = weight > BIOME_JUNGLE_WEIGHT;

      if (nowInside != inside)
        borders.push_back({x, z});

      inside = nowInside;

      if (weight == 0.0 && others.size() < MAX_WINDOWS && x % 1600 == 0 &&
          generator.getClimate(x - WINDOW_HALF_WIDTH, z).jungleWeight == 0.0 &&
          generator.getClimate(x + WINDOW_HALF_WIDTH, z).jungleWeight == 0.0)
        others.push_back({x, z});
    }
  }

  REQUIRE(!borders.empty());
  REQUIRE(!others.empty());

  int borderMax = 0;
  int otherMax = 0;

  for (const Window &window : borders)
    borderMax = std::max(borderMax, maxStep(generator, window));

  for (const Window &window : others)
    otherMax = std::max(otherMax, maxStep(generator, window));

  MESSAGE("max step at borders: ", borderMax, ", elsewhere: ", otherMax);
  CHECK(borderMax <= std::max(otherMax, 4));

  int checked = 0;

  for (int x = -12000; x <= 12000 && checked < 40; x += 97)
  {
    if (generator.getClimate(x, 300).jungleWeight < 0.95)
      continue;

    const int height = generator.getWorldHeight(x, 300);

    if (height > WATER_LEVEL)
    {
      CHECK(height <= WATER_LEVEL + 45);
      ++checked;
    }
  }
}
