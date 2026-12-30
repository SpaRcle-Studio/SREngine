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
        m_lastFailReason = NavAgentFailReason::None;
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
        m_motor.Reset();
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

    bool NavAgent::StepSimulation(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation) {
        const bool isSimulated = IsSimulated();
        if (isSimulated == m_isSimulated) {
            return isSimulated;
        }

        m_isSimulated = isSimulated;

        if (isSimulated) {
            ApplyNetworkTarget();
        }
        else {
            ReleaseRequests(region, generation);
            m_motor.Reset();
        }

        ResetNavigation();

        return isSimulated;
    }

    void NavAgent::ReleaseRequests(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation) {
        m_selection.Cancel(region, generation);
    }

    void NavAgent::StepPath(const NavigationSystem& system, SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation, float_t dt) {
        SR_TRACY_ZONE;

        /// Цели без пути и с частичным путём перепроверяются: сетка у цели может достроиться или открыться
        const bool isIncomplete = m_status == NavAgentStatus::NoPath || m_status == NavAgentStatus::Partial;
        if (isIncomplete && m_hasDestination && m_autoRepath && !m_selection.IsPending()) {
            m_retryTimer -= dt;
            if (m_retryTimer <= 0.f) {
                m_isDestinationDirty = true;
            }
        }

        /// Список режимов поменяли (инспектор, скрипт): индексы режимов в запросах устарели
        if (m_modeAgentTypes.size() != m_modes.size()) {
            m_selection.Cancel(region, m_generation);
            m_generation = 0;
        }

        if (generation != m_generation) {
            m_generation = generation;
            m_selection.Forget();
            m_isOnMesh = false;
            m_followerMode = -1;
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
            m_selection.Cancel(region, generation);
            SetStatus(NavAgentStatus::Unavailable);
            return;
        }

        if (!m_hasDestination) {
            m_selection.Cancel(region, generation);
        }

        const uint32_t agentType = static_cast<uint32_t>(m_modeAgentTypes[m_currentMode]);
        auto&& agentInfo = region.GetAgentType(agentType);
        auto&& layer = *region.GetLayer(agentType);
        const SR_NAVIGATION_NS::NavQueryFilter filter;

        if (!EnsureFollower(layer)) {
            SetStatus(NavAgentStatus::Unavailable);
            return;
        }
        auto&& follower = *m_pFollower;

        m_radius = GetRadius(region);

        auto&& pTransform = GetTransform();
        if (!pTransform) {
            return;
        }

        const SR_MATH_NS::FVector3 up = system.GetUpDirection(pTransform->GetGlobalTranslation());
        m_position = region.ToLocal(NavAgentMotor::GetFootPosition(pTransform, GetController(), up));

        const SR_MATH_NS::FVector3 snapExtents(m_snapDistance, agentInfo.height, m_snapDistance);

        if (m_isOnMesh && m_followerMode == m_currentMode) {
            follower.MovePosition(layer, m_position, filter);

            SR_MATH_NS::FVector3 offset = follower.GetPosition() - m_position;
            offset.y = 0.f;
            if (offset.Length() > m_snapDistance) {
                m_isOnMesh = false;
            }
        }
        else {
            m_isOnMesh = false;
        }

        if (!m_isOnMesh) {
            m_isOnMesh = follower.Reset(layer, m_position, snapExtents, filter);
            m_followerMode = m_currentMode;

            if (!m_isOnMesh) {
                SetStatus(m_hasDestination ? NavAgentStatus::WaitingForNavMesh : NavAgentStatus::Idle);
                return;
            }

            m_isDestinationDirty |= m_hasDestination && !m_selection.IsPending();
        }

        if (!m_hasDestination) {
            follower.ClearPath();
            SetStatus(NavAgentStatus::Idle);
            return;
        }

        if (m_autoRepath && follower.HasPath() && !follower.IsValid(layer, filter)) {
            m_isOnMesh = follower.Reset(layer, m_position, snapExtents, filter);
            m_isDestinationDirty = true;
        }

        if (m_isDestinationDirty) {
            StartSelection(region);
        }

        const NavPathSelectionStatus status = m_selection.Update(region);
        if (status == NavPathSelectionStatus::Found || status == NavPathSelectionStatus::NotFound) {
            FinishSelection(region, status);
        }

        if (m_currentMode < 0 || !m_pFollower) {
            return;
        }

        auto&& currentLayer = *region.GetLayer(static_cast<uint32_t>(m_modeAgentTypes[m_currentMode]));
        const bool isSearching = m_selection.IsPending();
        if (isSearching && !m_pFollower->HasPath()) {
            if (m_status != NavAgentStatus::Moving && m_status != NavAgentStatus::Partial) {
                SetStatus(NavAgentStatus::Moving);
            }
            return;
        }

        UpdateSteering(currentLayer, region, isSearching);
    }

    void NavAgent::StartSelection(SR_NAVIGATION_NS::NavigationRegion& region) {
        m_isDestinationDirty = false;

        if (m_isNewDestination) {
            m_isNewDestination = false;
            if (m_pFollower) {
                m_pFollower->ClearPath();
            }
        }

        SR_UTILS_NS::Vector<NavPathCandidate> candidates;
        auto&& addCandidate = [&](int32_t mode) {
            auto&& info = m_modes[mode];
            NavPathCandidate candidate;
            candidate.mode = mode;
            candidate.agentType = static_cast<uint32_t>(m_modeAgentTypes[mode]);
            candidate.speed = info.speed;
            candidate.costMultiplier = info.costMultiplier;
            candidate.transitionCost = info.transitionCost;
            candidate.from = mode == m_followerMode && m_pFollower && m_isOnMesh ? m_pFollower->GetPosition() : m_position;
            candidates.push_back(candidate);
        };

        if (m_forcedMode >= 0) {
            if (IsModeUsable(m_forcedMode) && m_modes[m_forcedMode].speed > 0.f) {
                addCandidate(m_forcedMode);
            }
        }
        else {
            for (int32_t mode = 0; mode < static_cast<int32_t>(m_modes.size()); ++mode) {
                if (IsModeUsable(mode) && m_modes[mode].isEnabled && m_modes[mode].speed > 0.f) {
                    addCandidate(mode);
                }
            }
        }

        if (candidates.empty()) {
            m_selection.Cancel(region, m_generation);
            SetStatus(NavAgentStatus::Unavailable);
            return;
        }

        m_selection.Start(region, m_generation, region.ToLocal(m_destination), m_currentMode, std::move(candidates));
    }

    void NavAgent::FinishSelection(SR_NAVIGATION_NS::NavigationRegion& region, NavPathSelectionStatus status) {
        if (status == NavPathSelectionStatus::NotFound) {
            m_selection.Forget();
            if (m_pFollower) {
                m_pFollower->ClearPath();
            }
            SetStatus(NavAgentStatus::NoPath);
            m_retryTimer = SR_NAV_AGENT_RETRY_INTERVAL;
            Fail(NavAgentFailReason::NoPath);
            return;
        }

        auto&& best = m_selection.GetBest();
        const SR_NAVIGATION_NS::NavPathStatus pathStatus = m_selection.GetBestPathStatus();
        auto&& layer = *region.GetLayer(best.agentType);

        if (!EnsureFollower(layer)) {
            m_selection.Cancel(region, m_generation);
            return;
        }

        if (best.mode != m_followerMode) {
            auto&& agentInfo = region.GetAgentType(best.agentType);
            const SR_MATH_NS::FVector3 snapExtents(m_snapDistance, agentInfo.height, m_snapDistance);
            m_isOnMesh = m_pFollower->Reset(layer, m_position, snapExtents, SR_NAVIGATION_NS::NavQueryFilter());
            m_followerMode = best.mode;
        }

        m_currentMode = best.mode;

        if (!m_isOnMesh || !m_selection.Apply(region, *m_pFollower)) {
            m_selection.Cancel(region, m_generation);
            m_isDestinationDirty = true;
            return;
        }

        m_pathStatus = pathStatus;
        SetStatus(m_pathStatus == SR_NAVIGATION_NS::NavPathStatus::Complete ? NavAgentStatus::Moving : NavAgentStatus::Partial);
        m_retryTimer = SR_NAV_AGENT_PARTIAL_RETRY_INTERVAL;
    }

    void NavAgent::UpdateSteering(const SR_NAVIGATION_NS::INavLayer& layer, const SR_NAVIGATION_NS::NavigationRegion& region, bool isSearching) {
        auto&& follower = *m_pFollower;
        if (!follower.HasPath()) {
            return;
        }

        const SR_NAVIGATION_NS::NavQueryFilter filter;
        const float_t radius = m_radius;

        m_cornerCount = follower.FindCorners(layer, filter, m_corners);

        const SR_MATH_NS::FVector3 position = follower.GetPosition();
        float_t remaining = 0.f;
        SR_MATH_NS::FVector3 previous = position;
        for (uint32_t i = 0; i < m_cornerCount; ++i) {
            remaining += (m_corners[i].position - previous).Length();
            previous = m_corners[i].position;
        }
        m_remainingDistance = remaining;

        /// Углов нет и у недействительного пути (тайл у конца перестроен): это не прибытие
        if (m_cornerCount == 0) {
            SR_MATH_NS::FVector3 toTarget = follower.GetTarget() - position;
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
                if (!isSearching) {
                    BeginLink(layer, region, link);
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
            else if (!isComplete) {
                Fail(NavAgentFailReason::PartialPath);
            }
            return;
        }

        follower.OptimizeVisibility(layer, filter, m_corners[SR_MIN(1u, m_cornerCount - 1)].position, radius * 30.f);
        follower.UpdateBoundary(layer, filter, radius * 12.f);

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

    void NavAgent::StepVelocity(SR_NAVIGATION_NS::NavAvoidance& avoidance, const SR_UTILS_NS::Vector<NeighborInfo>& neighbors, float_t dt) {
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

        if (m_isOnMesh && m_pFollower && (m_desiredVelocity.Length() > 1e-3f || nearestCount > 0)) {
            avoidance.Reset();
            for (uint32_t i = 0; i < nearestCount; ++i) {
                avoidance.AddNeighbor(nearest[i]->position, nearest[i]->radius, nearest[i]->velocity, nearest[i]->desiredVelocity);
            }
            avoidance.AddBoundary(*m_pFollower, m_pFollower->GetPosition());
            velocity = avoidance.Sample(m_pFollower->GetPosition(), self.radius, SR_MAX(GetSpeed(), 1e-3f), m_velocity, m_desiredVelocity);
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

    void NavAgent::StepMovement(const NavigationSystem& system, const SR_NAVIGATION_NS::NavigationRegion& region, float_t dt) {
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

        NavAgentMotor::Settings settings;
        settings.gravity = m_gravity;
        settings.angularSpeed = m_angularSpeed;
        m_motor.Move(pTransform, GetController(), m_isOnMesh ? velocity : SR_MATH_NS::FVector3::Zero(), up, settings, dt);
    }

    SR_PHYSICS_NS::CharacterController* NavAgent::GetController() const {
        auto&& pGameObject = GetGameObject();
        return pGameObject ? pGameObject->GetComponent<SR_PHYSICS_NS::CharacterController>().Get() : nullptr;
    }

    float_t NavAgent::GetRadius(const SR_NAVIGATION_NS::NavigationRegion& region) const {
        if (auto&& pController = GetController()) {
            return pController->GetConfig().radius;
        }

        if (IsModeUsable(m_currentMode)) {
            return region.GetAgentType(static_cast<uint32_t>(m_modeAgentTypes[m_currentMode])).radius;
        }

        return 0.4f;
    }

    float_t NavAgent::GetSpeed() const {
        return m_currentMode >= 0 && m_currentMode < static_cast<int32_t>(m_modes.size()) ? m_modes[m_currentMode].speed : 0.f;
    }

    NavAgent::NeighborInfo NavAgent::GetNeighborInfo() const {
        NeighborInfo info;
        info.position = m_isOnMesh && m_pFollower ? m_pFollower->GetPosition() : m_position;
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
            m_modeAgentTypes[i] = agentType >= 0 && region.GetLayer(static_cast<uint32_t>(agentType)) ? agentType : SR_ID_INVALID;
        }
    }

    bool NavAgent::IsModeUsable(int32_t mode) const {
        return mode >= 0 && mode < static_cast<int32_t>(m_modeAgentTypes.size()) && mode < static_cast<int32_t>(m_modes.size()) &&
            m_modeAgentTypes[mode] >= 0;
    }

    bool NavAgent::EnsureFollower(const SR_NAVIGATION_NS::INavLayer& layer) {
        if (m_pFollower && m_pFollower->GetBackendName() == layer.GetBackendName()) {
            return true;
        }

        m_pFollower = SR_UTILS_NS::RawPointerHolder<SR_NAVIGATION_NS::INavFollower>(layer.CreateFollower());
        m_isOnMesh = false;
        m_followerMode = -1;

        return static_cast<bool>(m_pFollower);
    }

    void NavAgent::ResetNavigation() {
        m_selection.Forget();
        m_isOnMesh = false;
        m_isOnLink = false;
        m_followerMode = -1;
        m_generation = 0;
        m_velocity = SR_MATH_NS::FVector3::Zero();
        m_desiredVelocity = SR_MATH_NS::FVector3::Zero();
        m_worldVelocity = SR_MATH_NS::FVector3::Zero();
        m_isDestinationDirty = m_hasDestination;
    }

    void NavAgent::SetStatus(NavAgentStatus status) {
        m_status = status;
    }

    void NavAgent::Fail(NavAgentFailReason reason) {
        if (m_isFailNotified) {
            return;
        }

        m_isFailNotified = true;
        m_lastFailReason = reason;
        Notify(&SR_UTILS_NS::Component::OnNavigationFailed);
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

    void NavAgent::BeginLink(const SR_NAVIGATION_NS::INavLayer& layer, const SR_NAVIGATION_NS::NavigationRegion& region, const SR_NAVIGATION_NS::NavCorner& corner) {
        SR_MATH_NS::FVector3 start;
        SR_MATH_NS::FVector3 end;
        if (!m_pFollower->MoveOverLink(layer, corner, start, end)) {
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
            NavAgentMotor::SetFootPosition(pTransform, GetController(), m_linkEnd, up);
            FinishLink();
            return;
        }

        NavAgentMotor::SetFootPosition(pTransform, GetController(), SR_MATH_NS::FVector3::Lerp(m_linkFrom, m_linkEnd, m_linkDistance / length), up);
    }

    void NavAgent::CompleteLink() {
        if (!m_isOnLink) {
            return;
        }

        auto&& pSystem = NavigationSystem::Find(TryGetScene());
        if (auto&& pTransform = GetTransform()) {
            const SR_MATH_NS::FVector3 up = pSystem ? pSystem->GetUpDirection(pTransform->GetGlobalTranslation()) : SR_MATH_NS::FVector3::Up();
            if ((NavAgentMotor::GetFootPosition(pTransform, GetController(), up) - m_linkEnd).Length() > m_radius + 0.5f) {
                NavAgentMotor::SetFootPosition(pTransform, GetController(), m_linkEnd, up);
            }
        }

        FinishLink();
    }

    void NavAgent::FinishLink() {
        m_isOnLink = false;
        m_motor.Reset();
        m_velocity = SR_MATH_NS::FVector3::Zero();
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
