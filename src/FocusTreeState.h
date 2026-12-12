#pragma once
#include <string>
#include <set>
#include <map>
#include <vector>
#include <mutex>

// 国策完成状态 + 进度管理（只存内存）
class FocusTreeState
{
public:
    static FocusTreeState& Instance();

    bool IsCompleted(const std::string& nodeId) const;
    void MarkCompleted(const std::string& nodeId);

    // 开始一个需要时间的国策
    // totalFrames: 完成所需游戏帧数；currentFrame: 当前游戏帧
    void StartProgress(const std::string& nodeId, int totalFrames, int currentFrame);

    bool IsInProgress(const std::string& nodeId) const;

    // 是否有任意国策正在进行（用于“同时只能点一个”）
    bool HasAnyInProgress() const;

    // 暂停 / 取消暂停进行中的国策进度
    void PauseProgress(int currentFrame);
    void ResumeProgress(int currentFrame);
    bool IsPaused() const;

    // 撤销进行中的国策：进度归零、移除进行状态（之后可选互斥国策）
    void CancelProgress(const std::string& nodeId);

    // HOI4 式切换：放弃当前国策，保留最多 10 秒进度继承到新国策
    void SwitchProgress(const std::string& newNodeId, int totalFrames, int currentFrame);

    // 返回 0-100 的完成百分比
    int GetProgressPercent(const std::string& nodeId, int currentFrame) const;

    // 推进所有进行中的国策，返回本帧刚刚完成的国策 ID
    std::vector<std::string> UpdateProgress(int currentFrame);

    // 清空本局进度
    void Reset();

    // 前置是否满足（所有前置都已完成；无前置时视为满足）
    bool IsPrerequisiteMet(const std::string& nodeId) const;

    // 是否被对立国策阻止（Opposite 列表里任一已完成）
    bool IsBlockedByOpposite(const std::string& nodeId) const;

private:
    FocusTreeState() = default;

    // 调用者需持锁：把当前帧换算成“扣除暂停时间”后的有效帧
    int GetEffectiveFrame(int currentFrame) const;

    mutable std::mutex m_mutex;
    std::set<std::string> m_completed;

    // 进行中的国策：id -> 开始帧
    std::map<std::string, int> m_startFrames;
    // 进行中的国策：id -> 总帧数
    std::map<std::string, int> m_durations;

    // 暂停状态
    bool m_paused = false;
    int  m_pauseStartFrame = 0;
    int  m_pauseTotalFrames = 0;
};
