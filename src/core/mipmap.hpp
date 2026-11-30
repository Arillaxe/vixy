#ifndef MIPMAP_HPP
#define MIPMAP_HPP

#include <cstdint>
#include <vector>

constexpr uint8_t ALPHA_TEST_THRESHOLD = 128;

struct MipLevel
{
  int width;
  int height;
  std::vector<uint8_t> pixels;
};

float alphaCoverage(const MipLevel &level, float alphaScale = 1.0f);
std::vector<MipLevel> buildMipChain(int width, int height, const uint8_t *rgba);
int animationFrameCount(int width, int height);
std::vector<std::vector<MipLevel>> buildFrameMipChains(int width, int height, const uint8_t *rgba);

#endif // MIPMAP_HPP
