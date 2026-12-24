//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_RECAST_NAV_CORRIDOR_IMPL_H
#define SR_ENGINE_NAVIGATION_RECAST_NAV_CORRIDOR_IMPL_H

#include <Navigation/NavCorridor.h>
#include <Navigation/Recast/NavMeshImpl.h>

/// Только для исходников модуля Navigation: заголовки Detour вне модуля недоступны
#ifdef SR_NAVIGATION_USE_RECAST
    #include <DetourLocalBoundary.h>
    #include <DetourPathCorridor.h>
#endif

namespace SR_NAVIGATION_NS {
    struct NavCorridor::Impl {
    #ifdef SR_NAVIGATION_USE_RECAST
        dtPathCorridor corridor;
        dtLocalBoundary boundary;
    #endif
        bool hasPath = false;
    };
}

#endif //SR_ENGINE_NAVIGATION_RECAST_NAV_CORRIDOR_IMPL_H
