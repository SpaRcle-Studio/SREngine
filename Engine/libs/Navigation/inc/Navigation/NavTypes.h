//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_TYPES_H
#define SR_ENGINE_NAVIGATION_NAV_TYPES_H

#include <Navigation/stdInclude.h>

#include <Utils/Math/Vector3.h>

namespace SR_NAVIGATION_NS {
    /// Область - бит флагов полигона Detour (16 бит), поэтому типов областей не больше 16
    static constexpr uint8_t SR_NAV_MAX_AREA_TYPES = 16;
    static constexpr uint8_t SR_NAV_NO_AREA = 0xFF;

    enum class NavPathStatus : uint8_t {
        NotFound,
        /// путь до ближайшей достижимой к цели точки
        Partial,
        Complete
    };

    struct NavPathPoint {
        SR_MATH_NS::FVector3 position;
        /// индекс типа области в NavigationSettings у отрезка, начинающегося в точке
        uint8_t area = SR_NAV_NO_AREA;
        bool isLink = false;
    };

    struct NavPath {
        void Clear() {
            status = NavPathStatus::NotFound;
            points.clear();
        }

        SR_NODISCARD bool IsFound() const noexcept { return status != NavPathStatus::NotFound; }

        NavPathStatus status = NavPathStatus::NotFound;
        SR_UTILS_NS::Vector<NavPathPoint> points;
    };

    struct NavQueryFilter {
        NavQueryFilter() {
            areaCosts.fill(1.f);
        }

        /// бит i - разрешён тип области i
        uint16_t areaMask = 0xFFFF;
        /// множители поверх NavAreaTypeInfo::cost
        std::array<float_t, SR_NAV_MAX_AREA_TYPES> areaCosts;
    };

    enum class NavPathRequestStatus : uint8_t {
        /// запроса нет: не создан, применён или отменён
        Unknown,
        Pending,
        Done,
        Failed
    };

    struct NavPathResultInfo {
        NavPathStatus status = NavPathStatus::NotFound;
        /// длина пути по прямым отрезкам
        float_t length = 0.f;
        /// длина, умноженная на стоимость областей отрезков
        float_t cost = 0.f;
        /// цель или ближайшая к ней достижимая точка
        SR_MATH_NS::FVector3 end;
    };

    struct NavRaycastHit {
        SR_MATH_NS::FVector3 position;
        SR_MATH_NS::FVector3 normal;
        /// доля пути до препятствия
        float_t fraction = 1.f;
        bool isHit = false;
    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_TYPES_H
