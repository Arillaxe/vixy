#include <core/frame_stats.hpp>
#include <algorithm>
#include <cmath>

namespace
{
  float nearestRank(std::vector<float> &values, double fraction)
  {
    const size_t rank = static_cast<size_t>(std::ceil(fraction * static_cast<double>(values.size())));
    const size_t index = std::clamp<size_t>(rank, 1, values.size()) - 1;

    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(index), values.end());
    return values[index];
  }
} // namespace

FrameSummary summarizeFrameTimes(std::vector<float> values)
{
  if (values.empty())
    return {};

  FrameSummary summary;

  summary.worstMs = *std::max_element(values.begin(), values.end());
  summary.medianMs = nearestRank(values, 0.5);
  summary.p99Ms = nearestRank(values, 0.99);

  return summary;
}

FrameTimeHistory::FrameTimeHistory(double window)
    : windowSeconds(window) {}

void FrameTimeHistory::push(const FrameSample &sample)
{
  samples.push_back(sample);

  while (!samples.empty() && samples.front().time < sample.time - windowSeconds)
    samples.pop_front();
}

std::vector<float> FrameTimeHistory::values(float FrameSample::*member) const
{
  std::vector<float> result;
  result.reserve(samples.size());

  for (const FrameSample &sample : samples)
    result.push_back(sample.*member);

  return result;
}

FrameSummary FrameTimeHistory::summarize(float FrameSample::*member) const
{
  return summarizeFrameTimes(values(member));
}

std::vector<float> FrameTimeHistory::bucketMax(float FrameSample::*member, size_t buckets) const
{
  std::vector<float> result(buckets, 0.0f);

  if (samples.empty() || buckets == 0)
    return result;

  const double end = samples.back().time;
  const double start = end - windowSeconds;

  for (const FrameSample &sample : samples)
  {
    const double position = (sample.time - start) / windowSeconds * static_cast<double>(buckets);
    const size_t bucket = std::min(static_cast<size_t>(std::max(position, 0.0)), buckets - 1);

    result[bucket] = std::max(result[bucket], sample.*member);
  }

  return result;
}

FrameTimeSnapshot FrameTimeHistory::snapshot(size_t buckets) const
{
  return FrameTimeSnapshot{
      .frame = summarize(&FrameSample::frameMs),
      .cpu = summarize(&FrameSample::cpuMs),
      .gpu = summarize(&FrameSample::gpuMs),
      .frameMax = bucketMax(&FrameSample::frameMs, buckets),
      .gpuMax = bucketMax(&FrameSample::gpuMs, buckets),
  };
}
