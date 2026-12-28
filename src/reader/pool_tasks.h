// SPDX-License-Identifier: MIT
// Pool tasks that hold a raw `this` and post their result back with a queued call. The owner must not be destroyed while one is
// still running: invoking a queued call on an object that the GUI thread is deleting is a use after free (it crashed the
// async-build test under CPU load). The owner counts its tasks and its destructor waits for them; a task that already posted its
// result is harmless, because ~QObject removes the posted events.
#pragma once
#include <QThread>
#include <atomic>

namespace abp {

class PoolTasks {
public:
    struct Scope {   // lives inside the pool lambda: the task is over when it goes out of scope (after its last use of the owner)
        explicit Scope(PoolTasks &p) : m_p(&p) {}
        Scope(const Scope &) = delete;
        ~Scope() { m_p->m_n.fetch_sub(1, std::memory_order_acq_rel); }
        PoolTasks *m_p;
    };
    // Call on the GUI thread right before starting the task, and create the Scope as the task's first statement.
    void begin() { m_n.fetch_add(1, std::memory_order_acq_rel); }
    void waitIdle() const { while (m_n.load(std::memory_order_acquire) > 0) QThread::msleep(1); }

private:
    std::atomic<int> m_n{0};
};

} // namespace abp
