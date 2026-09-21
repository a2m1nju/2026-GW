#pragma once

#include <chrono>

// Lightweight CPU-side frame profiler. RecordDrawCall is invoked immediately
// before each glDraw* submission.
class PerformanceProfiler
{
  public:
    static PerformanceProfiler& Get();

    void BeginFrame();
    void RecordDrawCall();
    void EndFrame();

  private:
    PerformanceProfiler();

    using Clock = std::chrono::steady_clock;
    Clock::time_point m_LastReportTime;
    unsigned int m_CurrentDrawCalls = 0;
    unsigned int m_AccumulatedDrawCalls = 0;
    unsigned int m_AccumulatedFrames = 0;
};
