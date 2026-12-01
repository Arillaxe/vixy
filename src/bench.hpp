#ifndef BENCH_HPP
#define BENCH_HPP

#include <core/camera.hpp>
#include <core/frame_stats.hpp>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

struct BenchPhase
{
  const char *name;
  float seconds;
  bool flying;
  bool shadows;
};

constexpr std::array<BenchPhase, 4> BENCH_PHASES = {{
    {"standing, shadows on", 20.0f, false, true},
    {"standing, shadows off", 20.0f, false, false},
    {"flying, shadows on", 20.0f, true, true},
    {"flying, shadows off", 20.0f, true, false},
}};

constexpr float BENCH_PHASE_WARMUP_SECONDS = 1.0f;
constexpr float BENCH_SETTLE_SECONDS = 3.0f;
constexpr float BENCH_SETTLE_TIMEOUT_SECONDS = 120.0f;
constexpr float BENCH_FLY_SPEED = 500.0f;
constexpr float BENCH_PITCH = -0.35f;
constexpr glm::vec3 BENCH_START{0.0f, 1000.0f, 0.0f};

class Bench
{
private:
  using Clock = std::chrono::steady_clock;

  std::string outputPath;
  int phase = -1;
  bool finished = false;
  Clock::time_point phaseStart = Clock::now();
  Clock::time_point lastUpdate = Clock::now();
  Clock::time_point lastStreamingChange = Clock::now();
  size_t lastLoadedCount = 0;
  bool settledByTimeout = false;
  float settleSeconds = 0.0f;
  glm::vec3 position = BENCH_START;
  std::vector<float> frameTimes;
  std::vector<float> cpuTimes;
  std::vector<float> gpuTimes;
  std::string report;

  static float seconds(Clock::duration duration) { return std::chrono::duration<float>(duration).count(); }

  void startPhase(int next, Clock::time_point now)
  {
    phase = next;
    phaseStart = now;
    frameTimes.clear();
    cpuTimes.clear();
    gpuTimes.clear();

    if (phase >= static_cast<int>(BENCH_PHASES.size()))
      finish();
  }

  void appendPhaseReport(size_t loadedCount)
  {
    const FrameSummary frame = summarizeFrameTimes(frameTimes);
    const FrameSummary cpu = summarizeFrameTimes(cpuTimes);
    const FrameSummary gpu = summarizeFrameTimes(gpuTimes);
    char line[512];

    std::snprintf(line, sizeof(line), "| %s | %zu | %zu | %.2f | %.2f | %.2f | %.2f | %.2f | %.2f | %.2f |\n", BENCH_PHASES[phase].name, loadedCount, frameTimes.size(), frame.medianMs, frame.p99Ms, frame.worstMs, cpu.medianMs, cpu.worstMs, gpu.medianMs, gpu.worstMs);
    report += line;
  }

  void finish()
  {
    finished = true;

    if (FILE *file = std::fopen(outputPath.c_str(), "w"))
    {
#ifdef NDEBUG
      std::fputs("build: release\n", file);
#else
      std::fputs("build: debug\n", file);
#endif
      std::fprintf(file, "settled: %s after %.1f s\n\n", settledByTimeout ? "timeout" : "yes", settleSeconds);
      std::fputs("| phase | meshes | frames | frame median ms | frame p99 ms | frame worst ms | cpu median ms | cpu worst ms | gpu median ms | gpu worst ms |\n", file);
      std::fputs("|---|---|---|---|---|---|---|---|---|---|\n", file);
      std::fputs(report.c_str(), file);
      std::fclose(file);
    }
  }

public:
  explicit Bench(std::string path) : outputPath(std::move(path)) {}

  static std::optional<Bench> fromEnvironment()
  {
    const char *path = std::getenv("VIXY_BENCH");

    if (!path || !*path)
      return std::nullopt;

    return Bench(path);
  }

  bool isFinished() const { return finished; }
  bool shadowsEnabled() const { return phase < 0 || phase >= static_cast<int>(BENCH_PHASES.size()) || BENCH_PHASES[phase].shadows; }

  void update(Camera &camera, const FrameSample &lastFrame, uint32_t meshQueueSize, size_t loadedCount)
  {
    const Clock::time_point now = Clock::now();
    const float deltaSeconds = seconds(now - lastUpdate);
    lastUpdate = now;

    if (finished)
      return;

    if (phase < 0)
    {
      if (meshQueueSize != 0 || loadedCount != lastLoadedCount)
      {
        lastLoadedCount = loadedCount;
        lastStreamingChange = now;
      }

      const bool settled = seconds(now - lastStreamingChange) >= BENCH_SETTLE_SECONDS && loadedCount > 0;
      settledByTimeout = !settled && seconds(now - phaseStart) >= BENCH_SETTLE_TIMEOUT_SECONDS;

      if (settled || settledByTimeout)
      {
        settleSeconds = seconds(now - phaseStart);
        startPhase(0, now);
      }
    }
    else
    {
      const BenchPhase &current = BENCH_PHASES[phase];
      const float elapsed = seconds(now - phaseStart);

      if (current.flying)
        position.z -= BENCH_FLY_SPEED * deltaSeconds;

      if (elapsed >= BENCH_PHASE_WARMUP_SECONDS && lastFrame.frameMs > 0.0f)
      {
        frameTimes.push_back(lastFrame.frameMs);
        cpuTimes.push_back(lastFrame.cpuMs);
        gpuTimes.push_back(lastFrame.gpuMs);
      }

      if (elapsed >= current.seconds)
      {
        appendPhaseReport(loadedCount);
        startPhase(phase + 1, now);
      }
    }

    camera.position = position;
    camera.rotation = glm::angleAxis(BENCH_PITCH, glm::vec3(1.0f, 0.0f, 0.0f));
  }
};

#endif // BENCH_HPP
