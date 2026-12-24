//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavigationRegion.h>

namespace SR_NAVIGATION_NS {
    NavigationRegion::~NavigationRegion() {
        Clear();
    }

    bool NavigationRegion::Init(const SR_UTILS_NS::Vector<NavAgentTypeInfo>& agentTypes, const SR_UTILS_NS::Vector<NavAreaTypeInfo>& areaTypes,
        const SR_MATH_NS::FVector3& anchorPosition, const SR_MATH_NS::Quaternion& anchorRotation, uint32_t maxTiles)
    {
        SR_TRACY_ZONE;

        Clear();

        if (agentTypes.empty()) {
            SR_ERROR("NavigationRegion::Init() : no agent types!");
            return false;
        }

        if (areaTypes.size() > SR_NAV_MAX_AREA_TYPES) {
            SR_WARN("NavigationRegion::Init() : {} area types, only the first {} are used!", areaTypes.size(), SR_NAV_MAX_AREA_TYPES);
        }

        const auto areaCount = static_cast<uint8_t>(SR_MIN(areaTypes.size(), static_cast<SR_UTILS_NS::SizeType>(SR_NAV_MAX_AREA_TYPES)));

        std::array<float_t, SR_NAV_MAX_AREA_TYPES> areaCosts;
        areaCosts.fill(1.f);

        m_notWalkableAreaMask = 0;
        m_defaultArea = SR_NAV_NO_AREA;
        m_minAreaCost = SR_FLOAT_MAX;
        for (uint8_t area = 0; area < areaCount; ++area) {
            areaCosts[area] = areaTypes[area].cost;
            m_areaNames.push_back(areaTypes[area].name);

            if (areaTypes[area].notWalkable) {
                m_notWalkableAreaMask |= static_cast<uint16_t>(1u << area);
            }
            else {
                m_minAreaCost = SR_MIN(m_minAreaCost, areaTypes[area].cost);
                if (m_defaultArea == SR_NAV_NO_AREA) {
                    m_defaultArea = area;
                }
            }
        }

        if (m_defaultArea == SR_NAV_NO_AREA) {
            SR_ERROR("NavigationRegion::Init() : no walkable area type!");
            return false;
        }

        uint32_t tileBits = 0;
        while ((1u << tileBits) < maxTiles) {
            ++tileBits;
        }

        if (tileBits > 20) {
            SR_ERROR("NavigationRegion::Init() : too many tiles: {}!", maxTiles);
            return false;
        }

        m_anchorPosition = anchorPosition;
        m_anchorRotation = anchorRotation;
        m_anchorInverseRotation = anchorRotation.Inverse();

        for (auto&& agentType : agentTypes) {
            auto&& pAgent = new AgentData();
            m_agents.push_back(pAgent);

            pAgent->info = agentType;

            NavMeshParams params;
            params.tileSize = NavTileBuilder::GetTileWorldSize(agentType);
            params.maxTiles = maxTiles;
            params.maxPolysPerTile = 1u << (22 - tileBits);

            if (!pAgent->navMesh.Init(params) || !pAgent->query.Init(pAgent->navMesh) || !pAgent->pathQueue.Init(pAgent->navMesh)) {
                SR_ERROR("NavigationRegion::Init() : failed to create navigation mesh for agent type '{}'!", agentType.name);
                Clear();
                return false;
            }

            const float_t horizontalExtent = agentType.radius * 2.f + agentType.cellSize * 2.f;
            const SR_MATH_NS::FVector3 searchExtents(horizontalExtent, agentType.height, horizontalExtent);
            pAgent->query.SetAreaCosts(areaCosts);
            pAgent->query.SetSearchExtents(searchExtents);
            pAgent->pathQueue.SetAreaCosts(areaCosts);
            pAgent->pathQueue.SetSearchExtents(searchExtents);
        }

        return true;
    }

    void NavigationRegion::Clear() {
        for (auto&& pAgent : m_agents) {
            delete pAgent;
        }
        m_agents.clear();
        m_areaNames.clear();
    }

    int32_t NavigationRegion::FindAreaType(SR_UTILS_NS::StringAtom name) const {
        for (SR_UTILS_NS::SizeType i = 0; i < m_areaNames.size(); ++i) {
            if (m_areaNames[i] == name) {
                return static_cast<int32_t>(i);
            }
        }

        return SR_ID_INVALID;
    }

    uint32_t NavigationRegion::SetVolumePassable(const NavConvexVolume& volume, bool isPassable) {
        uint32_t count = 0;
        for (auto&& pAgent : m_agents) {
            count += pAgent->navMesh.SetVolumePassable(volume, isPassable);
        }
        return count;
    }

    uint32_t NavigationRegion::SetVolumePassable(uint32_t agentType, const NavConvexVolume& volume, bool isPassable, int32_t tileX, int32_t tileZ) {
        if (!IsValidAgentType(agentType)) {
            return 0;
        }

        return m_agents[agentType]->navMesh.SetVolumePassable(volume, isPassable, tileX, tileZ);
    }

    int32_t NavigationRegion::FindAgentType(SR_UTILS_NS::StringAtom name) const {
        for (SR_UTILS_NS::SizeType i = 0; i < m_agents.size(); ++i) {
            if (m_agents[i]->info.name == name) {
                return static_cast<int32_t>(i);
            }
        }

        return SR_ID_INVALID;
    }

    const NavAgentTypeInfo& NavigationRegion::GetAgentType(uint32_t agentType) const {
        SRAssert(IsValidAgentType(agentType));
        return m_agents[agentType]->info;
    }

    const NavMesh& NavigationRegion::GetNavMesh(uint32_t agentType) const {
        SRAssert(IsValidAgentType(agentType));
        return m_agents[agentType]->navMesh;
    }

    SR_MATH_NS::FVector3 NavigationRegion::ToLocal(const SR_MATH_NS::FVector3& position) const {
        return m_anchorInverseRotation * (position - m_anchorPosition);
    }

    SR_MATH_NS::FVector3 NavigationRegion::ToWorld(const SR_MATH_NS::FVector3& localPosition) const {
        return m_anchorPosition + m_anchorRotation * localPosition;
    }

    SR_MATH_NS::FVector3 NavigationRegion::ToWorldDirection(const SR_MATH_NS::FVector3& localDirection) const {
        return m_anchorRotation * localDirection;
    }

    void NavigationRegion::GetTileCoord(uint32_t agentType, const SR_MATH_NS::FVector3& position, int32_t& tileX, int32_t& tileZ) const {
        tileX = 0;
        tileZ = 0;

        if (IsValidAgentType(agentType)) {
            m_agents[agentType]->navMesh.GetTileCoord(ToLocal(position), tileX, tileZ);
        }
    }

    NavTileBuildConfig NavigationRegion::GetBuildConfig(uint32_t agentType, int32_t tileX, int32_t tileZ) const {
        NavTileBuildConfig config;

        if (IsValidAgentType(agentType)) {
            auto&& agent = *m_agents[agentType];
            config.agentType = agent.info;
            config.origin = agent.navMesh.GetParams().origin;
            config.maxPolys = agent.navMesh.GetParams().maxPolysPerTile;
        }

        config.notWalkableAreaMask = m_notWalkableAreaMask;
        config.defaultArea = m_defaultArea;
        config.tileX = tileX;
        config.tileZ = tileZ;

        return config;
    }

    uint64_t NavigationRegion::MarkTileDirty(uint32_t agentType, int32_t tileX, int32_t tileZ) {
        if (!IsValidAgentType(agentType)) {
            return 0;
        }

        /// Счётчик общий на регион: у тайла, выгруженного и загруженного снова, ревизии не повторяются
        auto&& state = m_agents[agentType]->tiles[GetTileKey(tileX, tileZ)];
        state.revision = ++m_revisionCounter;
        return state.revision;
    }

    bool NavigationRegion::IsTileDirty(uint32_t agentType, int32_t tileX, int32_t tileZ) const {
        if (!IsValidAgentType(agentType)) {
            return false;
        }

        auto&& tiles = m_agents[agentType]->tiles;
        auto&& pIt = tiles.find(GetTileKey(tileX, tileZ));
        return pIt != tiles.end() && pIt->second.appliedRevision < pIt->second.revision;
    }

    uint64_t NavigationRegion::GetTileRevision(uint32_t agentType, int32_t tileX, int32_t tileZ) const {
        if (!IsValidAgentType(agentType)) {
            return 0;
        }

        auto&& tiles = m_agents[agentType]->tiles;
        auto&& pIt = tiles.find(GetTileKey(tileX, tileZ));
        return pIt != tiles.end() ? pIt->second.revision : 0;
    }

    bool NavigationRegion::ApplyTile(uint32_t agentType, int32_t tileX, int32_t tileZ, uint64_t revision, NavTileData&& data) {
        SR_TRACY_ZONE;

        if (!IsValidAgentType(agentType)) {
            return false;
        }

        if (!data.IsEmpty() && (data.GetTileX() != tileX || data.GetTileZ() != tileZ)) {
            SR_ERROR("NavigationRegion::ApplyTile() : tile data ({}, {}) is applied to tile ({}, {})!", data.GetTileX(), data.GetTileZ(), tileX, tileZ);
            return false;
        }

        auto&& agent = *m_agents[agentType];

        /// Тайл выгрузили, пока шла сборка: результат не применяется
        auto&& pIt = agent.tiles.find(GetTileKey(tileX, tileZ));
        if (pIt == agent.tiles.end()) {
            return false;
        }
        auto&& state = pIt->second;

        if (revision < state.appliedRevision) {
            return state.appliedRevision >= state.revision;
        }

        agent.navMesh.RemoveTile(tileX, tileZ);
        if (!data.IsEmpty() && !agent.navMesh.SetTile(std::move(data))) {
            SR_ERROR("NavigationRegion::ApplyTile() : failed to add tile ({}, {}) of agent type '{}'!", tileX, tileZ, agent.info.name);
            return false;
        }

        state.appliedRevision = revision;
        return state.appliedRevision >= state.revision;
    }

    void NavigationRegion::RemoveTile(uint32_t agentType, int32_t tileX, int32_t tileZ) {
        if (!IsValidAgentType(agentType)) {
            return;
        }

        auto&& agent = *m_agents[agentType];
        agent.navMesh.RemoveTile(tileX, tileZ);
        agent.tiles.erase(GetTileKey(tileX, tileZ));
    }

    bool NavigationRegion::FindPath(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavPath& path) const {
        path.Clear();

        if (!IsValidAgentType(agentType) || !m_agents[agentType]->query.FindPath(ToLocal(from), ToLocal(to), filter, path)) {
            return false;
        }

        for (auto&& point : path.points) {
            point.position = ToWorld(point.position);
        }

        return true;
    }

    bool NavigationRegion::FindNearestPoint(uint32_t agentType, const SR_MATH_NS::FVector3& point, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const {
        if (!IsValidAgentType(agentType) || !m_agents[agentType]->query.FindNearestPoint(ToLocal(point), filter, result)) {
            return false;
        }

        result = ToWorld(result);
        return true;
    }

    bool NavigationRegion::Raycast(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavRaycastHit& hit) const {
        if (!IsValidAgentType(agentType) || !m_agents[agentType]->query.Raycast(ToLocal(from), ToLocal(to), filter, hit)) {
            return false;
        }

        hit.position = ToWorld(hit.position);
        hit.normal = ToWorldDirection(hit.normal);
        return true;
    }

    bool NavigationRegion::FindRandomPoint(uint32_t agentType, const SR_MATH_NS::FVector3& center, float_t radius, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const {
        if (!IsValidAgentType(agentType) || !m_agents[agentType]->query.FindRandomPoint(ToLocal(center), radius, filter, result)) {
            return false;
        }

        result = ToWorld(result);
        return true;
    }

    const NavMeshQuery& NavigationRegion::GetQuery(uint32_t agentType) const {
        SRAssert(IsValidAgentType(agentType));
        return m_agents[agentType]->query;
    }

    NavPathQueue& NavigationRegion::GetPathQueue(uint32_t agentType) {
        SRAssert(IsValidAgentType(agentType));
        return m_agents[agentType]->pathQueue;
    }

    void NavigationRegion::UpdatePathQueues(uint32_t maxIterations) {
        SR_TRACY_ZONE;

        if (m_agents.empty()) {
            return;
        }

        const uint32_t iterations = SR_MAX(maxIterations / static_cast<uint32_t>(m_agents.size()), 1u);
        for (auto&& pAgent : m_agents) {
            pAgent->pathQueue.Update(iterations);
        }
    }

    uint64_t NavigationRegion::GetTileKey(int32_t tileX, int32_t tileZ) noexcept {
        return (static_cast<uint64_t>(static_cast<uint32_t>(tileX)) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(tileZ));
    }

    bool NavigationRegion::IsValidAgentType(uint32_t agentType) const {
        return agentType < m_agents.size();
    }
}
