//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAVIGATION_BUILD_WORKER_H
#define SR_ENGINE_NAVIGATION_NAVIGATION_BUILD_WORKER_H

#include <Engine/stdInclude.h>

#include <Navigation/NavTileBuilder.h>

#include <Utils/Types/Thread.h>

namespace SR_CORE_NS {
    struct NavigationBuildJob {
        uint32_t agentType = 0;
        int32_t tileX = 0;
        int32_t tileZ = 0;
        /// NavigationRegion::GetTileRevision на момент снимка геометрии
        uint64_t revision = 0;
        /// поколение региона: результат для пересозданного региона выбрасывается
        uint64_t generation = 0;
        SR_NAVIGATION_NS::NavTileBuildConfig config;
        SR_NAVIGATION_NS::NavTileInput input;
    };

    struct NavigationBuildResult {
        uint32_t agentType = 0;
        int32_t tileX = 0;
        int32_t tileZ = 0;
        uint64_t revision = 0;
        uint64_t generation = 0;
        bool isSuccess = false;
        float_t buildTimeMs = 0.f;
        SR_NAVIGATION_NS::NavTileData data;
    };

    /// Поток "Navigation builder": собирает тайлы по очереди заданий. Без SR_THREADS_ALLOWED задание собирается сразу в Push
    class NavigationBuildWorker : public SR_UTILS_NS::NonCopyable {
    public:
        ~NavigationBuildWorker() override;

    public:
        void Push(NavigationBuildJob&& job);
        /// Убирает из очереди ещё не начатые задания удалённого региона
        void Cancel(uint64_t generation);
        /// Забирает готовые результаты, не больше maxCount
        void TakeResults(SR_UTILS_NS::Vector<NavigationBuildResult>& results, uint32_t maxCount);
        /// Задания в очереди и в работе
        SR_NODISCARD uint32_t GetPendingCount() const;
        /// Ждёт задание в работе, выбрасывает очередь и результаты, останавливает поток; следующий Push создаёт его снова
        void Stop();

    private:
        bool Step();
        static void Build(NavigationBuildJob& job, NavigationBuildResult& result);

    private:
        SR_HTYPES_NS::Thread::Ptr m_pThread = nullptr;
        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        SR_UTILS_NS::Vector<NavigationBuildJob> m_jobs;
        SR_UTILS_NS::Vector<NavigationBuildResult> m_results;
        uint32_t m_inFlight = 0;
        bool m_isStop = false;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAVIGATION_BUILD_WORKER_H
