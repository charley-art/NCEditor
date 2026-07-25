#pragma once

#include <QObject>

class WorkspaceTaskGate;

enum class HeavyTaskType {
    None,
    Load,
    Save,
    Search,
    Compaction
};

class HeavyTaskToken {
public:
    HeavyTaskToken() = default;
    HeavyTaskToken(const HeavyTaskToken&) = delete;
    HeavyTaskToken& operator=(const HeavyTaskToken&) = delete;
    HeavyTaskToken(HeavyTaskToken&& other) noexcept;
    HeavyTaskToken& operator=(HeavyTaskToken&& other) noexcept;
    ~HeavyTaskToken();

    bool isValid() const;
    HeavyTaskType type() const;
    void release();

private:
    friend class WorkspaceTaskGate;
    HeavyTaskToken(WorkspaceTaskGate* gate,
                   const void* owner,
                   HeavyTaskType type,
                   quint64 generation);

    WorkspaceTaskGate* m_gate = nullptr;
    const void* m_owner = nullptr;
    HeavyTaskType m_type = HeavyTaskType::None;
    quint64 m_generation = 0;
};

class WorkspaceTaskGate : public QObject {
    Q_OBJECT

public:
    explicit WorkspaceTaskGate(QObject* parent = nullptr);

    HeavyTaskToken tryAcquire(const void* owner, HeavyTaskType type);
    bool isBusy() const;
    HeavyTaskType activeType() const;
    bool isOwnedBy(const void* owner, HeavyTaskType type) const;

signals:
    void busyChanged();

private:
    friend class HeavyTaskToken;
    void release(const void* owner, quint64 generation);

    const void* m_owner = nullptr;
    HeavyTaskType m_type = HeavyTaskType::None;
    quint64 m_generation = 0;
};
