//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_RECAST_NAV_MESH_IMPL_H
#define SR_ENGINE_NAVIGATION_RECAST_NAV_MESH_IMPL_H

#include <Navigation/NavMesh.h>

/// Только для исходников модуля Navigation: заголовки Detour вне модуля недоступны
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
}

#endif //SR_ENGINE_NAVIGATION_RECAST_NAV_MESH_IMPL_H
