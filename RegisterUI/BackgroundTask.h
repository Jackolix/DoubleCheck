#pragma once

// Work that must not block the screen: requests to the server and commands to
// a YubiKey. The job runs on its own thread; the UI asks every frame whether
// it has finished.
//
// A task can be abandoned (the user went back, or left for the desktop). Its
// thread then finishes on its own and the result is dropped. WinMain ends the
// process without waiting for such threads (BackgroundWork::Active).

#include <atomic>
#include <memory>
#include <thread>
#include <utility>

namespace BackgroundWork {

inline std::atomic<int>& Counter() {
    static std::atomic<int> count{0};
    return count;
}

// Number of jobs whose thread is still running.
inline int Active() {
    return Counter().load();
}

} // namespace BackgroundWork

// What a running job shares with the UI.
struct TaskContext {
    std::atomic<bool> cancel{false};    // the result is no longer wanted; stop when convenient
    std::atomic<int> progress{0};       // the step the job is at
    std::atomic<bool> attention{false}; // the job waits for the user (a touch on the key)
};

template <typename T>
class BackgroundTask {
public:
    // job: T(TaskContext&)
    template <typename Fn>
    void Start(Fn job) {
        Abandon();
        std::shared_ptr<Shared> shared = std::make_shared<Shared>();
        m_shared = shared;
        ++BackgroundWork::Counter();
        std::thread([shared, job]() mutable {
            shared->result = job(shared->context);
            shared->done = true;
            --BackgroundWork::Counter();
        }).detach();
    }

    bool Running() const { return m_shared && !m_shared->done; }

    // True once, when the job has finished; the task is idle afterwards.
    bool TryTake(T& out) {
        if (!m_shared || !m_shared->done) return false;
        out = std::move(m_shared->result);
        m_shared.reset();
        return true;
    }

    // Asks the job to stop; its result still arrives.
    void Cancel() {
        if (m_shared) m_shared->context.cancel = true;
    }

    // Asks the job to stop; the task is idle afterwards and the result is dropped.
    void Abandon() {
        if (m_shared) {
            m_shared->context.cancel = true;
            m_shared.reset();
        }
    }

    int Progress() const { return m_shared ? m_shared->context.progress.load() : 0; }
    bool NeedsAttention() const { return m_shared && m_shared->context.attention.load(); }

private:
    struct Shared {
        TaskContext context;
        std::atomic<bool> done{false};
        T result{};
    };
    std::shared_ptr<Shared> m_shared;
};
