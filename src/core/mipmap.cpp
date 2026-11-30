#include <core/mipmap.hpp>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>

namespace
{
  constexpr int ALPHA_SCALE_SEARCH_STEPS = 24;
  constexpr float MAX_ALPHA_SCALE = 256.0f;

  float srgbToLinear(float value)
  {
    return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
  }

  float linearToSrgb(float value)
  {
    return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
  }

  const std::array<float, 256> &srgbTable()
  {
    static const std::array<float, 256> table = []
    {
      std::array<float, 256> result{};

      for (int i = 0; i < 256; ++i)
        result[i] = srgbToLinear(i / 255.0f);

      return result;
    }();

    return table;
  }

  uint8_t toByte(float value)
  {
    return static_cast<uint8_t>(std::clamp(std::lround(value * 255.0f), 0L, 255L));
  }

  uint8_t scaleAlpha(uint8_t alpha, float alphaScale)
  {
    return static_cast<uint8_t>(std::min(255L, std::lround(alpha * alphaScale)));
  }

  MipLevel downsample(const MipLevel &source)
  {
    const std::array<float, 256> &linear = srgbTable();
    MipLevel result{
        .width = std::max(1, source.width / 2),
        .height = std::max(1, source.height / 2),
        .pixels = {},
    };

    result.pixels.resize(static_cast<size_t>(result.width) * result.height * 4);

    for (int y = 0; y < result.height; ++y)
    {
      for (int x = 0; x < result.width; ++x)
      {
        std::array<float, 3> weightedColor{};
        std::array<float, 3> plainColor{};
        float alphaSum = 0.0f;
        int count = 0;

        for (int dy = 0; dy < 2; ++dy)
        {
          for (int dx = 0; dx < 2; ++dx)
          {
            const int sourceX = std::min(x * 2 + dx, source.width - 1);
            const int sourceY = std::min(y * 2 + dy, source.height - 1);
            const uint8_t *texel = &source.pixels[(static_cast<size_t>(sourceY) * source.width + sourceX) * 4];
            const float alpha = texel[3] / 255.0f;

            for (int c = 0; c < 3; ++c)
            {
              weightedColor[c] += linear[texel[c]] * alpha;
              plainColor[c] += linear[texel[c]];
            }

            alphaSum += alpha;
            ++count;
          }
        }

        uint8_t *out = &result.pixels[(static_cast<size_t>(y) * result.width + x) * 4];

        for (int c = 0; c < 3; ++c)
        {
          const float color = alphaSum > 0.0f ? weightedColor[c] / alphaSum : plainColor[c] / count;
          out[c] = toByte(linearToSrgb(color));
        }

        out[3] = toByte(alphaSum / count);
      }
    }

    return result;
  }

  float findAlphaScale(const MipLevel &level, float targetCoverage)
  {
    if (alphaCoverage(level) == targetCoverage)
      return 1.0f;

    float low = 0.0f;
    float high = MAX_ALPHA_SCALE;

    for (int i = 0; i < ALPHA_SCALE_SEARCH_STEPS; ++i)
    {
      const float middle = (low + high) * 0.5f;

      if (alphaCoverage(level, middle) < targetCoverage)
        low = middle;
      else
        high = middle;
    }

    const float lowError = std::abs(alphaCoverage(level, low) - targetCoverage);
    const float highError = std::abs(alphaCoverage(level, high) - targetCoverage);
    const float unscaledError = std::abs(alphaCoverage(level) - targetCoverage);
    const float best = lowError < highError ? low : high;

    return std::min(lowError, highError) < unscaledError ? best : 1.0f;
  }
}

float alphaCoverage(const MipLevel &level, float alphaScale)
{
  const size_t texelCount = static_cast<size_t>(level.width) * level.height;
  size_t covered = 0;

  for (size_t i = 0; i < texelCount; ++i)
  {
    if (scaleAlpha(level.pixels[i * 4 + 3], alphaScale) >= ALPHA_TEST_THRESHOLD)
      ++covered;
  }

  return static_cast<float>(covered) / static_cast<float>(texelCount);
}

int animationFrameCount(int width, int height)
{
  return height > width && height % width == 0 ? height / width : 1;
}

std::vector<std::vector<MipLevel>> buildFrameMipChains(int width, int height, const uint8_t *rgba)
{
  const int frameCount = animationFrameCount(width, height);
  const int frameHeight = height / frameCount;
  const size_t frameBytes = static_cast<size_t>(width) * frameHeight * 4;
  std::vector<std::vector<MipLevel>> frames;

  frames.reserve(static_cast<size_t>(frameCount));

  for (int frame = 0; frame < frameCount; ++frame)
    frames.push_back(buildMipChain(width, frameHeight, rgba + frameBytes * static_cast<size_t>(frame)));

  return frames;
}

std::vector<MipLevel> buildMipChain(int width, int height, const uint8_t *rgba)
{
  assert(width > 0 && height > 0);

  MipLevel base{
      .width = width,
      .height = height,
      .pixels = std::vector<uint8_t>(rgba, rgba + static_cast<size_t>(width) * height * 4),
  };

  const float targetCoverage = alphaCoverage(base);

  std::vector<MipLevel> chain;
  chain.push_back(base);

  MipLevel current = std::move(base);

  while (current.width > 1 || current.height > 1)
  {
    current = downsample(current);

    MipLevel scaled = current;
    const float alphaScale = findAlphaScale(current, targetCoverage);

    if (alphaScale != 1.0f)
    {
      for (size_t i = 3; i < scaled.pixels.size(); i += 4)
        scaled.pixels[i] = scaleAlpha(scaled.pixels[i], alphaScale);
    }

    chain.push_back(std::move(scaled));
  }

  return chain;
}
