#include "stdafx.h"
#include "PerformanceProfiler.h"

#include <iomanip>
#include <iostream>

PerformanceProfiler& PerformanceProfiler::Get()
{
    static PerformanceProfiler instance;
    return instance;
}

PerformanceProfiler::PerformanceProfiler() : m_LastReportTime(Clock::now()) {}

void PerformanceProfiler::BeginFrame()
{
    m_CurrentDrawCalls = 0;
}

void PerformanceProfiler::RecordDrawCall()
{
    ++m_CurrentDrawCalls;
}

void PerformanceProfiler::EndFrame()
{
    ++m_AccumulatedFrames;
    m_AccumulatedDrawCalls += m_CurrentDrawCalls;

    const Clock::time_point now = Clock::now();
    const std::chrono::duration<double> elapsed = now - m_LastReportTime;
    if (elapsed.count() < 1.0)
        return;

    const double fps = static_cast<double>(m_AccumulatedFrames) / elapsed.count();
    const double averageDrawCalls = static_cast<double>(m_AccumulatedDrawCalls) / m_AccumulatedFrames;
    std::cout << std::fixed << std::setprecision(1) << "[Profile] FPS: " << fps
              << " | Draw calls/frame: " << averageDrawCalls << " | Last frame: " << m_CurrentDrawCalls << '\n';

    m_LastReportTime = now;
    m_AccumulatedFrames = 0;
    m_AccumulatedDrawCalls = 0;
}
