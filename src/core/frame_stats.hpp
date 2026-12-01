#ifndef FRAME_STATS_HPP
#define FRAME_STATS_HPP

#include <cstddef>
#include <deque>
#include <vector>

constexpr double FRAME_HISTORY_SECONDS = 5.0;

struct FrameSample
{
  double time = 0.0;
  float frameMs = 0.0f;
  float cpuMs = 0.0f;
  float gpuMs = 0.0f;
};

struct FrameSummary
{
  float medianMs = 0.0f;
  float p99Ms = 0.0f;
  float worstMs = 0.0f;
};

struct FrameTimeSnapshot
{
  FrameSummary frame;
  FrameSummary cpu;
  FrameSummary gpu;
  std::vector<float> frameMax;
  std::vector<float> gpuMax;
};

FrameSummary summarizeFrameTimes(std::vector<float> values);

class FrameTimeHistory
{
private:
  double windowSeconds;
  std::deque<FrameSample> samples;

public:
  explicit FrameTimeHistory(double windowSeconds);

  void push(const FrameSample &sample);
  std::vector<float> values(float FrameSample::*member) const;
  FrameSummary summarize(float FrameSample::*member) const;
  std::vector<float> bucketMax(float FrameSample::*member, size_t buckets) const;
  FrameTimeSnapshot snapshot(size_t buckets) const;
  size_t size() const { return samples.size(); }
};

#endif // FRAME_STATS_HPP
