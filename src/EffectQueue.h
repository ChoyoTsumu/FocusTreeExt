#pragma once
#include <string>
#include <deque>
#include <mutex>

// 待执行效果队列。
// UI 线程只负责入队；游戏主循环 Hook 负责消费，避免在 UI 回调里直接操作游戏对象。
class EffectQueue
{
public:
    static EffectQueue& Instance();

    // 入队“发放超武”
    void PushGiveSuperWeapon(const std::string& superWeaponId);

    // 取出一个待执行项；无内容返回 false
    bool Pop(std::string& superWeaponId);

private:
    EffectQueue() = default;

    std::mutex m_mutex;
    std::deque<std::string> m_superWeapons;
};
