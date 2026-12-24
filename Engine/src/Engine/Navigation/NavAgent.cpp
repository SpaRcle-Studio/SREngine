//
// Created by Monika on 24.12.2026.
//

#include <Engine/Navigation/NavAgent.h>
#include <Engine/Navigation/NavigationSystem.h>
#include <Engine/Network/NetworkObject.h>

#include <Physics/CharacterController.h>

#include <Navigation/NavAvoidance.h>
#include <Navigation/NavigationRegion.h>

#include <Utils/ECS/GameObject.h>
#include <Utils/ECS/Transform.h>
#include <Utils/World/Scene.h>

#include <Codegen/NavAgent.generated.hpp>

namespace SR_CORE_NS {
    static constexpr uint32_t SR_NAV_AGENT_MAX_NEIGHBORS = 6;
    static constexpr float_t SR_NAV_AGENT_RETRY_INTERVAL = 0.5f;
    static constexpr float_t SR_NAV_AGENT_PARTIAL_RETRY_INTERVAL = 1.f;

    NavAgent::~NavAgent() = default;

    void NavAgent::OnEnable() {
        Register();
        UpdateNetworkTarget();
        Super::OnEnable();
    }

    void NavAgent::OnDisable() {
        if (auto&& pSystem = NavigationSystem::Find(TryGetScene())) {
            pSystem->ReleaseAgent(*this);
        }

        Unregister();
        ResetNavigation();
        Super::OnDisable();
    }

    void NavAgent::OnDestroy() {
        if (auto&& pSystem = NavigationSystem::Find(TryGetScene())) {
            pSystem->ReleaseAgent(*this);
        }

        Unregister();
        Super::OnDestroy();
    }

    void NavAgent::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        Super::OnOriginShifted(delta);
        m_destination -= delta;
        m_linkStart -= delta;
        m_linkEnd -= delta;
        m_linkFrom -= delta;
    }

    void NavAgent::Update(float_t dt) {
        Super::Update(dt);

        if (!NavigationSystem::Find(TryGetScene()) && IsSimulated()) {
            m_velocity = SR_MATH_NS::FVector3::Zero();
            m_desiredVelocity = SR_MATH_NS::FVector3::Zero();
            m_worldVelocity = SR_MATH_NS::FVector3::Zero();
            SetStatus(m_hasDestination ? NavAgentStatus::Unavailable : NavAgentStatus::Idle);
        }
    }

    void NavAgent::SetDestination(const SR_MATH_NS::FVector3& destination) {
        m_destination = destination;
        m_hasDestination = true;
        m_isDestinationDirty = true;
        m_isNewDestination = true;
        m_isFailNotified = false;
        m_isArrivedNotified = false;
        m_forcedMode = -1;
        UpdateNetworkTarget();
    }

    void NavAgent::SetDestinationWithMode(const SR_MATH_NS::FVector3& destination, int32_t mode) {
        SetDestination(destination);
        m_forcedMode = mode;
        UpdateNetworkTarget();
    }

    void NavAgent::Stop() {
        m_hasDestination = false;
        m_isDestinationDirty = false;
        m_forcedMode = -1;
        UpdateNetworkTarget();
    }

    bool NavAgent::IsSimulated() const {
        auto&& pGameObject = GetGameObject();
        if (!pGameObject) {
            return true;
        }

        auto&& pNetworkObject = pGameObject->GetComponent<NetworkObject>();
        return !pNetworkObject || pNetworkObject->IsMine();
    }

    void NavAgent::Warp(const SR_MATH_NS::FVector3& position) {
        if (auto&& pTransform = GetTransform()) {
            pTransform->SetGlobalTranslation(position);
        }

        m_isOnMesh = false;
        m_isOnLink = false;
        m_velocity = SR_MATH_NS::FVector3::Zero();
        m_verticalSpeed = 0.f;
        m_isDestinationDirty = m_hasDestination;
    }

    void NavAgent::SetModeEnabled(int32_t mode, bool isEnabled) {
        if (mode < 0 || mode >= static_cast<int32_t>(m_modes.size())) {
            SR_WARN("NavAgent::SetModeEnabled() : mode {} is out of range, modes: {}", mode, m_modes.size());
            return;
        }

        m_modes[mode].isEnabled = isEnabled;
        m_isDestinationDirty |= m_hasDestination;
        UpdateNetworkTarget();
    }

    bool NavAgent::UpdateSimulation(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation) {
        const bool isSimulated = IsSimulated();
        if (isSimulated == m_isSimulated) {
            return isSimulated;
        }

        m_isSimulated = isSimulated;

        if (isSimulated) {
            ApplyNetworkTarget();
        }
        else {
            CancelRequest(region, generation);
            m_corridor.ClearPath();
            m_verticalSpeed = 0.f;
        }

        ResetNavigation();

        return isSimulated;
    }

    void NavAgent::UpdatePath(NavigationSystem& system, SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation, float_t dt) {
        SR_TRACY_ZONE;

        /// Цели без пути и с частичным путём перепроверяются: сетка у цели может достроиться или открыться
        const bool isIncomplete = m_status == NavAgentStatus::NoPath || m_status == NavAgentStatus::Partial;
        if (isIncomplete && m_hasDestination && m_autoRepath && m_requestId == 0 && m_bestRequestId == 0) {
            m_retryTimer -= dt;
            if (m_retryTimer <= 0.f) {
                m_isDestinationDirty = true;
            }
        }

        /// Список режимов поменяли (инспектор, скрипт): индексы режимов в запросах устарели
        if (m_modeAgentTypes.size() != m_modes.size()) {
            m_generation = 0;
        }

        if (!m_isCorridorReady) {
            m_isCorridorReady = m_corridor.Init();
            if (!m_isCorridorReady) {
                SetStatus(NavAgentStatus::Unavailable);
                return;
            }
        }

        /// Запросы и полигоны коридора принадлежат сетке прежнего региона
        if (generation != m_generation) {
            m_generation = generation;
            m_requestId = 0;
            m_bestRequestId = 0;
            m_candidates.clear();
            m_isOnMesh = false;
            m_corridorMode = -1;
            m_isDestinationDirty = m_hasDestination;
            ResolveModes(region);
        }

        /// На связи агента ведёт UpdateLink или скрипт; путь продолжается от её конца
        if (m_isOnLink) {
            m_desiredVelocity = SR_MATH_NS::FVector3::Zero();
            m_velocity = SR_MATH_NS::FVector3::Zero();
            m_cornerCount = 0;
            SetStatus(NavAgentStatus::Moving);
            return;
        }

        if (!IsModeUsable(m_currentMode)) {
            m_currentMode = -1;
            for (int32_t mode = 0; mode < static_cast<int32_t>(m_modes.size()); ++mode) {
                if (IsModeUsable(mode) && m_modes[mode].isEnabled) {
                    m_currentMode = mode;
                    break;
                }
            }
        }

        m_desiredVelocity = SR_MATH_NS::FVector3::Zero();
        m_cornerCount = 0;
        m_remainingDistance = -1.f;

        if (m_currentMode < 0) {
            CancelRequest(region, generation);
            SetStatus(NavAgentStatus::Unavailable);
            return;
        }

        if (!m_hasDestination) {
            CancelRequest(region, generation);
        }

        const uint32_t agentType = static_cast<uint32_t>(m_modeAgentTypes[m_currentMode]);
        auto&& agentInfo = region.GetAgentType(agentType);
        auto&& query = region.GetQuery(agentType);
        const SR_NAVIGATION_NS::NavQueryFilter filter;
        m_radius = GetRadius(region);

        auto&& pTransform = GetTransform();
        if (!pTransform) {
            return;
        }

        const SR_MATH_NS::FVector3 up = system.GetUpDirection(pTransform->GetGlobalTranslation());
        m_position = region.ToLocal(GetFootPosition(up));

        const SR_MATH_NS::FVector3 snapExtents(m_snapDistance, agentInfo.height, m_snapDistance);

        if (m_isOnMesh && m_corridorMode == m_currentMode) {
            m_corridor.MovePosition(query, m_position, filter);

            /// Агента унесло от коридора (толчок, падение): коридор строится заново от его позиции
            SR_MATH_NS::FVector3 offset = m_corridor.GetPosition() - m_position;
            offset.y = 0.f;
            if (offset.Length() > m_snapDistance) {
                m_isOnMesh = false;
            }
        }
        else {
            m_isOnMesh = false;
        }

        if (!m_isOnMesh) {
            m_isOnMesh = m_corridor.Reset(query, m_position, snapExtents, filter);
            m_corridorMode = m_currentMode;

            if (!m_isOnMesh) {
                SetStatus(m_hasDestination ? NavAgentStatus::WaitingForNavMesh : NavAgentStatus::Idle);
                return;
            }

            m_isDestinationDirty |= m_hasDestination && m_requestId == 0 && m_bestRequestId == 0;
        }

        if (!m_hasDestination) {
            m_corridor.ClearPath();
            SetStatus(NavAgentStatus::Idle);
            return;
        }

        if (m_autoRepath && m_corridor.HasPath() && !m_corridor.IsValid(query, filter)) {
            m_isOnMesh = m_corridor.Reset(query, m_position, snapExtents, filter);
            m_isDestinationDirty = true;
        }

        if (m_isDestinationDirty) {
            StartSelection(region);
        }

        if (m_requestId != 0) {
            ProcessRequest(region);
        }

        /// Пока ищется новый путь к той же цели, агент идёт по старому коридору
        const bool isSearching = m_requestId != 0 || m_bestRequestId != 0;
        if (isSearching && !m_corridor.HasPath()) {
            if (m_status != NavAgentStatus::Moving && m_status != NavAgentStatus::Partial) {
                SetStatus(NavAgentStatus::Moving);
            }
            return;
        }

        UpdateSteering(region, isSearching);
    }

    void NavAgent::UpdateSteering(const SR_NAVIGATION_NS::NavigationRegion& region, bool isSearching) {
        if (!m_corridor.HasPath() || m_currentMode < 0) {
            return;
        }

        const uint32_t agentType = static_cast<uint32_t>(m_modeAgentTypes[m_currentMode]);
        auto&& query = region.GetQuery(agentType);
        const SR_NAVIGATION_NS::NavQueryFilter filter;
        const float_t radius = m_radius;

        m_cornerCount = m_corridor.FindCorners(query, filter, m_corners);

        const SR_MATH_NS::FVector3 position = m_corridor.GetPosition();
        float_t remaining = 0.f;
        SR_MATH_NS::FVector3 previous = position;
        for (uint32_t i = 0; i < m_cornerCount; ++i) {
            remaining += (m_corners[i].position - previous).Length();
            previous = m_corners[i].position;
        }
        m_remainingDistance = remaining;

        /// Углов нет и у недействительного коридора (полигон у конца перестроен): это не прибытие
        if (m_cornerCount == 0) {
            SR_MATH_NS::FVector3 toTarget = m_corridor.GetTarget() - position;
            toTarget.y = 0.f;
            if (toTarget.Length() > m_stoppingDistance + 0.05f) {
                m_remainingDistance = -1.f;
                if (!isSearching) {
                    m_isOnMesh = false;
                    m_isDestinationDirty = true;
                }
                return;
            }
        }

        if (m_cornerCount > 0 && m_corners[m_cornerCount - 1].isLink) {
            auto&& link = m_corners[m_cornerCount - 1];
            SR_MATH_NS::FVector3 toLink = link.position - position;
            toLink.y = 0.f;
            if (toLink.Length() <= SR_MAX(radius, m_stoppingDistance)) {
                /// Новый путь, найденный от начала связи, стыкуется с коридором до неё
                if (!isSearching) {
                    BeginLink(region, link);
                }
                return;
            }
        }

        const bool isEndVisible = m_cornerCount == 0 || m_corners[m_cornerCount - 1].isEnd;
        if (isEndVisible && remaining <= m_stoppingDistance) {
            if (isSearching) {
                return;
            }

            const bool isComplete = m_pathStatus == SR_NAVIGATION_NS::NavPathStatus::Complete;
            SetStatus(isComplete ? NavAgentStatus::Arrived : NavAgentStatus::Partial);

            /// События - один раз на цель: толчок, переякоривание или перепроверка пути их не повторяют
            if (isComplete && !m_isArrivedNotified) {
                m_isArrivedNotified = true;
                Notify(&SR_UTILS_NS::Component::OnNavigationArrived);
            }
            else if (!isComplete && !m_isFailNotified) {
                m_isFailNotified = true;
                Notify(&SR_UTILS_NS::Component::OnNavigationFailed);
            }
            return;
        }

        m_corridor.OptimizeVisibility(query, filter, m_corners[SR_MIN(1u, m_cornerCount - 1)].position, radius * 30.f);
        m_corridor.UpdateBoundary(query, filter, radius * 12.f);

        SR_MATH_NS::FVector3 direction = m_corners[0].position - position;
        direction.y = 0.f;
        const float_t distance = direction.Length();
        if (distance < 1e-4f) {
            return;
        }

        float_t speed = GetSpeed();
        const float_t slowDownDistance = SR_MAX(radius * 2.f, m_stoppingDistance * 2.f);
        if (isEndVisible && remaining < slowDownDistance) {
            speed *= SR_MAX(remaining / slowDownDistance, 0.2f);
        }

        m_desiredVelocity = direction * (speed / distance);
        SetStatus(m_pathStatus == SR_NAVIGATION_NS::NavPathStatus::Partial ? NavAgentStatus::Partial : NavAgentStatus::Moving);
    }

    void NavAgent::UpdateVelocity(SR_NAVIGATION_NS::NavAvoidance& avoidance, const SR_UTILS_NS::Vector<NeighborInfo>& neighbors, float_t dt) {
        SR_TRACY_ZONE;

        const NeighborInfo self = GetNeighborInfo();
        const float_t range = self.radius * 12.f;

        std::array<const NeighborInfo*, SR_NAV_AGENT_MAX_NEIGHBORS> nearest = { };
        std::array<float_t, SR_NAV_AGENT_MAX_NEIGHBORS> distances = { };
        uint32_t nearestCount = 0;

        for (auto&& neighbor : neighbors) {
            if (neighbor.pOwner == self.pOwner || neighbor.priority < m_avoidancePriority) {
                continue;
            }

            SR_MATH_NS::FVector3 delta = neighbor.position - m_position;
            if (SR_ABS(delta.y) > 2.f) {
                continue;
            }
            delta.y = 0.f;

            const float_t distance = delta.Length() - neighbor.radius;
            if (distance > range) {
                continue;
            }

            uint32_t index = nearestCount;
            while (index > 0 && distances[index - 1] > distance) {
                if (index < SR_NAV_AGENT_MAX_NEIGHBORS) {
                    nearest[index] = nearest[index - 1];
                    distances[index] = distances[index - 1];
                }
                --index;
            }

            if (index < SR_NAV_AGENT_MAX_NEIGHBORS) {
                nearest[index] = &neighbor;
                distances[index] = distance;
                nearestCount = SR_MIN(nearestCount + 1, SR_NAV_AGENT_MAX_NEIGHBORS);
            }
        }

        SR_MATH_NS::FVector3 velocity = m_desiredVelocity;

        if (m_isOnMesh && (m_desiredVelocity.Length() > 1e-3f || nearestCount > 0)) {
            avoidance.Reset();
            for (uint32_t i = 0; i < nearestCount; ++i) {
                avoidance.AddNeighbor(nearest[i]->position, nearest[i]->radius, nearest[i]->velocity, nearest[i]->desiredVelocity);
            }
            avoidance.AddBoundary(m_corridor, m_corridor.GetPosition());
            velocity = avoidance.Sample(m_corridor.GetPosition(), self.radius, SR_MAX(GetSpeed(), 1e-3f), m_velocity, m_desiredVelocity);
        }

        SR_MATH_NS::FVector3 change = velocity - m_velocity;
        const float_t maxChange = m_acceleration * dt;
        const float_t changeLength = change.Length();
        if (changeLength > maxChange && changeLength > 0.f) {
            change *= maxChange / changeLength;
        }

        m_velocity += change;
        m_velocity.y = 0.f;
    }

    void NavAgent::ApplyMovement(const NavigationSystem& system, const SR_NAVIGATION_NS::NavigationRegion& region, float_t dt) {
        SR_TRACY_ZONE;

        auto&& pTransform = GetTransform();
        if (!pTransform) {
            return;
        }

        if (m_isOnLink) {
            UpdateLink(system, dt);
            return;
        }

        const SR_MATH_NS::FVector3 up = system.GetUpDirection(pTransform->GetGlobalTranslation());

        SR_MATH_NS::FVector3 velocity = region.ToWorldDirection(m_velocity);
        velocity -= up * velocity.Dot(up);
        m_worldVelocity = velocity;

        auto&& pController = GetController();
        if (!pController) {
            return;
        }

        pController->SetUpDirection(up);

        /// Вне сетки агент стоит. Сетка строится по поверхности террейна раньше его коллизии: ниже сетки агент не падает
        if (!m_isOnMesh) {
            m_verticalSpeed = 0.f;
            return;
        }

        m_verticalSpeed = pController->IsGrounded() ? -1.f : SR_MAX(m_verticalSpeed - m_gravity * dt, -50.f);
        if (m_position.y < m_corridor.GetPosition().y - 0.1f) {
            m_verticalSpeed = SR_MAX(m_verticalSpeed, 0.f);
        }

        pController->Move(velocity * dt + up * (m_verticalSpeed * dt), 0.001f, dt);

        const float_t speed = velocity.Length();
        if (m_angularSpeed <= 0.f || speed < 0.1f) {
            return;
        }

        const SR_MATH_NS::Quaternion current = pTransform->GetGlobalRotation();
        const SR_MATH_NS::Quaternion target = SR_MATH_NS::Quaternion::LookRotation(velocity / speed, up);
        const float_t angle = SR_MATH_NS::Quaternion::Angle(current, target);
        if (angle < 0.1f) {
            pTransform->SetGlobalRotation(target);
            return;
        }

        const float_t step = SR_MIN(m_angularSpeed * dt / angle, 1.f);
        pTransform->SetGlobalRotation(SR_MATH_NS::Quaternion::Slerp(current, target, step));
    }

    SR_PHYSICS_NS::CharacterController* NavAgent::GetController() const {
        auto&& pGameObject = GetGameObject();
        return pGameObject ? pGameObject->GetComponent<SR_PHYSICS_NS::CharacterController>().Get() : nullptr;
    }

    SR_MATH_NS::FVector3 NavAgent::GetFootPosition(const SR_MATH_NS::FVector3& up) const {
        auto&& pTransform = GetTransform();
        const SR_MATH_NS::FVector3 position = pTransform ? pTransform->GetGlobalTranslation() : SR_MATH_NS::FVector3::Zero();

        /// Трансформ контроллера - центр капсулы минус offset
        if (auto&& pController = GetController()) {
            auto&& config = pController->GetConfig();
            return position + config.offset - up * (config.height * 0.5f + config.radius);
        }

        return position;
    }

    float_t NavAgent::GetRadius(const SR_NAVIGATION_NS::NavigationRegion& region) const {
        if (auto&& pController = GetController()) {
            return pController->GetConfig().radius;
        }

        if (m_currentMode >= 0 && m_currentMode < static_cast<int32_t>(m_modeAgentTypes.size()) && m_modeAgentTypes[m_currentMode] >= 0) {
            return region.GetAgentType(static_cast<uint32_t>(m_modeAgentTypes[m_currentMode])).radius;
        }

        return 0.4f;
    }

    float_t NavAgent::GetSpeed() const {
        return m_currentMode >= 0 && m_currentMode < static_cast<int32_t>(m_modes.size()) ? m_modes[m_currentMode].speed : 0.f;
    }

    NavAgent::NeighborInfo NavAgent::GetNeighborInfo() const {
        NeighborInfo info;
        info.position = m_isOnMesh ? m_corridor.GetPosition() : m_position;
        info.velocity = m_velocity;
        info.desiredVelocity = m_desiredVelocity;
        info.priority = m_avoidancePriority;
        info.pOwner = this;
        info.radius = m_radius;
        return info;
    }

    void NavAgent::ResolveModes(const SR_NAVIGATION_NS::NavigationRegion& region) {
        m_modeAgentTypes.resize(m_modes.size());

        for (SR_UTILS_NS::SizeType i = 0; i < m_modes.size(); ++i) {
            const int32_t agentType = region.FindAgentType(m_modes[i].agentType);

            /// Пока есть только сетка Recast для ходьбы: режимы других видов передвижения недоступны
            if (agentType >= 0 && region.GetAgentType(static_cast<uint32_t>(agentType)).movement == SR_NAVIGATION_NS::NavMovementType::Ground) {
                m_modeAgentTypes[i] = agentType;
            }
            else {
                m_modeAgentTypes[i] = SR_ID_INVALID;
            }
        }
    }

    bool NavAgent::IsModeUsable(int32_t mode) const {
        return mode >= 0 && mode < static_cast<int32_t>(m_modeAgentTypes.size()) && mode < static_cast<int32_t>(m_modes.size()) &&
            m_modeAgentTypes[mode] >= 0;
    }

    void NavAgent::ResetNavigation() {
        m_requestId = 0;
        m_bestRequestId = 0;
        m_candidates.clear();
        m_isOnMesh = false;
        m_isOnLink = false;
        m_corridorMode = -1;
        m_generation = 0;
        m_velocity = SR_MATH_NS::FVector3::Zero();
        m_desiredVelocity = SR_MATH_NS::FVector3::Zero();
        m_worldVelocity = SR_MATH_NS::FVector3::Zero();
        m_isDestinationDirty = m_hasDestination;
    }

    void NavAgent::CancelRequest(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation) {
        /// Номера запросов в очередях другого поколения региона принадлежат другим агентам
        if (generation == m_generation) {
            if (m_requestId != 0 && IsModeUsable(m_requestMode)) {
                region.GetPathQueue(static_cast<uint32_t>(m_modeAgentTypes[m_requestMode])).Cancel(m_requestId);
            }

            if (m_bestRequestId != 0 && IsModeUsable(m_bestMode)) {
                region.GetPathQueue(static_cast<uint32_t>(m_modeAgentTypes[m_bestMode])).Cancel(m_bestRequestId);
            }
        }

        m_requestId = 0;
        m_bestRequestId = 0;
        m_candidates.clear();
    }

    void NavAgent::StartSelection(SR_NAVIGATION_NS::NavigationRegion& region) {
        CancelRequest(region, m_generation);
        m_isDestinationDirty = false;

        /// Перепроверка пути к прежней цели идёт по старому коридору, пока не найден новый
        if (m_isNewDestination) {
            m_isNewDestination = false;
            m_corridor.ClearPath();
        }

        m_bestMode = -1;
        m_bestCost = 0.f;
        m_bestEndDistance = 0.f;
        m_bestStatus = SR_NAVIGATION_NS::NavPathStatus::NotFound;
        m_candidateIndex = 0;

        if (m_forcedMode >= 0) {
            if (IsModeUsable(m_forcedMode) && m_modes[m_forcedMode].speed > 0.f) {
                m_candidates.push_back(static_cast<uint32_t>(m_forcedMode));
            }
        }
        else {
            for (int32_t mode = 0; mode < static_cast<int32_t>(m_modes.size()); ++mode) {
                if (IsModeUsable(mode) && m_modes[mode].isEnabled && m_modes[mode].speed > 0.f) {
                    m_candidates.push_back(static_cast<uint32_t>(mode));
                }
            }
        }

        if (m_candidates.empty()) {
            SetStatus(NavAgentStatus::Unavailable);
            return;
        }

        /// Режимы с меньшей нижней оценкой стоимости ищутся первыми, остальные отсекаются по ней
        const float_t straight = (region.ToLocal(m_destination) - m_position).Length() * region.GetMinAreaCost();
        auto&& lowerBound = [this, straight](uint32_t mode) {
            auto&& info = m_modes[mode];
            return straight / info.speed * info.costMultiplier + (static_cast<int32_t>(mode) != m_currentMode ? info.transitionCost : 0.f);
        };

        for (SR_UTILS_NS::SizeType i = 1; i < m_candidates.size(); ++i) {
            for (SR_UTILS_NS::SizeType j = i; j > 0 && lowerBound(m_candidates[j]) < lowerBound(m_candidates[j - 1]); --j) {
                const uint32_t mode = m_candidates[j];
                m_candidates[j] = m_candidates[j - 1];
                m_candidates[j - 1] = mode;
            }
        }

        StartNextCandidate(region);
    }

    void NavAgent::StartNextCandidate(SR_NAVIGATION_NS::NavigationRegion& region) {
        const float_t straight = (region.ToLocal(m_destination) - m_position).Length() * region.GetMinAreaCost();

        while (m_candidateIndex < m_candidates.size()) {
            const uint32_t mode = m_candidates[m_candidateIndex++];
            auto&& info = m_modes[mode];

            const float_t lowerBound = straight / info.speed * info.costMultiplier +
                (static_cast<int32_t>(mode) != m_currentMode ? info.transitionCost : 0.f);
            if (m_bestStatus == SR_NAVIGATION_NS::NavPathStatus::Complete && lowerBound >= m_bestCost) {
                break;
            }

            const SR_MATH_NS::FVector3 from = static_cast<int32_t>(mode) == m_corridorMode ? m_corridor.GetPosition() : m_position;
            auto&& queue = region.GetPathQueue(static_cast<uint32_t>(m_modeAgentTypes[mode]));
            m_requestId = queue.Request(from, region.ToLocal(m_destination), SR_NAVIGATION_NS::NavQueryFilter());
            if (m_requestId != 0) {
                m_requestMode = static_cast<int32_t>(mode);
                return;
            }
        }

        m_candidateIndex = static_cast<uint32_t>(m_candidates.size());
        FinishSelection(region);
    }

    void NavAgent::ProcessRequest(SR_NAVIGATION_NS::NavigationRegion& region) {
        auto&& queue = region.GetPathQueue(static_cast<uint32_t>(m_modeAgentTypes[m_requestMode]));
        const SR_NAVIGATION_NS::NavPathRequestStatus status = queue.GetStatus(m_requestId);
        if (status == SR_NAVIGATION_NS::NavPathRequestStatus::Pending) {
            return;
        }

        const uint32_t requestId = m_requestId;
        const int32_t mode = m_requestMode;
        m_requestId = 0;

        SR_NAVIGATION_NS::NavPathResultInfo info;
        if (status != SR_NAVIGATION_NS::NavPathRequestStatus::Done || !queue.GetResult(requestId, info)) {
            queue.Cancel(requestId);
            StartNextCandidate(region);
            return;
        }

        auto&& modeInfo = m_modes[mode];
        const float_t cost = info.cost / modeInfo.speed * modeInfo.costMultiplier + (mode != m_currentMode ? modeInfo.transitionCost : 0.f);
        const float_t endDistance = (info.end - region.ToLocal(m_destination)).Length();
        const bool isComplete = info.status == SR_NAVIGATION_NS::NavPathStatus::Complete;
        const bool isBestComplete = m_bestStatus == SR_NAVIGATION_NS::NavPathStatus::Complete;

        bool isBetter = m_bestRequestId == 0;
        if (!isBetter && isComplete != isBestComplete) {
            isBetter = isComplete;
        }
        else if (!isBetter && isComplete) {
            isBetter = cost < m_bestCost;
        }
        else if (!isBetter) {
            isBetter = endDistance < m_bestEndDistance - 0.01f || (SR_EQUALS_T(endDistance, m_bestEndDistance, 0.01f) && cost < m_bestCost);
        }

        if (!isBetter) {
            queue.Cancel(requestId);
            StartNextCandidate(region);
            return;
        }

        if (m_bestRequestId != 0 && IsModeUsable(m_bestMode)) {
            region.GetPathQueue(static_cast<uint32_t>(m_modeAgentTypes[m_bestMode])).Cancel(m_bestRequestId);
        }

        m_bestRequestId = requestId;
        m_bestMode = mode;
        m_bestCost = cost;
        m_bestEndDistance = endDistance;
        m_bestStatus = info.status;

        StartNextCandidate(region);
    }

    void NavAgent::FinishSelection(SR_NAVIGATION_NS::NavigationRegion& region) {
        m_candidates.clear();

        if (m_bestRequestId == 0) {
            m_corridor.ClearPath();
            SetStatus(NavAgentStatus::NoPath);
            m_retryTimer = SR_NAV_AGENT_RETRY_INTERVAL;

            if (!m_isFailNotified) {
                m_isFailNotified = true;
                Notify(&SR_UTILS_NS::Component::OnNavigationFailed);
            }
            return;
        }

        const uint32_t requestId = m_bestRequestId;
        const int32_t mode = m_bestMode;
        m_bestRequestId = 0;

        const uint32_t agentType = static_cast<uint32_t>(m_modeAgentTypes[mode]);
        auto&& query = region.GetQuery(agentType);

        if (mode != m_corridorMode) {
            auto&& agentInfo = region.GetAgentType(agentType);
            const SR_MATH_NS::FVector3 snapExtents(m_snapDistance, agentInfo.height, m_snapDistance);
            m_isOnMesh = m_corridor.Reset(query, m_position, snapExtents, SR_NAVIGATION_NS::NavQueryFilter());
            m_corridorMode = mode;
        }

        m_currentMode = mode;

        /// Агент ушёл с полигона, с которого искался путь: путь ищется заново со следующего кадра
        if (!m_isOnMesh || !region.GetPathQueue(agentType).ApplyResult(requestId, m_corridor)) {
            region.GetPathQueue(agentType).Cancel(requestId);
            m_isDestinationDirty = true;
            return;
        }

        m_pathStatus = m_bestStatus;
        SetStatus(m_pathStatus == SR_NAVIGATION_NS::NavPathStatus::Complete ? NavAgentStatus::Moving : NavAgentStatus::Partial);
        m_retryTimer = SR_NAV_AGENT_PARTIAL_RETRY_INTERVAL;
    }

    void NavAgent::SetStatus(NavAgentStatus status) {
        m_status = status;
    }

    void NavAgent::UpdateNetworkTarget() {
        m_networkTarget.hasDestination = m_hasDestination;
        m_networkTarget.forcedMode = m_forcedMode;

        m_networkTarget.enabledModes = 0;
        for (SR_UTILS_NS::SizeType i = 0; i < m_modes.size() && i < 32; ++i) {
            if (m_modes[i].isEnabled) {
                m_networkTarget.enabledModes |= 1u << i;
            }
        }

        if (!m_hasDestination) {
            return;
        }

        SR_MATH_NS::Vector3<double_t> point;
        NetworkObject::SceneToFrame(TryGetScene(), m_destination, m_networkTarget.frame, point);
        m_networkTarget.x = point.x;
        m_networkTarget.y = point.y;
        m_networkTarget.z = point.z;
    }

    void NavAgent::ApplyNetworkTarget() {
        for (SR_UTILS_NS::SizeType i = 0; i < m_modes.size() && i < 32; ++i) {
            m_modes[i].isEnabled = (m_networkTarget.enabledModes & (1u << i)) != 0;
        }

        m_forcedMode = m_networkTarget.forcedMode;
        m_hasDestination = m_networkTarget.hasDestination;
        m_isNewDestination = true;

        /// Прежний владелец уже разослал события для этой цели: статус приходит репликацией
        m_isArrivedNotified = m_status == NavAgentStatus::Arrived;
        m_isFailNotified = m_status == NavAgentStatus::NoPath;

        if (!m_hasDestination) {
            return;
        }

        SR_MATH_NS::Quaternion rotation;
        const SR_MATH_NS::Vector3<double_t> point(m_networkTarget.x, m_networkTarget.y, m_networkTarget.z);
        if (!NetworkObject::FrameToScene(TryGetScene(), m_networkTarget.frame, point, m_destination, rotation)) {
            SR_WARN("NavAgent::ApplyNetworkTarget() : the destination frame \"{}\" is not in the scene", m_networkTarget.frame.c_str());
            m_hasDestination = false;
        }
    }

    void NavAgent::Notify(void (SR_UTILS_NS::Component::*pCallback)()) {
        auto&& pGameObject = GetGameObject();
        if (!pGameObject) {
            return;
        }

        /// обработчик может добавить или удалить компонент: RemoveComponent сразу меняет список
        for (SR_UTILS_NS::SizeType i = 0; i < pGameObject->GetComponents().size(); ++i) {
            SR_UTILS_NS::Component::Ptr pComponent = pGameObject->GetComponents()[i];
            if (SR_UTILS_NS::Component* pRaw = pComponent.Get()) {
                (pRaw->*pCallback)();
            }
        }
    }

    void NavAgent::BeginLink(const SR_NAVIGATION_NS::NavigationRegion& region, const SR_NAVIGATION_NS::NavCorner& corner) {
        auto&& query = region.GetQuery(static_cast<uint32_t>(m_modeAgentTypes[m_currentMode]));

        SR_MATH_NS::FVector3 start;
        SR_MATH_NS::FVector3 end;
        if (!m_corridor.MoveOverLink(query, corner, start, end)) {
            m_isDestinationDirty = true;
            return;
        }

        m_isOnLink = true;
        m_linkStart = region.ToWorld(start);
        m_linkEnd = region.ToWorld(end);
        m_linkFrom = region.ToWorld(m_position);
        m_linkDistance = 0.f;
        m_desiredVelocity = SR_MATH_NS::FVector3::Zero();
        m_velocity = SR_MATH_NS::FVector3::Zero();
        SetStatus(NavAgentStatus::Moving);

        Notify(&SR_UTILS_NS::Component::OnNavigationLinkReached);
    }

    void NavAgent::UpdateLink(const NavigationSystem& system, float_t dt) {
        m_worldVelocity = SR_MATH_NS::FVector3::Zero();

        if (!m_autoTraverseLinks) {
            return;
        }

        auto&& pTransform = GetTransform();
        if (!pTransform) {
            return;
        }

        const SR_MATH_NS::FVector3 up = system.GetUpDirection(pTransform->GetGlobalTranslation());
        const float_t length = (m_linkEnd - m_linkFrom).Length();
        m_linkDistance += SR_MAX(GetSpeed(), 0.1f) * dt;

        if (m_linkDistance >= length) {
            SetFootPosition(m_linkEnd, up);
            FinishLink();
            return;
        }

        SetFootPosition(SR_MATH_NS::FVector3::Lerp(m_linkFrom, m_linkEnd, m_linkDistance / length), up);
    }

    void NavAgent::CompleteLink() {
        if (!m_isOnLink) {
            return;
        }

        auto&& pSystem = NavigationSystem::Find(TryGetScene());
        auto&& pTransform = GetTransform();
        if (pTransform) {
            const SR_MATH_NS::FVector3 up = pSystem ? pSystem->GetUpDirection(pTransform->GetGlobalTranslation()) : SR_MATH_NS::FVector3::Up();
            if ((GetFootPosition(up) - m_linkEnd).Length() > m_radius + 0.5f) {
                SetFootPosition(m_linkEnd, up);
            }
        }

        FinishLink();
    }

    void NavAgent::FinishLink() {
        m_isOnLink = false;
        m_verticalSpeed = 0.f;
        m_velocity = SR_MATH_NS::FVector3::Zero();
    }

    void NavAgent::SetFootPosition(const SR_MATH_NS::FVector3& foot, const SR_MATH_NS::FVector3& up) {
        auto&& pTransform = GetTransform();
        if (!pTransform) {
            return;
        }

        SR_MATH_NS::FVector3 position = foot;
        if (auto&& pController = GetController()) {
            auto&& config = pController->GetConfig();
            position = foot - config.offset + up * (config.height * 0.5f + config.radius);
        }

        pTransform->SetGlobalTranslation(position);
    }

    void NavAgent::Register() {
        auto&& pScene = TryGetScene();
        if (m_pRegisteredScene || !pScene) {
            return;
        }

        pScene->RegisterActiveComponent(this);
        m_pRegisteredScene = pScene;
    }

    void NavAgent::Unregister() {
        if (!m_pRegisteredScene) {
            return;
        }

        m_pRegisteredScene->UnregisterActiveComponent(this);
        m_pRegisteredScene = nullptr;
    }
}
