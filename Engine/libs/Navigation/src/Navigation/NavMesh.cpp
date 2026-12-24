//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavMesh.h>

#ifdef SR_NAVIGATION_USE_RECAST
    #include <DetourNavMesh.h>
    #include <DetourStatus.h>
#endif

namespace SR_NAVIGATION_NS {
    struct NavMesh::Impl {
    #ifdef SR_NAVIGATION_USE_RECAST
        dtNavMesh* pNavMesh = nullptr;
    #endif
    };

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

    uint32_t NavMesh::GetMaxTiles() const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            return static_cast<uint32_t>(m_pImpl->pNavMesh->getMaxTiles());
        }
    #endif

        return 0;
    }
}
