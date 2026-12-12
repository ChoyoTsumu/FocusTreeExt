#include "EffectQueue.h"

EffectQueue& EffectQueue::Instance()
{
    static EffectQueue inst;
    return inst;
}

void EffectQueue::PushGiveSuperWeapon(const std::string& superWeaponId)
{
    if (superWeaponId.empty())
        return;

    std::lock_guard<std::mutex> lock(m_mutex);
    m_superWeapons.push_back(superWeaponId);
}

bool EffectQueue::Pop(std::string& superWeaponId)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_superWeapons.empty())
        return false;

    superWeaponId = m_superWeapons.front();
    m_superWeapons.pop_front();
    return true;
}
