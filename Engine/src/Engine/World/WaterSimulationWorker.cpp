//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterSimulationWorker.h>

namespace SR_CORE_NS {
    /// Потоков на ParallelFor вместе с потоком работы не больше; сцена, рендер и физика держат свои потоки, поэтому воде -
    /// не больше четверти ядер
    static constexpr uint32_t WATER_SIMULATION_MAX_THREADS = 4;

    WaterSimulationWorker::~WaterSimulationWorker() {
        Stop();
    }

    void WaterSimulationWorker::Request() {
    #ifdef SR_THREADS_ALLOWED
        if (!m_pThread) {
            m_isStop = false;
            if (!SR_HTYPES_NS::Thread::Factory::Instance().Create(m_pThread, &WaterSimulationWorker::Step, this)) {
                SR_ERROR("WaterSimulationWorker::Request() : failed to create thread!");
                m_pThread = nullptr;
            }
            else {
                m_pThread->SetName("Water simulation");
                StartHelpers();
            }
        }

        if (m_pThread) {
            std::lock_guard lock(m_mutex);
            m_isRequested = true;
            m_isDone = false;
            m_condition.notify_all();
            return;
        }
    #endif

        if (m_job) {
            m_job();
        }

        std::lock_guard lock(m_mutex);
        m_isDone = true;
    }

    bool WaterSimulationWorker::IsDone() const {
        std::lock_guard lock(m_mutex);
        return m_isDone;
    }

    void WaterSimulationWorker::Wait() const {
        SR_TRACY_ZONE;

        std::unique_lock lock(m_mutex);
        m_condition.wait(lock, [this]() {
            return m_isDone || !m_pThread;
        });
    }

    bool WaterSimulationWorker::Step() {
        {
            std::unique_lock lock(m_mutex);
            m_condition.wait(lock, [this]() {
                return m_isRequested || m_isStop;
            });

            if (m_isStop) {
                return false;
            }

            m_isRequested = false;
        }

        if (m_job) {
            m_job();
        }

        std::lock_guard lock(m_mutex);
        m_isDone = true;
        m_condition.notify_all();
        return true;
    }

    void WaterSimulationWorker::Stop() {
        {
            std::lock_guard lock(m_mutex);
            m_isStop = true;
            m_condition.notify_all();
        }

        if (m_pThread) {
            m_pThread->TryJoin();
            m_pThread->Free();
            m_pThread = nullptr;
        }

        StopHelpers();

        std::lock_guard lock(m_mutex);
        m_isRequested = false;
        m_isDone = false;
    }

    void WaterSimulationWorker::StartHelpers() {
        const uint32_t cores = std::thread::hardware_concurrency();
        const uint32_t threads = std::clamp(cores / 4, 1u, WATER_SIMULATION_MAX_THREADS);
        if (threads <= 1) {
            return;
        }

        /// Помощники читают свои номера с первого шага: массив не должен перевыделяться после их запуска
        m_helperGenerations.resize(threads - 1, m_parallelGeneration);

        for (uint32_t helper = 0; helper + 1 < threads; ++helper) {
            SR_HTYPES_NS::Thread::Ptr pHelper = nullptr;
            if (!SR_HTYPES_NS::Thread::Factory::Instance().Create(pHelper, &WaterSimulationWorker::HelperStep, this, helper)) {
                SR_ERROR("WaterSimulationWorker::StartHelpers() : failed to create thread!");
                break;
            }

            pHelper->SetName("Water simulation helper");
            m_helpers.emplace_back(pHelper);
        }
    }

    void WaterSimulationWorker::StopHelpers() {
        {
            std::lock_guard lock(m_parallelMutex);
            m_isHelpersStop = true;
        }
        m_parallelCondition.notify_all();

        for (auto&& pHelper : m_helpers) {
            pHelper->TryJoin();
            pHelper->Free();
        }
        m_helpers.clear();

        std::lock_guard lock(m_parallelMutex);
        m_helperGenerations.clear();
        m_isHelpersStop = false;
        m_pParallelJob = nullptr;
        m_activeHelpers = 0;
    }

    bool WaterSimulationWorker::HelperStep(uint32_t helper) {
        const SR_HTYPES_NS::Function<void(uint32_t)>* pJob = nullptr;
        uint32_t count = 0;

        {
            std::unique_lock lock(m_parallelMutex);
            m_parallelCondition.wait(lock, [this, helper]() {
                return m_isHelpersStop || m_helperGenerations[helper] != m_parallelGeneration;
            });

            if (m_isHelpersStop) {
                return false;
            }

            m_helperGenerations[helper] = m_parallelGeneration;
            pJob = m_pParallelJob;
            count = m_parallelCount;
            if (!pJob) {
                return true;
            }

            ++m_activeHelpers;
        }

        RunParallelJobs(*pJob, count);

        {
            std::lock_guard lock(m_parallelMutex);
            --m_activeHelpers;
        }
        m_parallelCondition.notify_all();
        return true;
    }

    void WaterSimulationWorker::RunParallelJobs(const SR_HTYPES_NS::Function<void(uint32_t)>& job, uint32_t count) {
        while (true) {
            const uint32_t index = m_parallelNext.fetch_add(1);
            if (index >= count) {
                return;
            }

            job(index);

            if (m_parallelDone.fetch_add(1) + 1 == count) {
                std::lock_guard lock(m_parallelMutex);
                m_parallelCondition.notify_all();
            }
        }
    }

    void WaterSimulationWorker::ParallelFor(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job) {
        if (m_helpers.empty() || count <= 1) {
            for (uint32_t index = 0; index < count; ++index) {
                job(index);
            }
            return;
        }

        {
            std::lock_guard lock(m_parallelMutex);
            m_pParallelJob = &job;
            m_parallelCount = count;
            m_parallelNext.store(0);
            m_parallelDone.store(0);
            ++m_parallelGeneration;
        }
        m_parallelCondition.notify_all();

        RunParallelJobs(job, count);

        std::unique_lock lock(m_parallelMutex);
        m_parallelCondition.wait(lock, [this, count]() {
            return m_parallelDone.load() == count && m_activeHelpers == 0;
        });
        m_pParallelJob = nullptr;
    }
}
