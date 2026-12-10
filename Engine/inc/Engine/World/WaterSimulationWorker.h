//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_SIMULATION_WORKER_H
#define SR_ENGINE_WORLD_WATER_SIMULATION_WORKER_H

#include <Engine/stdInclude.h>

#include <Utils/Types/Function.h>
#include <Utils/Types/Thread.h>

namespace SR_CORE_NS {
    /// Поток "Water simulation": выполняет работу по запросу, поток сцены проверяет или ждёт её конец. Работа может делить
    /// задания между ним и вспомогательными потоками "Water simulation helper" (ParallelFor).
    /// Без SR_THREADS_ALLOWED или без потока работа идёт сразу в Request, а ParallelFor - по порядку
    class WaterSimulationWorker : public SR_UTILS_NS::NonCopyable {
    public:
        ~WaterSimulationWorker() override;

        void SetJob(SR_HTYPES_NS::Function<void()> job) { m_job = std::move(job); }
        /// Запустить работу; прошлая должна быть закончена
        void Request();
        SR_NODISCARD bool IsDone() const;
        void Wait() const;
        /// Ждёт работу в полёте и останавливает потоки; следующий Request создаёт их снова
        void Stop();

        /// Из работы: job(i) для i в [0, count) в этом и вспомогательных потоках; возврат - когда выполнены все
        void ParallelFor(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job);

    private:
        bool Step();
        bool HelperStep(uint32_t helper);
        void StartHelpers();
        void StopHelpers();
        /// Берёт и выполняет задания текущего ParallelFor, пока они есть
        void RunParallelJobs(const SR_HTYPES_NS::Function<void(uint32_t)>& job, uint32_t count);

    private:
        SR_HTYPES_NS::Function<void()> m_job;
        SR_HTYPES_NS::Thread::Ptr m_pThread = nullptr;
        mutable std::mutex m_mutex;
        mutable std::condition_variable m_condition;
        bool m_isRequested = false;
        bool m_isDone = false;
        bool m_isStop = false;

        SR_UTILS_NS::Vector<SR_HTYPES_NS::Thread::Ptr> m_helpers;
        /// Номер ParallelFor, задания которого помощник уже брал
        SR_UTILS_NS::Vector<uint64_t> m_helperGenerations;
        std::mutex m_parallelMutex;
        std::condition_variable m_parallelCondition;
        /// Под m_parallelMutex
        const SR_HTYPES_NS::Function<void(uint32_t)>* m_pParallelJob = nullptr;
        uint32_t m_parallelCount = 0;
        uint64_t m_parallelGeneration = 0;
        /// Помощники, которые ещё берут задания текущего ParallelFor: следующий не начнётся, пока они не вышли
        uint32_t m_activeHelpers = 0;
        bool m_isHelpersStop = false;
        std::atomic<uint32_t> m_parallelNext = 0;
        std::atomic<uint32_t> m_parallelDone = 0;

    };
}

#endif //SR_ENGINE_WORLD_WATER_SIMULATION_WORKER_H
