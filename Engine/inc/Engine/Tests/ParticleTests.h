//
// Created by Monika on 30.11.2026.
//

#ifndef SR_ENGINE_TESTS_PARTICLE_TESTS_H
#define SR_ENGINE_TESTS_PARTICLE_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Кривые, градиенты, воспроизводимость симуляции по seed, столкновения и события частиц.
    class ParticleTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestCurve() const;
        SR_NODISCARD bool TestMinMaxCurve() const;
        SR_NODISCARD bool TestGradient() const;
        SR_NODISCARD bool TestSeedReproducibility() const;
        SR_NODISCARD bool TestCollisionPlane() const;
        SR_NODISCARD bool TestDeathEvents() const;
        SR_NODISCARD bool TestChain() const;
        SR_NODISCARD bool TestOrbital() const;
        SR_NODISCARD bool TestRibbon() const;
        SR_NODISCARD bool TestSmoothCurve() const;
        SR_NODISCARD bool TestRingBuffer() const;
        SR_NODISCARD bool TestExternalForces() const;
        SR_NODISCARD bool TestWorldCollision() const;
        SR_NODISCARD bool TestSubEmitterInheritance() const;
        SR_NODISCARD bool TestManualEvents() const;

    };
}

#endif //SR_ENGINE_TESTS_PARTICLE_TESTS_H
