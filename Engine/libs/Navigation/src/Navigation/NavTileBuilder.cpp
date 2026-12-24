//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavTileBuilder.h>

#ifdef SR_NAVIGATION_USE_RECAST
    #include <Recast.h>
    #include <DetourAlloc.h>
    #include <DetourNavMesh.h>
    #include <DetourNavMeshBuilder.h>
#endif

namespace SR_NAVIGATION_NS {
    NavTileData::~NavTileData() {
        Free();
    }

    NavTileData::NavTileData(NavTileData&& other) noexcept
        : m_pData(other.m_pData)
        , m_size(other.m_size)
        , m_tileX(other.m_tileX)
        , m_tileZ(other.m_tileZ)
    {
        other.m_pData = nullptr;
        other.m_size = 0;
    }

    NavTileData& NavTileData::operator=(NavTileData&& other) noexcept {
        if (this != &other) {
            Free();

            m_pData = other.m_pData;
            m_size = other.m_size;
            m_tileX = other.m_tileX;
            m_tileZ = other.m_tileZ;

            other.m_pData = nullptr;
            other.m_size = 0;
        }

        return *this;
    }

    void NavTileData::Free() {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pData) {
            dtFree(m_pData);
        }
    #endif

        m_pData = nullptr;
        m_size = 0;
    }

    float_t NavTileBuilder::GetTileWorldSize(const NavAgentTypeInfo& agentType) {
        if (agentType.cellSize <= 0.f) {
            return agentType.tileSize;
        }

        return std::ceil(agentType.tileSize / agentType.cellSize) * agentType.cellSize;
    }

    bool NavTileBuilder::Build(const NavTileBuildConfig& config, const NavTileInput& input, NavTileData& result) {
        SR_TRACY_ZONE;

        result = NavTileData();

    #ifdef SR_NAVIGATION_USE_RECAST
        static_assert(sizeof(SR_MATH_NS::FVector3) == sizeof(float_t) * 3, "Recast reads vertices as packed float triples");

        auto&& agent = config.agentType;
        const float_t cellSize = agent.cellSize;
        const float_t cellHeight = agent.cellHeight;

        if (cellSize <= 0.f || cellHeight <= 0.f || agent.tileSize < cellSize || agent.radius < 0.f || agent.height <= 0.f ||
            agent.maxSlope < 0.f || agent.maxSlope >= 90.f || config.defaultArea >= SR_NAV_MAX_AREA_TYPES)
        {
            SR_ERROR("NavTileBuilder::Build() : invalid agent type '{}'! Cell: {} x {}, tile: {}, radius: {}, height: {}, slope: {}, default area: {}",
                agent.name, cellSize, cellHeight, agent.tileSize, agent.radius, agent.height, agent.maxSlope, config.defaultArea
            );
            return false;
        }

        if (input.IsEmpty()) {
            return true;
        }

        const auto walkableHeight = static_cast<int32_t>(std::ceil(agent.height / cellHeight));
        const auto walkableClimb = static_cast<int32_t>(std::floor(agent.maxClimb / cellHeight));
        const auto walkableRadius = static_cast<int32_t>(std::ceil(agent.radius / cellSize));
        const auto tileCells = static_cast<int32_t>(std::ceil(agent.tileSize / cellSize));
        // полигоны у края тайла должны видеть соседей за краем на радиус агента, иначе тайлы не стыкуются
        const int32_t borderSize = walkableRadius + 3;
        const int32_t gridSize = tileCells + borderSize * 2;
        const float_t border = static_cast<float_t>(borderSize) * cellSize;

        const SR_MATH_NS::AABB inputBounds = input.GetBounds();
        const float_t tileWorldSize = GetTileWorldSize(agent);
        const float_t tileMinX = config.origin.x + static_cast<float_t>(config.tileX) * tileWorldSize;
        const float_t tileMinZ = config.origin.z + static_cast<float_t>(config.tileZ) * tileWorldSize;

        float_t boundsMin[3] = { tileMinX - border, inputBounds.min.y, tileMinZ - border };
        float_t boundsMax[3] = { tileMinX + tileWorldSize + border, inputBounds.max.y + agent.height, tileMinZ + tileWorldSize + border };

        if (inputBounds.max.x < boundsMin[0] || inputBounds.min.x > boundsMax[0] || inputBounds.max.z < boundsMin[2] || inputBounds.min.z > boundsMax[2]) {
            return true;
        }

        /// Высота клетки Recast - 13 бит: выше сетка обрезается и наверху появляется ложная поверхность
        static constexpr float_t SR_NAV_MAX_SPAN_HEIGHT = 8000.f;
        if ((boundsMax[1] - boundsMin[1]) / cellHeight > SR_NAV_MAX_SPAN_HEIGHT) {
            SR_WARN("NavTileBuilder::Build() : tile ({}, {}) input is {} m high, more than {} cells of {} m: the top is cut off",
                config.tileX, config.tileZ, boundsMax[1] - boundsMin[1], SR_NAV_MAX_SPAN_HEIGHT, cellHeight
            );
            boundsMax[1] = boundsMin[1] + SR_NAV_MAX_SPAN_HEIGHT * cellHeight;
        }

        struct RecastData {
            ~RecastData() {
                rcFreeHeightField(pHeightfield);
                rcFreeCompactHeightfield(pCompact);
                rcFreeContourSet(pContours);
                rcFreePolyMesh(pPolyMesh);
                rcFreePolyMeshDetail(pDetailMesh);
            }

            rcHeightfield* pHeightfield = nullptr;
            rcCompactHeightfield* pCompact = nullptr;
            rcContourSet* pContours = nullptr;
            rcPolyMesh* pPolyMesh = nullptr;
            rcPolyMeshDetail* pDetailMesh = nullptr;
        } data;

        rcContext context(false);

        auto&& vertices = input.GetVertices();
        auto&& indices = input.GetIndices();
        auto&& pVertices = vertices[0].coord;
        const auto vertexCount = static_cast<int32_t>(vertices.size());
        const auto triangleCount = static_cast<int32_t>(indices.size() / 3);

        data.pHeightfield = rcAllocHeightfield();
        if (!data.pHeightfield || !rcCreateHeightfield(&context, *data.pHeightfield, gridSize, gridSize, boundsMin, boundsMax, cellSize, cellHeight)) {
            SR_ERROR("NavTileBuilder::Build() : failed to create a heightfield {}x{} for tile ({}, {})!", gridSize, gridSize, config.tileX, config.tileZ);
            return false;
        }

        {
            SR_TRACY_ZONE_N("Rasterize");

            SR_UTILS_NS::Vector<uint8_t> triangleAreas;
            triangleAreas.resize(triangleCount, RC_NULL_AREA);
            rcMarkWalkableTriangles(&context, agent.maxSlope, pVertices, vertexCount, indices.data(), triangleCount, triangleAreas.data());

            if (!rcRasterizeTriangles(&context, pVertices, vertexCount, indices.data(), triangleAreas.data(), triangleCount, *data.pHeightfield, walkableClimb)) {
                SR_ERROR("NavTileBuilder::Build() : failed to rasterize {} triangles for tile ({}, {})!", triangleCount, config.tileX, config.tileZ);
                return false;
            }

            rcFilterLowHangingWalkableObstacles(&context, walkableClimb, *data.pHeightfield);
            rcFilterLedgeSpans(&context, walkableHeight, walkableClimb, *data.pHeightfield);
            rcFilterWalkableLowHeightSpans(&context, walkableHeight, *data.pHeightfield);
        }

        data.pCompact = rcAllocCompactHeightfield();
        if (!data.pCompact || !rcBuildCompactHeightfield(&context, walkableHeight, walkableClimb, *data.pHeightfield, *data.pCompact)) {
            SR_ERROR("NavTileBuilder::Build() : failed to build a compact heightfield for tile ({}, {})!", config.tileX, config.tileZ);
            return false;
        }

        rcFreeHeightField(data.pHeightfield);
        data.pHeightfield = nullptr;

        SR_UTILS_NS::Vector<float_t> volumePoints;
        auto&& markVolumes = [&](bool isNotWalkablePass) {
            for (auto&& volume : input.GetVolumes()) {
                if (volume.area >= SR_NAV_MAX_AREA_TYPES) {
                    SR_ERROR("NavTileBuilder::Build() : volume area {} is out of range!", volume.area);
                    continue;
                }

                const bool isNotWalkable = (config.notWalkableAreaMask & (1u << volume.area)) != 0;
                if (isNotWalkable != isNotWalkablePass) {
                    continue;
                }

                volumePoints.clear();
                for (auto&& point : volume.points) {
                    volumePoints.push_back(point.x);
                    volumePoints.push_back(point.y);
                    volumePoints.push_back(point.z);
                }

                const auto areaId = static_cast<uint8_t>(isNotWalkable ? RC_NULL_AREA : volume.area + 1);
                rcMarkConvexPolyArea(&context, volumePoints.data(), static_cast<int32_t>(volume.points.size()), volume.minY, volume.maxY, areaId, *data.pCompact);
            }
        };

        /// Непроходимое вырезается до эрозии: край сетки отступает от него на радиус агента
        markVolumes(true);

        if (walkableRadius > 0 && !rcErodeWalkableArea(&context, walkableRadius, *data.pCompact)) {
            SR_ERROR("NavTileBuilder::Build() : failed to erode walkable area for tile ({}, {})!", config.tileX, config.tileZ);
            return false;
        }

        {
            SR_TRACY_ZONE_N("Areas");

            markVolumes(false);

            // Recast помечает проходимое RC_WALKABLE_AREA, в полигоны идёт номер области
            const auto defaultAreaId = static_cast<uint8_t>(config.defaultArea + 1);
            for (int32_t i = 0; i < data.pCompact->spanCount; ++i) {
                if (data.pCompact->areas[i] == RC_WALKABLE_AREA) {
                    data.pCompact->areas[i] = defaultAreaId;
                }
            }
        }

        {
            SR_TRACY_ZONE_N("Regions");

            if (!rcBuildDistanceField(&context, *data.pCompact) || !rcBuildRegions(&context, *data.pCompact, borderSize, 8 * 8, 20 * 20)) {
                SR_ERROR("NavTileBuilder::Build() : failed to build regions for tile ({}, {})!", config.tileX, config.tileZ);
                return false;
            }
        }

        data.pContours = rcAllocContourSet();
        if (!data.pContours || !rcBuildContours(&context, *data.pCompact, 1.3f, static_cast<int32_t>(12.f / cellSize), *data.pContours)) {
            SR_ERROR("NavTileBuilder::Build() : failed to build contours for tile ({}, {})!", config.tileX, config.tileZ);
            return false;
        }

        if (data.pContours->nconts == 0) {
            return true;
        }

        data.pPolyMesh = rcAllocPolyMesh();
        if (!data.pPolyMesh || !rcBuildPolyMesh(&context, *data.pContours, DT_VERTS_PER_POLYGON, *data.pPolyMesh)) {
            SR_ERROR("NavTileBuilder::Build() : failed to build a polygon mesh for tile ({}, {})!", config.tileX, config.tileZ);
            return false;
        }

        data.pDetailMesh = rcAllocPolyMeshDetail();
        if (!data.pDetailMesh || !rcBuildPolyMeshDetail(&context, *data.pPolyMesh, *data.pCompact, cellSize * 6.f, cellHeight, *data.pDetailMesh)) {
            SR_ERROR("NavTileBuilder::Build() : failed to build a detail mesh for tile ({}, {})!", config.tileX, config.tileZ);
            return false;
        }

        auto&& polyMesh = *data.pPolyMesh;
        if (polyMesh.npolys == 0) {
            return true;
        }

        for (int32_t i = 0; i < polyMesh.npolys; ++i) {
            const uint8_t areaId = polyMesh.areas[i];
            polyMesh.flags[i] = (areaId > 0 && areaId <= SR_NAV_MAX_AREA_TYPES) ? static_cast<uint16_t>(1u << (areaId - 1)) : 0;
        }

        auto&& links = input.GetLinks();
        SR_UTILS_NS::Vector<float_t> linkVertices;
        SR_UTILS_NS::Vector<float_t> linkRadii;
        SR_UTILS_NS::Vector<uint16_t> linkFlags;
        SR_UTILS_NS::Vector<uint8_t> linkAreas;
        SR_UTILS_NS::Vector<uint8_t> linkDirections;
        SR_UTILS_NS::Vector<uint32_t> linkIds;

        for (SR_UTILS_NS::SizeType i = 0; i < links.size(); ++i) {
            auto&& link = links[i];
            if ((config.notWalkableAreaMask & (1u << link.area)) != 0) {
                continue;
            }

            for (auto&& point : { link.start, link.end }) {
                linkVertices.push_back(point.x);
                linkVertices.push_back(point.y);
                linkVertices.push_back(point.z);
            }

            linkRadii.push_back(link.radius);
            linkFlags.push_back(static_cast<uint16_t>(1u << link.area));
            linkAreas.push_back(static_cast<uint8_t>(link.area + 1));
            linkDirections.push_back(link.isBidirectional ? DT_OFFMESH_CON_BIDIR : 0);
            linkIds.push_back(static_cast<uint32_t>(i));
        }

        /// Detour не добавит тайл с полигонами сверх своего предела, а старый тайл к этому времени уже удалён
        if (config.maxPolys > 0 && static_cast<uint32_t>(polyMesh.npolys) + static_cast<uint32_t>(linkRadii.size()) > config.maxPolys) {
            SR_ERROR("NavTileBuilder::Build() : tile ({}, {}) has {} polygons and {} links, the limit is {}! Increase cellSize or decrease tileSize of agent type '{}'",
                config.tileX, config.tileZ, polyMesh.npolys, linkRadii.size(), config.maxPolys, agent.name
            );
            return false;
        }

        dtNavMeshCreateParams params = { };
        /// Detour оставляет связи, начало которых лежит в этом тайле
        params.offMeshConVerts = linkVertices.data();
        params.offMeshConRad = linkRadii.data();
        params.offMeshConFlags = linkFlags.data();
        params.offMeshConAreas = linkAreas.data();
        params.offMeshConDir = linkDirections.data();
        params.offMeshConUserID = linkIds.data();
        params.offMeshConCount = static_cast<int32_t>(linkRadii.size());
        params.verts = polyMesh.verts;
        params.vertCount = polyMesh.nverts;
        params.polys = polyMesh.polys;
        params.polyAreas = polyMesh.areas;
        params.polyFlags = polyMesh.flags;
        params.polyCount = polyMesh.npolys;
        params.nvp = polyMesh.nvp;
        params.detailMeshes = data.pDetailMesh->meshes;
        params.detailVerts = data.pDetailMesh->verts;
        params.detailVertsCount = data.pDetailMesh->nverts;
        params.detailTris = data.pDetailMesh->tris;
        params.detailTriCount = data.pDetailMesh->ntris;
        params.walkableHeight = agent.height;
        params.walkableRadius = agent.radius;
        params.walkableClimb = agent.maxClimb;
        params.tileX = config.tileX;
        params.tileY = config.tileZ;
        params.tileLayer = 0;
        rcVcopy(params.bmin, polyMesh.bmin);
        rcVcopy(params.bmax, polyMesh.bmax);
        params.cs = cellSize;
        params.ch = cellHeight;
        params.buildBvTree = true;

        unsigned char* pTileData = nullptr;
        int32_t tileDataSize = 0;
        if (!dtCreateNavMeshData(&params, &pTileData, &tileDataSize)) {
            SR_ERROR("NavTileBuilder::Build() : failed to create navigation data for tile ({}, {}), polygons: {}!", config.tileX, config.tileZ, polyMesh.npolys);
            return false;
        }

        result.m_pData = pTileData;
        result.m_size = tileDataSize;
        result.m_tileX = config.tileX;
        result.m_tileZ = config.tileZ;

        return true;
    #else
        SR_WARN("NavTileBuilder::Build() : navigation is not available, the engine is built without SR_NAVIGATION_USE_RECAST!");
        return false;
    #endif
    }
}
