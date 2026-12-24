//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_RECAST_NAV_MESH_IMPL_H
#define SR_ENGINE_NAVIGATION_RECAST_NAV_MESH_IMPL_H

#include <Navigation/NavMesh.h>
#include <Navigation/NavMeshQuery.h>

#include <Utils/Common/Numeric.h>

/// Только для исходников модуля Navigation: заголовки Detour вне модуля недоступны
#ifdef SR_NAVIGATION_USE_RECAST
    #include <DetourNavMesh.h>
    #include <DetourNavMeshQuery.h>
    #include <DetourStatus.h>
#endif

namespace SR_NAVIGATION_NS {
    struct NavMesh::Impl {
    #ifdef SR_NAVIGATION_USE_RECAST
        dtNavMesh* pNavMesh = nullptr;
    #endif
    };

    struct NavMeshQuery::Impl {
    #ifdef SR_NAVIGATION_USE_RECAST
        dtNavMeshQuery* pQuery = nullptr;
        const dtNavMesh* pNavMesh = nullptr;

        static void FillFilter(const NavQueryFilter& filter, const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& areaCosts, dtQueryFilter& result) {
            result.setIncludeFlags(filter.areaMask);
            result.setExcludeFlags(0);
            for (uint8_t area = 0; area < SR_NAV_MAX_AREA_TYPES; ++area) {
                result.setAreaCost(area + 1, areaCosts[area] * filter.areaCosts[area]);
            }
        }

        /// SR_NAV_NO_AREA - полигона нет или его область вне типов областей
        SR_NODISCARD static uint8_t GetPolyAreaType(const dtNavMesh& navMesh, dtPolyRef polyRef) {
            uint8_t areaId = 0;
            if (polyRef == 0 || dtStatusFailed(navMesh.getPolyArea(polyRef, &areaId)) || areaId == 0 || areaId > SR_NAV_MAX_AREA_TYPES) {
                return SR_NAV_NO_AREA;
            }
            return static_cast<uint8_t>(areaId - 1);
        }

        /// [0, 1) для случайных запросов Detour
        static float_t RandomFloat() {
            const float_t value = SR_UTILS_NS::Random::Instance().Float(0.f, 1.f);
            return value < 1.f ? value : 0.f;
        }
    #endif
    };
}

#endif //SR_ENGINE_NAVIGATION_RECAST_NAV_MESH_IMPL_H
