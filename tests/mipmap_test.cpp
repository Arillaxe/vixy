#include <doctest.h>
#include <core/mipmap.hpp>
#include <array>

namespace
{
std::vector<uint8_t> makeImage(int size, auto &&texel)
{
  std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);

  for (int y = 0; y < size; ++y)
  {
    for (int x = 0; x < size; ++x)
    {
      const std::array<uint8_t, 4> value = texel(x, y);

      for (int c = 0; c < 4; ++c)
        pixels[(static_cast<size_t>(y) * size + x) * 4 + c] = value[c];
    }
  }

  return pixels;
}
}

TEST_CASE("mip chain halves down to a single texel")
{
  std::vector<uint8_t> pixels = makeImage(16, [](int, int) { return std::array<uint8_t, 4>{10, 20, 30, 255}; });
  std::vector<MipLevel> chain = buildMipChain(16, 16, pixels.data());

  REQUIRE(chain.size() == 5);

  for (size_t level = 0; level < chain.size(); ++level)
  {
    CHECK(chain[level].width == 16 >> level);
    CHECK(chain[level].height == 16 >> level);
    CHECK(chain[level].pixels.size() == static_cast<size_t>(chain[level].width) * chain[level].height * 4);
  }

  const MipLevel &last = chain.back();
  CHECK(last.pixels[0] == 10);
  CHECK(last.pixels[1] == 20);
  CHECK(last.pixels[2] == 30);
  CHECK(last.pixels[3] == 255);
}

TEST_CASE("opaque textures stay fully opaque in every mip")
{
  std::vector<uint8_t> pixels = makeImage(16, [](int x, int y)
                                          { return std::array<uint8_t, 4>{static_cast<uint8_t>(x * 16), static_cast<uint8_t>(y * 16), 0, 255}; });

  for (const MipLevel &level : buildMipChain(16, 16, pixels.data()))
  {
    for (size_t i = 3; i < level.pixels.size(); i += 4)
      CHECK(level.pixels[i] == 255);
  }
}

TEST_CASE("alpha-tested coverage is kept across mips")
{
  std::vector<uint8_t> pixels = makeImage(16, [](int x, int y)
                                          {
    const bool hole = (x * 7 + y * 13) % 10 < 3;
    return std::array<uint8_t, 4>{40, 160, 40, static_cast<uint8_t>(hole ? 0 : 255)}; });

  std::vector<MipLevel> chain = buildMipChain(16, 16, pixels.data());
  const float target = alphaCoverage(chain[0]);

  CHECK(target > 0.6f);
  CHECK(target < 0.8f);

  for (size_t level = 1; level + 1 < chain.size(); ++level)
  {
    CAPTURE(level);
    CHECK(alphaCoverage(chain[level]) == doctest::Approx(target).epsilon(0.15));
  }

  CHECK(alphaCoverage(chain.back()) == 1.0f);
}

TEST_CASE("transparent texels do not darken the colour of the next mip")
{
  std::vector<uint8_t> pixels = makeImage(2, [](int x, int)
                                          { return x == 0 ? std::array<uint8_t, 4>{0, 200, 0, 255} : std::array<uint8_t, 4>{0, 0, 0, 0}; });

  std::vector<MipLevel> chain = buildMipChain(2, 2, pixels.data());

  REQUIRE(chain.size() == 2);
  CHECK(chain[1].pixels[1] == 200);
}

TEST_CASE("animation strips split into square frames with their own mip chains")
{
  constexpr int width = 16;
  constexpr int frameCount = 4;
  std::vector<uint8_t> strip(static_cast<size_t>(width) * width * frameCount * 4);

  for (size_t texel = 0; texel < strip.size() / 4; ++texel)
  {
    const uint8_t frame = static_cast<uint8_t>(texel / (width * width));
    const std::array<uint8_t, 4> value{static_cast<uint8_t>(frame * 60), 100, 200, 255};

    for (int c = 0; c < 4; ++c)
      strip[texel * 4 + c] = value[c];
  }

  CHECK(animationFrameCount(width, width * frameCount) == frameCount);
  CHECK(animationFrameCount(width, width) == 1);
  CHECK(animationFrameCount(width, width + 8) == 1);
  CHECK(animationFrameCount(32, 16) == 1);

  std::vector<std::vector<MipLevel>> frames = buildFrameMipChains(width, width * frameCount, strip.data());

  REQUIRE(frames.size() == frameCount);

  for (int frame = 0; frame < frameCount; ++frame)
  {
    CAPTURE(frame);

    const std::vector<MipLevel> &chain = frames[static_cast<size_t>(frame)];

    REQUIRE(chain.size() == 5);
    CHECK(chain.front().width == width);
    CHECK(chain.front().height == width);
    CHECK(chain.back().width == 1);
    CHECK(chain.back().height == 1);
    CHECK(chain.back().pixels[0] == frame * 60);
    CHECK(chain.back().pixels[3] == 255);
  }

  std::vector<uint8_t> single = makeImage(width, [](int, int) { return std::array<uint8_t, 4>{1, 2, 3, 255}; });

  CHECK(buildFrameMipChains(width, width, single.data()).size() == 1);
}
