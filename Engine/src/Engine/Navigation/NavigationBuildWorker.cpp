//
// Created by Monika on 24.12.2026.
//

#include <Engine/Navigation/NavigationBuildWorker.h>

namespace SR_CORE_NS {
    NavigationBuildWorker::~NavigationBuildWorker() {
        Stop();
    }

    void NavigationBuildWorker::Cancel(uint64_t generation) {
        std::lock_guard lock(m_mutex);
        for (SR_UTILS_NS::SizeType i = 0; i < m_jobs.size();) {
            if (m_jobs[i].generation == generation) {
                m_jobs.erase(m_jobs.begin() + static_cast<int64_t>(i));
            }
            else {
                ++i;
            }
        }
    }

    void NavigationBuildWorker::Push(NavigationBuildJob&& job) {
    #ifdef SR_THREADS_ALLOWED
        if (!m_pThread) {
            m_isStop = false;
            if (!SR_HTYPES_NS::Thread::Factory::Instance().Create(m_pThread, "Navigation builder", &NavigationBuildWorker::Step, this)) {
                SR_ERROR("NavigationBuildWorker::Push() : failed to create thread!");
                m_pThread = nullptr;
            }
        }

        if (m_pThread) {
            std::lock_guard lock(m_mutex);
            m_jobs.emplace_back(std::move(job));
            m_condition.notify_all();
            return;
        }
    #endif

        NavigationBuildResult result;
        Build(job, result);

        std::lock_guard lock(m_mutex);
        m_results.emplace_back(std::move(result));
    }

    void NavigationBuildWorker::TakeResults(SR_UTILS_NS::Vector<NavigationBuildResult>& results, uint32_t maxCount) {
        std::lock_guard lock(m_mutex);

        const auto count = static_cast<SR_UTILS_NS::SizeType>(SR_MIN(static_cast<SR_UTILS_NS::SizeType>(maxCount), m_results.size()));
        for (SR_UTILS_NS::SizeType i = 0; i < count; ++i) {
            results.emplace_back(std::move(m_results[i]));
        }

        m_results.erase(m_results.begin(), m_results.begin() + count);
    }

    uint32_t NavigationBuildWorker::GetPendingCount() const {
        std::lock_guard lock(m_mutex);
        return static_cast<uint32_t>(m_jobs.size()) + m_inFlight;
    }

    void NavigationBuildWorker::Stop() {
        {
            std::lock_guard lock(m_mutex);
            m_isStop = true;
            m_jobs.clear();
            m_condition.notify_all();
        }

        if (m_pThread) {
            m_pThread->TryJoin();
            m_pThread->Free();
            m_pThread = nullptr;
        }

        std::lock_guard lock(m_mutex);
        m_results.clear();
        m_inFlight = 0;
    }

    bool NavigationBuildWorker::Step() {
        NavigationBuildJob job;

        {
            std::unique_lock lock(m_mutex);
            m_condition.wait(lock, [this]() {
                return !m_jobs.empty() || m_isStop;
            });

            if (m_isStop) {
                return false;
            }

            job = std::move(m_jobs.front());
            m_jobs.erase(m_jobs.begin());
            ++m_inFlight;
        }

        NavigationBuildResult result;
        Build(job, result);

        std::lock_guard lock(m_mutex);
        --m_inFlight;
        if (!m_isStop) {
            m_results.emplace_back(std::move(result));
        }

        return true;
    }

    void NavigationBuildWorker::Build(NavigationBuildJob& job, NavigationBuildResult& result) {
        SR_TRACY_ZONE;

        const auto startTime = std::chrono::steady_clock::now();

        result.agentType = job.agentType;
        result.tileX = job.tileX;
        result.tileZ = job.tileZ;
        result.revision = job.revision;
        result.generation = job.generation;
        result.isSuccess = SR_NAVIGATION_NS::NavTileBuilder::Build(job.config, job.input, result.data);
        result.buildTimeMs = std::chrono::duration<float_t, std::milli>(std::chrono::steady_clock::now() - startTime).count();
    }
}
