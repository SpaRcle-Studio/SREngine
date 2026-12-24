//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_AGENT_H
#define SR_ENGINE_NAVIGATION_NAV_AGENT_H

#include <Navigation/NavCorridor.h>
#include <Navigation/NavigationSettings.h>

#include <Utils/ECS/Component.h>

namespace SR_PHYSICS_NS {
    class CharacterController;
}

namespace SR_NAVIGATION_NS {
    class NavigationRegion;
    class NavAvoidance;
}

namespace SR_CORE_NS {
    class NavigationSystem;

    SR_ENUM_NS_CLASS_T(NavAgentStatus, uint8_t,
        Idle,
        Moving,
        Arrived,
        /// цель недостижима: агент идёт или дошёл до ближайшей к ней точки
        Partial,
        NoPath,
        /// под агентом ещё нет сетки (или он вне её дальше snapDistance)
        WaitingForNavMesh,
        /// в сцене нет NavigationSystem или ни один режим агента не поддерживается
        Unavailable
    )

    /// Способ передвижения агента - тип агента из настроек навигации со своей скоростью и ценой
    struct NavAgentMode : public SR_UTILS_NS::Serializable {
        SR_STRUCT()

        /// @property @tooltip(Тип агента из настроек навигации)
        SR_UTILS_NS::StringAtom agentType = "Default";
        /// @property @range(0.f, 100.f) @tooltip(Скорость, м/с)
        float_t speed = 3.5f;
        /// @property @range(0.f, 100.f) @tooltip(Множитель стоимости пути: время пути умножается на него)
        float_t costMultiplier = 1.f;
        /// @property @range(0.f, 1000.f) @tooltip(Добавка к стоимости, если агент сейчас в другом режиме, с)
        float_t transitionCost = 0.f;
        /// @property
        bool isEnabled = true;
    };

    /// Цель агента в системе отсчёта сети (NetworkObject::SceneToFrame): по ней новый владелец продолжает путь
    struct NavAgentNetworkTarget : public SR_UTILS_NS::Serializable {
        SR_STRUCT()

        /// @property
        SR_UTILS_NS::StringAtom frame;
        /// @property
        double_t x = 0.0;
        /// @property
        double_t y = 0.0;
        /// @property
        double_t z = 0.0;
        /// @property
        int32_t forcedMode = -1;
        /// Бит i - включён режим i, режимы после 32-го не передаются
        /// @property
        uint32_t enabledModes = 0xFFFFFFFF;
        /// @property
        bool hasDestination = false;
    };

    /// Агент навигации: ищет путь в одном из своих режимов, ведёт объект по коридору и обходит других агентов и
    /// CharacterController сцены. С CharacterController на объекте двигает его сам (с гравитацией по «вверх» навигации),
    /// без него только считает желаемую скорость (GetDesiredVelocity) для скрипта.
    /// Путь ищется в каждом включённом режиме с готовой сеткой, берётся самый дешёвый: время пути по стоимости областей,
    /// умноженное на costMultiplier, плюс transitionCost для смены режима. Полный путь всегда лучше частичного.
    /// Шаг агентов делает NavigationSystem сцены, только в игре.
    /// С NetworkObject на том же объекте агента считает только владелец (NetworkObject::IsMine), у остальных трансформ
    /// приходит репликацией, а статус, режим и цель - реплицируемыми свойствами; события получает только владелец.
    /// Новый владелец ищет путь к полученной цели сам. Цель, режимы и Stop задаёт владелец: у остальных они
    /// заменятся следующим изменением владельца
    /// @category(World)
    class NavAgent : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        friend class NavigationSystem;
        SR_CLASS()
    public:
        ~NavAgent() override;

        void Update(float_t dt) override;
        void OnEnable() override;
        void OnDisable() override;
        void OnDestroy() override;
        void OnOriginShifted(const SR_MATH_NS::FVector3& delta) override;

        /// @method
        void SetDestination(const SR_MATH_NS::FVector3& destination);
        /// Цель с заданным режимом (индекс в modes) без выбора по стоимости
        /// @method
        void SetDestinationWithMode(const SR_MATH_NS::FVector3& destination, int32_t mode);
        /// @method
        void Stop();
        /// Переносит объект в точку и сбрасывает путь; цель остаётся
        /// @method
        void Warp(const SR_MATH_NS::FVector3& position);
        /// @method
        void SetModeEnabled(int32_t mode, bool isEnabled);

        /// @method @evaluate
        SR_NODISCARD NavAgentStatus GetStatus() const noexcept { return m_status; }
        /// @method @evaluate
        SR_NODISCARD bool HasDestination() const noexcept { return m_hasDestination; }
        /// @method @evaluate
        SR_NODISCARD SR_MATH_NS::FVector3 GetDestination() const noexcept { return m_destination; }
        /// Мировая скорость по пути с обходом соседей
        /// @method @evaluate
        SR_NODISCARD SR_MATH_NS::FVector3 GetDesiredVelocity() const noexcept { return m_worldVelocity; }
        /// Расстояние по пути до цели, по прямым отрезкам ближайших углов; -1 - пути нет
        /// @method @evaluate
        SR_NODISCARD float_t GetRemainingDistance() const noexcept { return m_remainingDistance; }
        /// Индекс режима в modes; -1 - режима нет
        /// @method @evaluate
        SR_NODISCARD int32_t GetCurrentMode() const noexcept { return m_currentMode; }
        /// Агента считает этот процесс: на объекте нет NetworkObject или он свой
        /// @method @evaluate
        SR_NODISCARD bool IsSimulated() const;

        /// Агент на связи (NavLink): с autoTraverseLinks проходит её сам, иначе стоит до CompleteLink
        /// @method @evaluate
        SR_NODISCARD bool IsOnLink() const noexcept { return m_isOnLink; }
        /// Концы текущей связи в мировых координатах, по направлению движения
        /// @method @evaluate
        SR_NODISCARD SR_MATH_NS::FVector3 GetLinkStart() const noexcept { return m_linkStart; }
        /// @method @evaluate
        SR_NODISCARD SR_MATH_NS::FVector3 GetLinkEnd() const noexcept { return m_linkEnd; }
        /// Связь пройдена: агент, которого скрипт не довёл до конца связи, переносится в него
        /// @method
        void CompleteLink();

    private:
        struct NeighborInfo {
            SR_MATH_NS::FVector3 position;
            SR_MATH_NS::FVector3 velocity;
            SR_MATH_NS::FVector3 desiredVelocity;
            float_t radius = 0.f;
            float_t priority = 0.f;
            const void* pOwner = nullptr;
        };

        /// Шаги NavigationSystem: смена владельца (false - агента считает другой участник), путь и желаемая скорость,
        /// скорость с обходом, движение
        bool UpdateSimulation(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation);
        void UpdatePath(NavigationSystem& system, SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation, float_t dt);
        void UpdateVelocity(SR_NAVIGATION_NS::NavAvoidance& avoidance, const SR_UTILS_NS::Vector<NeighborInfo>& neighbors, float_t dt);
        void ApplyMovement(const NavigationSystem& system, const SR_NAVIGATION_NS::NavigationRegion& region, float_t dt);

        SR_NODISCARD SR_PHYSICS_NS::CharacterController* GetController() const;
        SR_NODISCARD SR_MATH_NS::FVector3 GetFootPosition(const SR_MATH_NS::FVector3& up) const;
        SR_NODISCARD float_t GetRadius(const SR_NAVIGATION_NS::NavigationRegion& region) const;
        SR_NODISCARD float_t GetSpeed() const;
        SR_NODISCARD NeighborInfo GetNeighborInfo() const;

        void ResolveModes(const SR_NAVIGATION_NS::NavigationRegion& region);
        SR_NODISCARD bool IsModeUsable(int32_t mode) const;
        void ResetNavigation();
        void CancelRequest(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation);
        void StartSelection(SR_NAVIGATION_NS::NavigationRegion& region);
        void StartNextCandidate(SR_NAVIGATION_NS::NavigationRegion& region);
        void ProcessRequest(SR_NAVIGATION_NS::NavigationRegion& region);
        void FinishSelection(SR_NAVIGATION_NS::NavigationRegion& region);
        /// isSearching - ищется новый путь: агент идёт по старому коридору, но не прибывает и не входит на связь
        void UpdateSteering(const SR_NAVIGATION_NS::NavigationRegion& region, bool isSearching);
        void BeginLink(const SR_NAVIGATION_NS::NavigationRegion& region, const SR_NAVIGATION_NS::NavCorner& corner);
        void UpdateLink(const NavigationSystem& system, float_t dt);
        void FinishLink();
        /// Трансформ - так, чтобы ноги (GetFootPosition) были в точке
        void SetFootPosition(const SR_MATH_NS::FVector3& foot, const SR_MATH_NS::FVector3& up);
        void SetStatus(NavAgentStatus status);
        void UpdateNetworkTarget();
        void ApplyNetworkTarget();
        /// Событие навигации компонентам объекта
        void Notify(void (SR_UTILS_NS::Component::*pCallback)());

        void Register();
        void Unregister();

    private:
        /// @property
        SR_UTILS_NS::Vector<NavAgentMode> m_modes = { NavAgentMode() };
        /// @property @range(0.f, 1000.f) @tooltip(Ускорение, м/с²)
        float_t m_acceleration = 8.f;
        /// @property @range(0.f, 3600.f) @tooltip(Скорость поворота объекта к направлению движения, градусы/с; 0 - не поворачивать)
        float_t m_angularSpeed = 360.f;
        /// @property @range(0.f, 100.f) @tooltip(Цель достигнута на этом расстоянии, м)
        float_t m_stoppingDistance = 0.3f;
        /// @property @tooltip(Перестраивать путь, когда сетка под ним изменилась, и повторять поиск, пока пути к цели нет)
        bool m_autoRepath = true;
        /// @property @range(0.f, 1.f) @tooltip(Агент не уступает дорогу агентам с меньшим приоритетом)
        float_t m_avoidancePriority = 0.5f;
        /// @property @range(0.f, 100.f) @tooltip(Агент вне сетки ищет ближайшую точку сетки в этом радиусе, м)
        float_t m_snapDistance = 2.f;
        /// @property @range(0.f, 100.f) @tooltip(Ускорение свободного падения для CharacterController, м/с²)
        float_t m_gravity = 9.81f;
        /// @property @tooltip(Агент проходит связи сам, по прямой со скоростью режима; выключено - ждёт CompleteLink от скрипта)
        bool m_autoTraverseLinks = true;

        /// @property @readOnly @dontSave @replicated
        NavAgentStatus m_status = NavAgentStatus::Idle;
        /// @property @readOnly @dontSave @replicated
        int32_t m_currentMode = -1;
        /// @property @readOnly @dontSave
        float_t m_remainingDistance = -1.f;
        /// @property @hidden @dontSave @replicated
        NavAgentNetworkTarget m_networkTarget;

    private:
        SR_NAVIGATION_NS::NavCorridor m_corridor;
        SR_UTILS_NS::Vector<int32_t> m_modeAgentTypes;
        SR_UTILS_NS::Vector<uint32_t> m_candidates;
        std::array<SR_NAVIGATION_NS::NavCorner, 4> m_corners;
        uint32_t m_cornerCount = 0;

        SR_WORLD_NS::Scene* m_pRegisteredScene = nullptr;
        SR_MATH_NS::FVector3 m_destination;
        /// координаты региона
        SR_MATH_NS::FVector3 m_position;
        SR_MATH_NS::FVector3 m_velocity;
        SR_MATH_NS::FVector3 m_desiredVelocity;
        SR_MATH_NS::FVector3 m_worldVelocity;
        float_t m_verticalSpeed = 0.f;
        float_t m_radius = 0.4f;
        /// концы связи и положение ног агента в её начале, мировые
        SR_MATH_NS::FVector3 m_linkStart;
        SR_MATH_NS::FVector3 m_linkEnd;
        SR_MATH_NS::FVector3 m_linkFrom;
        float_t m_linkDistance = 0.f;
        float_t m_retryTimer = 0.f;

        uint64_t m_generation = 0;
        uint32_t m_requestId = 0;
        int32_t m_requestMode = -1;
        int32_t m_forcedMode = -1;
        int32_t m_corridorMode = -1;
        uint32_t m_candidateIndex = 0;
        uint32_t m_bestRequestId = 0;
        int32_t m_bestMode = -1;
        float_t m_bestCost = 0.f;
        float_t m_bestEndDistance = 0.f;
        SR_NAVIGATION_NS::NavPathStatus m_bestStatus = SR_NAVIGATION_NS::NavPathStatus::NotFound;
        SR_NAVIGATION_NS::NavPathStatus m_pathStatus = SR_NAVIGATION_NS::NavPathStatus::NotFound;

        bool m_hasDestination = false;
        bool m_isSimulated = true;
        bool m_isOnLink = false;
        bool m_isDestinationDirty = false;
        bool m_isOnMesh = false;
        bool m_isCorridorReady = false;
        bool m_isArrivedNotified = false;
        /// Цель задана заново: старый коридор ведёт не туда
        bool m_isNewDestination = false;
        bool m_isFailNotified = false;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_AGENT_H
