//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_AVOIDANCE_H
#define SR_ENGINE_NAVIGATION_NAV_AVOIDANCE_H

#include <Navigation/NavCorridor.h>

namespace SR_NAVIGATION_NS {
    /// Скорость агента с обходом соседей и краёв сетки (выборка скоростей Detour) в плоскости XZ координат сетки.
    /// Один объект на поток: соседи и края копятся от Reset до Sample
    class SR_NAVIGATION_DLL_API NavAvoidance final : public SR_UTILS_NS::NonCopyable {
        struct Impl;
    public:
        ~NavAvoidance() override;

    public:
        bool Init(uint32_t maxNeighbors = 8, uint32_t maxSegments = 16);
        void Clear();

        void Reset();
        void AddNeighbor(const SR_MATH_NS::FVector3& position, float_t radius, const SR_MATH_NS::FVector3& velocity, const SR_MATH_NS::FVector3& desiredVelocity);
        /// Края сетки коридора вблизи агента; края за спиной агента пропускаются
        void AddBoundary(const NavCorridor& corridor, const SR_MATH_NS::FVector3& position);

        /// Скорость не больше maxSpeed, близкая к desiredVelocity, без столкновений на горизонте нескольких секунд
        SR_NODISCARD SR_MATH_NS::FVector3 Sample(const SR_MATH_NS::FVector3& position, float_t radius, float_t maxSpeed,
            const SR_MATH_NS::FVector3& velocity, const SR_MATH_NS::FVector3& desiredVelocity);

    private:
        Impl* m_pImpl = nullptr;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_AVOIDANCE_H
