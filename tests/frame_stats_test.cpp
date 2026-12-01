#include <doctest.h>
#include <core/frame_stats.hpp>

TEST_CASE("an empty frame time list summarizes to zero")
{
  const FrameSummary summary = summarizeFrameTimes({});

  CHECK(summary.medianMs == 0.0f);
  CHECK(summary.p99Ms == 0.0f);
  CHECK(summary.worstMs == 0.0f);
}

TEST_CASE("frame time summaries use nearest-rank percentiles and keep the worst frame")
{
  std::vector<float> values;

  for (int i = 100; i >= 1; i--)
    values.push_back(static_cast<float>(i));

  const FrameSummary summary = summarizeFrameTimes(values);

  CHECK(summary.medianMs == 50.0f);
  CHECK(summary.p99Ms == 99.0f);
  CHECK(summary.worstMs == 100.0f);
}

TEST_CASE("a single spike shows up as the worst frame but not as the median")
{
  std::vector<float> values(200, 4.0f);
  values[57] = 80.0f;

  const FrameSummary summary = summarizeFrameTimes(values);

  CHECK(summary.medianMs == 4.0f);
  CHECK(summary.worstMs == 80.0f);
}

TEST_CASE("the frame time history drops samples older than its window")
{
  FrameTimeHistory history(5.0);

  history.push({.time = 0.0, .frameMs = 100.0f});
  history.push({.time = 3.0, .frameMs = 10.0f});
  history.push({.time = 5.0, .frameMs = 20.0f});

  CHECK(history.size() == 3);
  CHECK(history.summarize(&FrameSample::frameMs).worstMs == 100.0f);

  history.push({.time = 5.5, .frameMs = 30.0f});

  CHECK(history.size() == 3);
  CHECK(history.summarize(&FrameSample::frameMs).worstMs == 30.0f);
  CHECK(history.values(&FrameSample::frameMs) == std::vector<float>{10.0f, 20.0f, 30.0f});
}

TEST_CASE("the frame time graph keeps the worst frame of each time bucket")
{
  FrameTimeHistory history(4.0);

  for (int i = 0; i <= 400; i++)
    history.push({.time = i * 0.01, .frameMs = 2.0f, .gpuMs = 1.0f});

  history.push({.time = 4.005, .frameMs = 50.0f, .gpuMs = 1.0f});

  const FrameTimeSnapshot snapshot = history.snapshot(4);

  REQUIRE(snapshot.frameMax.size() == 4);
  CHECK(snapshot.frameMax[0] == 2.0f);
  CHECK(snapshot.frameMax[1] == 2.0f);
  CHECK(snapshot.frameMax[2] == 2.0f);
  CHECK(snapshot.frameMax[3] == 50.0f);
  CHECK(snapshot.gpuMax == std::vector<float>(4, 1.0f));
  CHECK(snapshot.frame.medianMs == 2.0f);
  CHECK(snapshot.frame.worstMs == 50.0f);
}

TEST_CASE("an empty frame time graph is flat")
{
  const FrameTimeHistory history(5.0);

  CHECK(history.bucketMax(&FrameSample::frameMs, 3) == std::vector<float>(3, 0.0f));
}
