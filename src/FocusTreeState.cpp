#include "FocusTreeState.h"
#include "FocusTreeData.h"
#include "Log.h"

#include <windows.h>

FocusTreeState& FocusTreeState::Instance()
{
    static FocusTreeState inst;
    return inst;
}

bool FocusTreeState::IsCompleted(const std::string& nodeId) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_completed.count(nodeId) != 0;
}

void FocusTreeState::MarkCompleted(const std::string& nodeId)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_completed.insert(nodeId);
    m_startFrames.erase(nodeId);
    m_durations.erase(nodeId);
}

void FocusTreeState::StartProgress(const std::string& nodeId, int totalFrames, int currentFrame)
{
    if (totalFrames <= 0)
    {
        MarkCompleted(nodeId);
        return;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    m_startFrames[nodeId] = currentFrame;
    m_durations[nodeId] = totalFrames;

    Log("FocusTreeState: start progress '%s' (%d frames)", nodeId.c_str(), totalFrames);
}

bool FocusTreeState::IsInProgress(const std::string& nodeId) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_startFrames.count(nodeId) != 0;
}

bool FocusTreeState::HasAnyInProgress() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return !m_startFrames.empty();
}

int FocusTreeState::GetEffectiveFrame(int currentFrame) const
{
    int effective = currentFrame - m_pauseTotalFrames;

    // 暂停中：时间冻结在暂停那一刻
    if (m_paused)
        effective = m_pauseStartFrame - m_pauseTotalFrames;

    return effective;
}

void FocusTreeState::PauseProgress(int currentFrame)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    if (m_paused || m_startFrames.empty())
        return;

    m_paused = true;
    m_pauseStartFrame = currentFrame;

    Log("FocusTreeState: progress paused");
}

void FocusTreeState::ResumeProgress(int currentFrame)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    if (!m_paused)
        return;

    m_paused = false;
    m_pauseTotalFrames += currentFrame - m_pauseStartFrame;

    Log("FocusTreeState: progress resumed (paused %d frames)",
        currentFrame - m_pauseStartFrame);
}

bool FocusTreeState::IsPaused() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_paused;
}

void FocusTreeState::CancelProgress(const std::string& nodeId)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    m_startFrames.erase(nodeId);
    m_durations.erase(nodeId);

    // 没有进行中的国策了，清掉暂停状态
    if (m_startFrames.empty())
    {
        m_paused = false;
        m_pauseStartFrame = 0;
        m_pauseTotalFrames = 0;
    }

    Log("FocusTreeState: cancelled '%s' (progress reset)", nodeId.c_str());
}

void FocusTreeState::SwitchProgress(const std::string& newNodeId, int totalFrames, int currentFrame)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    // 不继承进度：切换后新国策从 0 开始
    m_startFrames.clear();
    m_durations.clear();
    m_paused = false;
    m_pauseStartFrame = 0;
    m_pauseTotalFrames = 0;

    m_startFrames[newNodeId] = currentFrame;
    m_durations[newNodeId] = totalFrames;

    Log("FocusTreeState: switched to '%s' (progress reset)", newNodeId.c_str());
}

int FocusTreeState::GetProgressPercent(const std::string& nodeId, int currentFrame) const
{
    std::lock_guard<std::mutex> lock(m_mutex);

    auto itStart = m_startFrames.find(nodeId);
    auto itDur = m_durations.find(nodeId);
    if (itStart == m_startFrames.end() || itDur == m_durations.end() || itDur->second <= 0)
        return 0;

    int elapsed = GetEffectiveFrame(currentFrame) - itStart->second;
    if (elapsed <= 0)
        return 0;

    int pct = (int)((long long)elapsed * 100 / itDur->second);
    if (pct > 100) pct = 100;
    return pct;
}

std::vector<std::string> FocusTreeState::UpdateProgress(int currentFrame)
{
    std::vector<std::string> done;
    std::lock_guard<std::mutex> lock(m_mutex);

    for (auto it = m_startFrames.begin(); it != m_startFrames.end();)
    {
        // 必须拷贝：erase 之后 it->first 的引用会失效
        std::string id = it->first;
        int duration = 0;

        auto itDur = m_durations.find(id);
        if (itDur != m_durations.end())
            duration = itDur->second;

        int elapsed = GetEffectiveFrame(currentFrame) - it->second;
        if (duration > 0 && elapsed >= duration)
        {
            m_completed.insert(id);
            m_durations.erase(id);
            it = m_startFrames.erase(it);
            done.push_back(id);
            Log("FocusTreeState: progress complete '%s'", id.c_str());
        }
        else
        {
            ++it;
        }
    }

    return done;
}

void FocusTreeState::Reset()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_completed.clear();
    m_startFrames.clear();
    m_durations.clear();
    m_paused = false;
    m_pauseStartFrame = 0;
    m_pauseTotalFrames = 0;

    Log("FocusTreeState: reset");
}

bool FocusTreeState::IsPrerequisiteMet(const std::string& nodeId) const
{
    const FocusNode* node = FocusTreeData::Instance().FindNode(nodeId);
    if (!node)
        return false;

    for (const auto& p : node->prerequisites)
    {
        if (!IsCompleted(p))
            return false;
    }

    return true;
}

bool FocusTreeState::IsBlockedByOpposite(const std::string& nodeId) const
{
    const FocusNode* node = FocusTreeData::Instance().FindNode(nodeId);
    if (!node)
        return false;

    for (const auto& opp : node->opposites)
    {
        if (IsCompleted(opp))
            return true;
    }

    return false;
}
