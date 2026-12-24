//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavMesh.h>
#include <Navigation/NavTileBuilder.h>
#include <Navigation/NavTileInput.h>
#include <Navigation/Recast/NavMeshImpl.h>

namespace SR_NAVIGATION_NS {
    NavMesh::~NavMesh() {
        Clear();
    }

    bool NavMesh::IsSupported() noexcept {
    #ifdef SR_NAVIGATION_USE_RECAST
        return true;
    #else
        return false;
    #endif
    }

    bool NavMesh::Init(const NavMeshParams& params) {
        Clear();

        if (params.tileSize <= 0.f || params.maxTiles == 0 || params.maxPolysPerTile == 0) {
            SR_ERROR("NavMesh::Init() : invalid parameters! Tile size: {}, max tiles: {}, max polygons per tile: {}",
                params.tileSize, params.maxTiles, params.maxPolysPerTile
            );
            return false;
        }

    #ifdef SR_NAVIGATION_USE_RECAST
        dtNavMeshParams navMeshParams = { };
        navMeshParams.orig[0] = params.origin.x;
        navMeshParams.orig[1] = params.origin.y;
        navMeshParams.orig[2] = params.origin.z;
        navMeshParams.tileWidth = params.tileSize;
        navMeshParams.tileHeight = params.tileSize;
        navMeshParams.maxTiles = static_cast<int32_t>(params.maxTiles);
        navMeshParams.maxPolys = static_cast<int32_t>(params.maxPolysPerTile);

        dtNavMesh* pNavMesh = dtAllocNavMesh();
        if (!pNavMesh) {
            SR_ERROR("NavMesh::Init() : failed to allocate a navigation mesh!");
            return false;
        }

        const dtStatus status = pNavMesh->init(&navMeshParams);
        if (dtStatusFailed(status)) {
            SR_ERROR("NavMesh::Init() : failed to initialize a navigation mesh! Status: {}, max tiles: {}, max polygons per tile: {}",
                status, params.maxTiles, params.maxPolysPerTile
            );
            dtFreeNavMesh(pNavMesh);
            return false;
        }

        m_pImpl = new Impl();
        m_pImpl->pNavMesh = pNavMesh;
        m_params = params;

        return true;
    #else
        SR_WARN("NavMesh::Init() : navigation is not available, the engine is built without SR_NAVIGATION_USE_RECAST!");
        return false;
    #endif
    }

    void NavMesh::Clear() {
        if (!m_pImpl) {
            return;
        }

    #ifdef SR_NAVIGATION_USE_RECAST
        dtFreeNavMesh(m_pImpl->pNavMesh);
    #endif

        delete m_pImpl;
        m_pImpl = nullptr;
    }

    bool NavMesh::SetTile(NavTileData&& data) {
        if (!m_pImpl) {
            return false;
        }

        if (data.IsEmpty()) {
            return true;
        }

    #ifdef SR_NAVIGATION_USE_RECAST
        RemoveTile(data.GetTileX(), data.GetTileZ());

        dtTileRef tileRef = 0;
        const dtStatus status = m_pImpl->pNavMesh->addTile(data.m_pData, data.m_size, DT_TILE_FREE_DATA, 0, &tileRef);
        if (dtStatusFailed(status)) {
            SR_ERROR("NavMesh::SetTile() : failed to add tile ({}, {})! Status: {}, tiles: {} of {}",
                data.GetTileX(), data.GetTileZ(), status, GetTileCount(), GetMaxTiles()
            );
            return false;
        }

        data.m_pData = nullptr;
        data.m_size = 0;

        return true;
    #else
        return false;
    #endif
    }

    bool NavMesh::RemoveTile(int32_t tileX, int32_t tileZ) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return false;
        }

        const dtTileRef tileRef = m_pImpl->pNavMesh->getTileRefAt(tileX, tileZ, 0);
        if (tileRef == 0) {
            return false;
        }

        return dtStatusSucceed(m_pImpl->pNavMesh->removeTile(tileRef, nullptr, nullptr));
    #else
        return false;
    #endif
    }

    bool NavMesh::HasTile(int32_t tileX, int32_t tileZ) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        return m_pImpl && m_pImpl->pNavMesh->getTileAt(tileX, tileZ, 0) != nullptr;
    #else
        return false;
    #endif
    }

    uint32_t NavMesh::GetTileCount() const {
        uint32_t count = 0;

    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return 0;
        }

        const dtNavMesh& navMesh = *m_pImpl->pNavMesh;
        for (int32_t i = 0; i < navMesh.getMaxTiles(); ++i) {
            auto&& pTile = navMesh.getTile(i);
            if (pTile && pTile->header) {
                ++count;
            }
        }
    #endif

        return count;
    }

    uint32_t NavMesh::GetMaxTiles() const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            return static_cast<uint32_t>(m_pImpl->pNavMesh->getMaxTiles());
        }
    #endif

        return 0;
    }

    void NavMesh::ForEachTileEdge(int32_t tileX, int32_t tileZ,
        const SR_HTYPES_NS::Function<void(const SR_MATH_NS::FVector3&, const SR_MATH_NS::FVector3&, bool isBorder)>& callback) const
    {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return;
        }

        auto&& pTile = m_pImpl->pNavMesh->getTileAt(tileX, tileZ, 0);
        if (!pTile || !pTile->header) {
            return;
        }

        for (int32_t polyIndex = 0; polyIndex < pTile->header->polyCount; ++polyIndex) {
            auto&& poly = pTile->polys[polyIndex];
            if (poly.getType() != DT_POLYTYPE_GROUND) {
                continue;
            }

            for (uint8_t i = 0; i < poly.vertCount; ++i) {
                auto&& pA = &pTile->verts[poly.verts[i] * 3];
                auto&& pB = &pTile->verts[poly.verts[(i + 1) % poly.vertCount] * 3];

                // общее ребро двух полигонов тайла отдаётся один раз
                const uint16_t neighbour = poly.neis[i];
                const bool isInner = neighbour != 0 && (neighbour & DT_EXT_LINK) == 0;
                if (isInner && neighbour - 1 < polyIndex) {
                    continue;
                }

                callback(SR_MATH_NS::FVector3(pA[0], pA[1], pA[2]), SR_MATH_NS::FVector3(pB[0], pB[1], pB[2]), neighbour == 0);
            }
        }
    #endif
    }

    uint32_t NavMesh::SetVolumePassable(const NavConvexVolume& volume, bool isPassable) {
        if (volume.points.size() < 3) {
            return 0;
        }

        SR_MATH_NS::FVector3 min = volume.points[0];
        SR_MATH_NS::FVector3 max = volume.points[0];
        for (auto&& point : volume.points) {
            min = min.Min(point);
            max = max.Max(point);
        }

        int32_t minX = 0;
        int32_t minZ = 0;
        int32_t maxX = 0;
        int32_t maxZ = 0;
        GetTileCoord(min, minX, minZ);
        GetTileCoord(max, maxX, maxZ);

        uint32_t count = 0;
        for (int32_t tileX = minX; tileX <= maxX; ++tileX) {
            for (int32_t tileZ = minZ; tileZ <= maxZ; ++tileZ) {
                count += SetVolumePassable(volume, isPassable, tileX, tileZ);
            }
        }

        return count;
    }

    uint32_t NavMesh::SetVolumePassable(const NavConvexVolume& volume, bool isPassable, int32_t tileX, int32_t tileZ) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || volume.area >= SR_NAV_MAX_AREA_TYPES) {
            return 0;
        }

        auto&& navMesh = *m_pImpl->pNavMesh;
        auto&& pTile = navMesh.getTileAt(tileX, tileZ, 0);
        if (!pTile || !pTile->header) {
            return 0;
        }

        const auto areaId = static_cast<uint8_t>(volume.area + 1);
        const auto flags = static_cast<uint16_t>(isPassable ? (1u << volume.area) : 0u);
        const dtPolyRef base = navMesh.getPolyRefBase(pTile);

        uint32_t count = 0;
        for (int32_t polyIndex = 0; polyIndex < pTile->header->polyCount; ++polyIndex) {
            auto&& poly = pTile->polys[polyIndex];
            if (poly.getType() != DT_POLYTYPE_GROUND || poly.getArea() != areaId || poly.vertCount == 0) {
                continue;
            }

            SR_MATH_NS::FVector3 center;
            for (uint8_t i = 0; i < poly.vertCount; ++i) {
                auto&& pVertex = &pTile->verts[poly.verts[i] * 3];
                center += SR_MATH_NS::FVector3(pVertex[0], pVertex[1], pVertex[2]);
            }
            center /= static_cast<float_t>(poly.vertCount);

            if (!volume.Contains(center)) {
                continue;
            }

            navMesh.setPolyFlags(base | static_cast<dtPolyRef>(polyIndex), flags);
            ++count;
        }

        return count;
    #else
        return 0;
    #endif
    }

    void NavMesh::GetTileCoord(const SR_MATH_NS::FVector3& position, int32_t& tileX, int32_t& tileZ) const {
        tileX = static_cast<int32_t>(std::floor((position.x - m_params.origin.x) / m_params.tileSize));
        tileZ = static_cast<int32_t>(std::floor((position.z - m_params.origin.z) / m_params.tileSize));
    }
}
