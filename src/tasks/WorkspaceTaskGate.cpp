#include "tasks/WorkspaceTaskGate.h"

#include <utility>

HeavyTaskToken::HeavyTaskToken(WorkspaceTaskGate* gate,
                               const void* owner,
                               HeavyTaskType type,
                               quint64 generation)
    : m_gate(gate)
    , m_owner(owner)
    , m_type(type)
    , m_generation(generation)
{
}

HeavyTaskToken::HeavyTaskToken(HeavyTaskToken&& other) noexcept
{
    *this = std::move(other);
}

HeavyTaskToken& HeavyTaskToken::operator=(HeavyTaskToken&& other) noexcept
{
    if (this != &other) {
        release();
        m_gate = other.m_gate;
        m_owner = other.m_owner;
        m_type = other.m_type;
        m_generation = other.m_generation;
        other.m_gate = nullptr;
        other.m_owner = nullptr;
        other.m_type = HeavyTaskType::None;
        other.m_generation = 0;
    }
    return *this;
}

HeavyTaskToken::~HeavyTaskToken()
{
    release();
}

bool HeavyTaskToken::isValid() const { return m_gate != nullptr; }
HeavyTaskType HeavyTaskToken::type() const { return m_type; }

void HeavyTaskToken::release()
{
    if (!m_gate) {
        return;
    }
    WorkspaceTaskGate* gate = m_gate;
    const void* owner = m_owner;
    const quint64 generation = m_generation;
    m_gate = nullptr;
    m_owner = nullptr;
    m_type = HeavyTaskType::None;
    m_generation = 0;
    gate->release(owner, generation);
}

WorkspaceTaskGate::WorkspaceTaskGate(QObject* parent)
    : QObject(parent)
{
}

HeavyTaskToken WorkspaceTaskGate::tryAcquire(const void* owner,
                                             HeavyTaskType type)
{
    if (!owner || type == HeavyTaskType::None || isBusy()) {
        return {};
    }
    m_owner = owner;
    m_type = type;
    ++m_generation;
    emit busyChanged();
    return HeavyTaskToken(this, owner, type, m_generation);
}

bool WorkspaceTaskGate::isBusy() const { return m_type != HeavyTaskType::None; }
HeavyTaskType WorkspaceTaskGate::activeType() const { return m_type; }

bool WorkspaceTaskGate::isOwnedBy(const void* owner, HeavyTaskType type) const
{
    return m_owner == owner && m_type == type;
}

void WorkspaceTaskGate::release(const void* owner, quint64 generation)
{
    if (owner != m_owner || generation != m_generation) {
        return;
    }
    m_owner = nullptr;
    m_type = HeavyTaskType::None;
    emit busyChanged();
}
