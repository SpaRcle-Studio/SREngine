//
// Created by Monika on 03.12.2026.
//

#include <Engine/Network/NetworkZones.h>
#include <Engine/Network/NetworkObject.h>

#include <Utils/DebugDraw.h>
#include <Utils/World/Scene.h>

namespace SR_CORE_NS {
    /// Реже кадра: владение меняется только при переходах между клетками
    static constexpr float_t UPDATE_INTERVAL = 0.25f;

    /// Дольше интервала перерисовки: фигуры не мигают, а клетки, где объектов больше нет, гаснут сами
    static constexpr float_t DEBUG_DRAW_TIME = 0.5f;
    /// Грани соседних клеток не сливаются
    static constexpr float_t DEBUG_CELL_SCALE = 0.98f;

    static const SR_MATH_NS::FColor COLOR_OWN = SR_MATH_NS::FColor(0.f, 1.f, 0.f, 1.f);
    static const SR_MATH_NS::FColor COLOR_OTHER_PLAYER = SR_MATH_NS::FColor(1.f, 0.4f, 0.f, 1.f);
    static const SR_MATH_NS::FColor COLOR_SERVER = SR_MATH_NS::FColor(1.f, 1.f, 1.f, 1.f);
    static const SR_MATH_NS::FColor COLOR_NO_OWNER = SR_MATH_NS::FColor(0.6f, 0.6f, 0.6f, 1.f);
    static const SR_MATH_NS::FColor COLOR_MIXED = SR_MATH_NS::FColor(1.f, 0.f, 1.f, 1.f);
    static const SR_MATH_NS::FColor COLOR_INTEREST = SR_MATH_NS::FColor(1.f, 1.f, 0.f, 1.f);

    void NetworkZones::Update(float_t dt, SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, const SR_UTILS_NS::Vector<uint32_t>& players,
        const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t owner)>& changeOwner,
        const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t player)>& onNewReceiver,
        const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t player)>& onLostReceiver
    ) {
        m_updateTimer -= dt;
        if (m_updateTimer > 0.f) {
            return;
        }

        m_updateTimer = UPDATE_INTERVAL;

        SR_TRACY_ZONE;

        Collect(pScene, settings, players);

        SR_UTILS_NS::SizeType begin = 0;
        for (SR_UTILS_NS::SizeType i = 1; i <= m_objects.size(); ++i) {
            if (i == m_objects.size() || !(m_objects[i].cell == m_objects[begin].cell)) {
                AssignOwner(begin, i, settings, changeOwner);
                begin = i;
            }
        }

        /// После владельцев: новый получатель узнает уже нового владельца
        UpdateReceivers(pScene, settings, players, onNewReceiver, onLostReceiver);
    }

    bool NetworkZones::TakeOver(SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, NetworkObject* pObject, uint32_t player, double_t time,
        const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t owner)>& changeOwner
    ) const {
        if (!pScene || !pObject->IsSceneObject() || pObject->GetOwner() == player || time < pObject->m_ownerHoldEnd) {
            return false;
        }

        NetworkPose pose;
        if (!pObject->GetPose(pose)) {
            return false;
        }

        const Cell cell = GetCell(pose, settings);

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pCellObject = static_cast<NetworkObject*>(pComponent);
            if (!pCellObject->IsNetworked() || !pCellObject->IsSceneObject() || !pCellObject->GetPose(pose)) {
                continue;
            }

            if (GetCell(pose, settings) == cell) {
                changeOwner(pCellObject, player);
            }
        }

        return true;
    }

    void NetworkZones::Draw(float_t dt, SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, uint32_t localPlayer) {
        m_drawTimer -= dt;
        if (m_drawTimer > 0.f) {
            return;
        }

        m_drawTimer = UPDATE_INTERVAL;

        m_drawPlayers.clear();
        m_drawPlayers.emplace_back(localPlayer);
        Collect(pScene, settings, m_drawPlayers);

        const auto cellSize = static_cast<float_t>(settings.cellSize);
        SR_UTILS_NS::SizeType index = 0;

        for (SR_UTILS_NS::SizeType begin = 0; begin < m_objects.size(); ) {
            const Cell cell = m_objects[begin].cell;
            const uint32_t owner = m_objects[begin].pObject->GetOwner();

            bool isMixed = false;
            SR_UTILS_NS::SizeType end = begin + 1;
            for (; end < m_objects.size() && m_objects[end].cell == cell; ++end) {
                isMixed = isMixed || m_objects[end].pObject->GetOwner() != owner;
            }

            const SR_MATH_NS::FColor* pColor = &COLOR_OTHER_PLAYER;
            if (isMixed) {
                pColor = &COLOR_MIXED;
            }
            else if (owner == localPlayer) {
                pColor = &COLOR_OWN;
            }
            else if (owner == 0) {
                pColor = &COLOR_SERVER;
            }
            else if (owner == NetworkObject::NO_OWNER) {
                pColor = &COLOR_NO_OWNER;
            }

            DrawBox(pScene, settings, index++, cell, cellSize * 0.5f * DEBUG_CELL_SCALE, *pColor);
            begin = end;
        }

        /// Половина ребра куба из 2r+1 клеток вокруг клетки наблюдателя
        const auto interestHalfSize = cellSize * (static_cast<float_t>(SR_MAX(settings.interestRadius, settings.ownershipRadius)) + 0.5f);
        for (auto&& observer : m_observers) {
            DrawBox(pScene, settings, index++, observer.cell, interestHalfSize, COLOR_INTEREST);
        }
    }

    void NetworkZones::Clear() {
        m_updateTimer = 0.f;
        m_drawTimer = 0.f;
        m_objects.clear();
        m_observers.clear();
    }

    void NetworkZones::Collect(SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, const SR_UTILS_NS::Vector<uint32_t>& players) {
        m_objects.clear();
        m_observers.clear();

        if (!pScene) {
            return;
        }

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);
            if (!pObject->IsNetworked()) {
                continue;
            }

            const uint32_t owner = pObject->GetOwner();
            const bool isObserver = pObject->IsObserver() && std::find(players.begin(), players.end(), owner) != players.end();
            if (!isObserver && !pObject->IsSceneObject()) {
                continue;
            }

            /// У сервера своя копия объекта: у чужих - последнее полученное положение
            NetworkPose pose;
            if (!pObject->GetPose(pose)) {
                continue;
            }

            if (isObserver) {
                auto&& observer = m_observers.emplace_back();
                observer.cell = GetCell(pose, settings);
                observer.position = pose.position;
                observer.player = owner;
            }

            if (pObject->IsSceneObject()) {
                auto&& cellObject = m_objects.emplace_back();
                cellObject.cell = GetCell(pose, settings);
                cellObject.pObject = pObject;
            }
        }

        std::sort(m_objects.begin(), m_objects.end(), [](const CellObject& left, const CellObject& right) {
            return left.cell < right.cell;
        });
    }

    void NetworkZones::AssignOwner(SR_UTILS_NS::SizeType begin, SR_UTILS_NS::SizeType end, const NetworkZoneSettings& settings,
        const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t owner)>& changeOwner
    ) const {
        const Cell cell = m_objects[begin].cell;

        /// Прежний владелец клетки остается, пока он рядом: владение не прыгает между соседями на границе.
        /// Объект, забранный толчком, мог прикатиться в чужую клетку - тогда ее забирает и он
        uint32_t owner = NetworkObject::NO_OWNER;
        double_t ownerHoldEnd = 0.0;
        for (SR_UTILS_NS::SizeType i = begin; i < end; ++i) {
            auto&& pObject = m_objects[i].pObject;
            const uint32_t current = pObject->GetOwner();
            if (current == 0 || !pObject->HasOwner()) {
                continue;
            }

            if (owner != NetworkObject::NO_OWNER && pObject->m_ownerHoldEnd <= ownerHoldEnd) {
                continue;
            }

            for (auto&& observer : m_observers) {
                if (observer.player == current && IsNear(observer, cell, settings.ownershipRadius)) {
                    owner = current;
                    ownerHoldEnd = pObject->m_ownerHoldEnd;
                    break;
                }
            }
        }

        if (owner == NetworkObject::NO_OWNER) {
            const SR_MATH_NS::Vector3<double_t> center = GetCellCenter(cell, settings);

            double_t bestDistance = 0.0;
            for (auto&& observer : m_observers) {
                if (!IsNear(observer, cell, settings.ownershipRadius)) {
                    continue;
                }

                const double_t distance = (observer.position - center).SqrMagnitude();
                if (owner == NetworkObject::NO_OWNER || distance < bestDistance) {
                    owner = observer.player;
                    bestDistance = distance;
                }
            }
        }

        for (SR_UTILS_NS::SizeType i = begin; i < end; ++i) {
            changeOwner(m_objects[i].pObject, owner);
        }
    }

    void NetworkZones::UpdateReceivers(SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, const SR_UTILS_NS::Vector<uint32_t>& players,
        const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t player)>& onNewReceiver,
        const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t player)>& onLostReceiver
    ) {
        if (!pScene) {
            return;
        }

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);
            if (!pObject->IsNetworked()) {
                continue;
            }

            NetworkPose pose;
            if (!pObject->GetPose(pose)) {
                continue;
            }

            const Cell cell = GetCell(pose, settings);
            const uint32_t owner = pObject->GetOwner();
            auto&& previous = pObject->m_interestedPlayers;

            m_receivers.clear();
            for (auto&& player : players) {
                const bool isReceiving = std::find(previous.begin(), previous.end(), player) != previous.end();
                if (IsReceiver(player, cell, settings, isReceiving)) {
                    m_receivers.emplace_back(player);
                }
            }

            for (auto&& player : m_receivers) {
                if (player != owner && std::find(previous.begin(), previous.end(), player) == previous.end()) {
                    onNewReceiver(pObject, player);
                }
            }

            for (auto&& player : previous) {
                if (player != owner && std::find(m_receivers.begin(), m_receivers.end(), player) == m_receivers.end()) {
                    onLostReceiver(pObject, player);
                }
            }

            pObject->m_interestedPlayers = m_receivers;
        }
    }

    bool NetworkZones::IsReceiver(uint32_t player, const Cell& cell, const NetworkZoneSettings& settings, bool isReceiving) const {
        const uint32_t radius = SR_MAX(settings.interestRadius, settings.ownershipRadius) + (isReceiving ? 1 : 0);

        bool hasObserver = false;
        for (auto&& observer : m_observers) {
            if (observer.player != player) {
                continue;
            }

            if (IsNear(observer, cell, radius)) {
                return true;
            }

            hasObserver = true;
        }

        return !hasObserver;
    }

    void NetworkZones::DrawBox(SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, SR_UTILS_NS::SizeType index, const Cell& cell,
        float_t halfSize, const SR_MATH_NS::FColor& color
    ) {
        SR_MATH_NS::FVector3 position;
        SR_MATH_NS::Quaternion rotation;
        if (!NetworkObject::FrameToScene(pScene, cell.frame, GetCellCenter(cell, settings), position, rotation)) {
            return;
        }

        while (m_debugIds.size() <= index) {
            m_debugIds.emplace_back(static_cast<uint64_t>(SR_ID_INVALID));
        }

        m_debugIds[index] = SR_UTILS_NS::DebugDraw::Instance().DrawCube(
            m_debugIds[index], position, rotation, SR_MATH_NS::FVector3(halfSize, halfSize, halfSize), color, DEBUG_DRAW_TIME
        );
    }

    bool NetworkZones::IsNear(const Observer& observer, const Cell& cell, uint32_t radius) {
        if (!(observer.cell.frame == cell.frame)) {
            return false;
        }

        const auto cellsRadius = static_cast<int64_t>(radius);
        const int64_t dx = observer.cell.x - cell.x;
        const int64_t dy = observer.cell.y - cell.y;
        const int64_t dz = observer.cell.z - cell.z;

        return dx >= -cellsRadius && dx <= cellsRadius && dy >= -cellsRadius && dy <= cellsRadius && dz >= -cellsRadius && dz <= cellsRadius;
    }

    NetworkZones::Cell NetworkZones::GetCell(const NetworkPose& pose, const NetworkZoneSettings& settings) {
        Cell cell;
        cell.frame = pose.frame;
        cell.x = static_cast<int64_t>(std::floor(pose.position.x / settings.cellSize));
        cell.y = static_cast<int64_t>(std::floor(pose.position.y / settings.cellSize));
        cell.z = static_cast<int64_t>(std::floor(pose.position.z / settings.cellSize));

        return cell;
    }

    SR_MATH_NS::Vector3<double_t> NetworkZones::GetCellCenter(const Cell& cell, const NetworkZoneSettings& settings) {
        return SR_MATH_NS::Vector3<double_t>(
            (static_cast<double_t>(cell.x) + 0.5) * settings.cellSize,
            (static_cast<double_t>(cell.y) + 0.5) * settings.cellSize,
            (static_cast<double_t>(cell.z) + 0.5) * settings.cellSize
        );
    }
}
