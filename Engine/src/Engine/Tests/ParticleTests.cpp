//
// Created by Monika on 30.11.2026.
//

#include <Engine/Tests/ParticleTests.h>

#include <Graphics/Particles/ParticleSimulation.h>
#include <Graphics/Particles/ParticleRibbon.h>

#include <Codegen/ParticleTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult ParticleTest::Run() {
        SR_TRACY_ZONE;

        if (!TestCurve())                { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestMinMaxCurve())          { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestGradient())             { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestSeedReproducibility())  { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestCollisionPlane())       { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestDeathEvents())          { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestChain())                { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestOrbital())              { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestRibbon())               { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestSmoothCurve())          { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestRingBuffer())           { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestExternalForces())       { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestWorldCollision())       { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestSubEmitterInheritance()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestManualEvents())         { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool ParticleTest::TestCurve() const {
        SR_GRAPH_NS::ParticleCurve empty;
        if (!SR_EQUALS(empty.Evaluate(0.5f), 0.f)) {
            SR_ERROR("ParticleTest::TestCurve() : empty curve must evaluate to zero!");
            return false;
        }

        const auto linear = SR_GRAPH_NS::ParticleCurve::Linear(0.f, 10.f);

        if (!SR_EQUALS(linear.Evaluate(0.5f), 5.f) || !SR_EQUALS(linear.Evaluate(0.25f), 2.5f)) {
            SR_ERROR("ParticleTest::TestCurve() : linear interpolation failed!");
            return false;
        }

        if (!SR_EQUALS(linear.Evaluate(-1.f), 0.f) || !SR_EQUALS(linear.Evaluate(2.f), 10.f)) {
            SR_ERROR("ParticleTest::TestCurve() : values outside of keys must be clamped!");
            return false;
        }

        SR_GRAPH_NS::ParticleCurve steps;
        steps.keys.emplace_back(0.f, 1.f);
        steps.keys.emplace_back(0.5f, 3.f);
        steps.keys.emplace_back(1.f, -1.f);

        if (!SR_EQUALS(steps.Evaluate(0.5f), 3.f) || !SR_EQUALS(steps.Evaluate(0.75f), 1.f)) {
            SR_ERROR("ParticleTest::TestCurve() : multi-key interpolation failed!");
            return false;
        }

        return true;
    }

    bool ParticleTest::TestMinMaxCurve() const {
        const SR_GRAPH_NS::ParticleMinMaxCurve constant(4.f);
        if (!SR_EQUALS(constant.Evaluate(0.3f, 0.9f), 4.f)) {
            SR_ERROR("ParticleTest::TestMinMaxCurve() : constant mode failed!");
            return false;
        }

        const SR_GRAPH_NS::ParticleMinMaxCurve randomConstants(2.f, 6.f);
        if (!SR_EQUALS(randomConstants.Evaluate(0.f, 0.25f), 3.f) || !SR_EQUALS(randomConstants.GetMaxValue(), 6.f)) {
            SR_ERROR("ParticleTest::TestMinMaxCurve() : random between constants failed!");
            return false;
        }

        const SR_GRAPH_NS::ParticleMinMaxCurve curve(SR_GRAPH_NS::ParticleCurve::Linear(0.f, 1.f), 2.f);
        if (!SR_EQUALS(curve.Evaluate(0.5f, 0.7f), 1.f) || !SR_EQUALS(curve.GetMaxValue(), 2.f)) {
            SR_ERROR("ParticleTest::TestMinMaxCurve() : curve mode failed!");
            return false;
        }

        SR_GRAPH_NS::ParticleMinMaxCurve randomCurves(SR_GRAPH_NS::ParticleCurve::Linear(0.f, 0.f), 1.f);
        randomCurves.mode = SR_GRAPH_NS::ParticleCurveMode::RandomBetweenCurves;
        randomCurves.curveMax = SR_GRAPH_NS::ParticleCurve::Linear(4.f, 4.f);

        if (!SR_EQUALS(randomCurves.Evaluate(0.5f, 0.5f), 2.f)) {
            SR_ERROR("ParticleTest::TestMinMaxCurve() : random between curves failed!");
            return false;
        }

        return true;
    }

    bool ParticleTest::TestGradient() const {
        SR_GRAPH_NS::ParticleGradient gradient;
        gradient.keys.emplace_back(0.f, SR_MATH_NS::FColor(0.f, 0.f, 0.f, 1.f));
        gradient.keys.emplace_back(1.f, SR_MATH_NS::FColor(1.f, 0.5f, 0.f, 0.f));

        const auto middle = gradient.Evaluate(0.5f);
        if (!SR_EQUALS(middle.x, 0.5f) || !SR_EQUALS(middle.y, 0.25f) || !SR_EQUALS(middle.z, 0.f) || !SR_EQUALS(middle.w, 0.5f)) {
            SR_ERROR("ParticleTest::TestGradient() : gradient interpolation failed!");
            return false;
        }

        SR_GRAPH_NS::ParticleMinMaxGradient randomColors(SR_MATH_NS::FColor(0.f, 0.f, 0.f, 0.f));
        randomColors.mode = SR_GRAPH_NS::ParticleGradientMode::RandomBetweenColors;
        randomColors.colorMax = SR_MATH_NS::FColor(1.f, 1.f, 1.f, 1.f);

        const auto quarter = randomColors.Evaluate(0.f, 0.25f);
        if (!SR_EQUALS(quarter.x, 0.25f) || !SR_EQUALS(quarter.w, 0.25f)) {
            SR_ERROR("ParticleTest::TestGradient() : random between colors failed!");
            return false;
        }

        return true;
    }

    bool ParticleTest::TestSeedReproducibility() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 42;
        pEffect->main.startSpeed = SR_GRAPH_NS::ParticleMinMaxCurve(1.f, 5.f);
        pEffect->main.startSize = SR_GRAPH_NS::ParticleMinMaxCurve(0.5f, 2.f);
        pEffect->main.gravityModifier = 1.f;
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(100.f);
        pEffect->shape.shapeType = SR_GRAPH_NS::ParticleShapeType::Sphere;
        pEffect->noise.enabled = true;
        pEffect->sizeOverLifetime.enabled = true;

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.gravity = SR_MATH_NS::FVector3(0.f, -9.81f, 0.f);
        context.deltaTime = 1.f / 60.f;

        const auto simulate = [&](SR_GRAPH_NS::ParticleSimulation& simulation) {
            simulation.Play(*pEffect, context);
            for (uint32_t i = 0; i < 60; ++i) {
                simulation.Simulate(*pEffect, context);
            }
        };

        SR_GRAPH_NS::ParticleSimulation first;
        SR_GRAPH_NS::ParticleSimulation second;

        simulate(first);
        simulate(second);

        auto&& firstParticles = first.GetParticles();
        auto&& secondParticles = second.GetParticles();

        if (firstParticles.count == 0 || firstParticles.count != secondParticles.count) {
            SR_ERROR("ParticleTest::TestSeedReproducibility() : particle count differs! {} vs {}", firstParticles.count, secondParticles.count);
            return false;
        }

        for (uint32_t i = 0; i < firstParticles.count; ++i) {
            auto&& left = firstParticles.positions[i];
            auto&& right = secondParticles.positions[i];

            if (!SR_EQUALS(left.x, right.x) || !SR_EQUALS(left.y, right.y) || !SR_EQUALS(left.z, right.z)) {
                SR_ERROR("ParticleTest::TestSeedReproducibility() : positions differ at particle {}!", i);
                return false;
            }

            if (!SR_EQUALS(firstParticles.sizes[i], secondParticles.sizes[i]) || firstParticles.seeds[i] != secondParticles.seeds[i]) {
                SR_ERROR("ParticleTest::TestSeedReproducibility() : attributes differ at particle {}!", i);
                return false;
            }
        }

        pEffect->main.randomSeed = 43;

        SR_GRAPH_NS::ParticleSimulation third;
        simulate(third);

        if (third.GetParticles().count > 0 && third.GetParticles().seeds[0] == firstParticles.seeds[0]) {
            SR_ERROR("ParticleTest::TestSeedReproducibility() : different seeds produced the same particles!");
            return false;
        }

        return true;
    }

    bool ParticleTest::TestCollisionPlane() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 7;
        pEffect->main.looping = false;
        pEffect->main.startSpeed = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->main.startSize = SR_GRAPH_NS::ParticleMinMaxCurve(0.2f);
        pEffect->main.gravityModifier = 1.f;
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->shape.shapeType = SR_GRAPH_NS::ParticleShapeType::Point;
        pEffect->shape.position = SR_MATH_NS::FVector3(0.f, 1.f, 0.f);

        pEffect->collision.enabled = true;
        pEffect->collision.bounce = 0.f;
        pEffect->collision.radiusScale = 0.5f;
        pEffect->collision.planes.emplace_back();

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.gravity = SR_MATH_NS::FVector3(0.f, -9.81f, 0.f);
        context.deltaTime = 1.f / 60.f;

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.Emit(*pEffect, context, 1);

        for (uint32_t i = 0; i < 120; ++i) {
            simulation.Simulate(*pEffect, context);
        }

        auto&& particles = simulation.GetParticles();
        if (particles.count != 1) {
            SR_ERROR("ParticleTest::TestCollisionPlane() : particle must survive the collision!");
            return false;
        }

        /// Радиус столкновения - половина размера
        if (particles.positions[0].y < 0.1f - 1e-3f) {
            SR_ERROR("ParticleTest::TestCollisionPlane() : particle fell through the plane! y = {}", particles.positions[0].y);
            return false;
        }

        return true;
    }

    bool ParticleTest::TestDeathEvents() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 11;
        pEffect->main.startLifetime = SR_GRAPH_NS::ParticleMinMaxCurve(0.05f);
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.deltaTime = 0.1f;
        context.eventsMask = 1U << static_cast<uint32_t>(SR_GRAPH_NS::ParticleSubEmitterEvent::Death);

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.Emit(*pEffect, context, 5);
        simulation.Simulate(*pEffect, context);

        const uint32_t deaths = simulation.GetEvents(SR_GRAPH_NS::ParticleSubEmitterEvent::Death).GetCount();
        const uint32_t births = simulation.GetEvents(SR_GRAPH_NS::ParticleSubEmitterEvent::Birth).GetCount();

        if (deaths != 5 || births != 0 || simulation.GetParticles().count != 0) {
            SR_ERROR("ParticleTest::TestDeathEvents() : expected 5 death events, got {} (births {})!", deaths, births);
            return false;
        }

        return true;
    }

    bool ParticleTest::TestChain() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 5;
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->shape.shapeType = SR_GRAPH_NS::ParticleShapeType::Point;

        pEffect->chain.enabled = true;
        pEffect->chain.length = SR_GRAPH_NS::ParticleMinMaxCurve(10.f);
        pEffect->chain.subdivisions = 3;
        pEffect->chain.maxBranches = 0;

        /// Плоскость над эмиттером, обращённая к нему: цепочка вверх длиной 10 обрывается на высоте 2
        pEffect->collision.enabled = true;
        pEffect->collision.planes.emplace_back();
        auto&& plane = pEffect->collision.planes.back();
        plane.point = SR_MATH_NS::FVector3(0.f, 2.f, 0.f);
        plane.normal = SR_MATH_NS::FVector3(0.f, -1.f, 0.f);

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.eventsMask = 1U << static_cast<uint32_t>(SR_GRAPH_NS::ParticleSubEmitterEvent::Collision);

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.Emit(*pEffect, context, 1);

        auto&& particles = simulation.GetParticles();
        if (particles.count != 9) {
            SR_ERROR("ParticleTest::TestChain() : expected 9 points, got {}!", particles.count);
            return false;
        }

        /// Точки идут от начала к концу, изломы только поперёк: последняя точка - в точке удара
        auto&& end = particles.positions[particles.count - 1];
        if (!SR_EQUALS_T(end.x, 0.f, 1e-3f) || !SR_EQUALS_T(end.y, 2.f, 1e-3f) || !SR_EQUALS_T(end.z, 0.f, 1e-3f)) {
            SR_ERROR("ParticleTest::TestChain() : chain must end at the plane! End: ({}, {}, {})", end.x, end.y, end.z);
            return false;
        }

        if ((particles.flags[particles.count - 1] & SR_GRAPH_NS::ParticleChainImpactFlag) == 0 || particles.ribbonIds[0] != particles.ribbonIds[particles.count - 1]) {
            SR_ERROR("ParticleTest::TestChain() : chain end must be an impact point of the same ribbon!");
            return false;
        }

        auto&& events = simulation.GetEvents(SR_GRAPH_NS::ParticleSubEmitterEvent::Collision);
        if (events.GetCount() != 1 || !SR_EQUALS_T(events.positions[0].y, 2.f, 1e-3f)) {
            SR_ERROR("ParticleTest::TestChain() : expected one impact event at the plane, got {}!", events.GetCount());
            return false;
        }

        return true;
    }

    bool ParticleTest::TestOrbital() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 3;
        pEffect->main.startSpeed = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->main.startLifetime = SR_GRAPH_NS::ParticleMinMaxCurve(10.f);
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->shape.shapeType = SR_GRAPH_NS::ParticleShapeType::Point;
        pEffect->shape.position = SR_MATH_NS::FVector3(1.f, 0.f, 0.f);

        pEffect->velocityOverLifetime.enabled = true;
        pEffect->velocityOverLifetime.orbitalY = SR_GRAPH_NS::ParticleMinMaxCurve(90.f);

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.deltaTime = 1.f / 60.f;

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.Emit(*pEffect, context, 1);

        for (uint32_t i = 0; i < 60; ++i) {
            simulation.Simulate(*pEffect, context);
        }

        /// Четверть оборота вокруг Y за секунду без ухода с окружности
        auto&& position = simulation.GetParticles().positions[0];
        if (!SR_EQUALS_T(position.x, 0.f, 1e-3f) || !SR_EQUALS_T(position.y, 0.f, 1e-3f) || !SR_EQUALS_T(position.z, -1.f, 1e-3f)) {
            SR_ERROR("ParticleTest::TestOrbital() : expected (0, 0, -1), got ({}, {}, {})!", position.x, position.y, position.z);
            return false;
        }

        return true;
    }

    bool ParticleTest::TestRibbon() const {
        /// Только поля, которые читает построитель: методы ParticleBuffer не экспортируются из модуля графики
        SR_GRAPH_NS::ParticleBuffer particles;
        particles.count = 5;
        particles.positions.resize(particles.count);
        particles.colors.resize(particles.count);
        particles.ages.resize(particles.count);
        particles.lifetimes.resize(particles.count);
        particles.sizes.resize(particles.count);
        particles.frames.resize(particles.count);
        particles.ribbonIds.resize(particles.count);
        particles.births.resize(particles.count);

        /// Две ленты вперемешку и не по порядку рождения
        const std::array<uint32_t, 5> ribbonIds = { 7, 3, 7, 3, 7 };
        const std::array<uint32_t, 5> births = { 2, 5, 0, 4, 1 };
        const std::array<SR_MATH_NS::FVector3, 5> positions = {
            SR_MATH_NS::FVector3(2.f, 0.f, 0.f),
            SR_MATH_NS::FVector3(0.f, 1.f, 0.f),
            SR_MATH_NS::FVector3(0.f, 0.f, 0.f),
            SR_MATH_NS::FVector3(0.f, 0.f, 0.f),
            SR_MATH_NS::FVector3(1.f, 0.f, 0.f)
        };

        for (uint32_t i = 0; i < particles.count; ++i) {
            particles.ribbonIds[i] = ribbonIds[i];
            particles.births[i] = births[i];
            particles.positions[i] = positions[i];
            particles.lifetimes[i] = 1.f;
            particles.ages[i] = 0.f;
            particles.sizes[i] = 1.f;
        }

        SR_GRAPH_NS::ParticleRibbonBuilder builder;
        builder.Build(particles, SR_GRAPH_NS::ParticleMinMaxCurve(1.f));

        if (builder.GetPointsCount() != 5) {
            SR_ERROR("ParticleTest::TestRibbon() : expected 5 points, got {}!", builder.GetPointsCount());
            return false;
        }

        const SR_GRAPH_NS::ParticleRibbonPoint* pPoints = builder.GetPoints();

        if (!pPoints[0].isRibbonStart || pPoints[1].isRibbonStart || !pPoints[2].isRibbonStart || pPoints[3].isRibbonStart || pPoints[4].isRibbonStart) {
            SR_ERROR("ParticleTest::TestRibbon() : ribbons must be split by ribbon id!");
            return false;
        }

        if (!SR_EQUALS(pPoints[2].position.x, 0.f) || !SR_EQUALS(pPoints[3].position.x, 1.f) || !SR_EQUALS(pPoints[4].position.x, 2.f)) {
            SR_ERROR("ParticleTest::TestRibbon() : points must follow birth order!");
            return false;
        }

        /// U - от головы (самой молодой точки) к хвосту
        if (!SR_EQUALS(pPoints[2].u, 1.f) || !SR_EQUALS(pPoints[3].u, 0.5f) || !SR_EQUALS(pPoints[4].u, 0.f)) {
            SR_ERROR("ParticleTest::TestRibbon() : wrong U along the ribbon: {}, {}, {}!", pPoints[2].u, pPoints[3].u, pPoints[4].u);
            return false;
        }

        if (!SR_EQUALS(pPoints[3].tangent.x, 1.f) || !SR_EQUALS(pPoints[0].tangent.y, 1.f)) {
            SR_ERROR("ParticleTest::TestRibbon() : wrong tangents!");
            return false;
        }

        return true;
    }

    bool ParticleTest::TestSmoothCurve() const {
        SR_GRAPH_NS::ParticleCurve curve;
        curve.smooth = true;
        curve.keys.emplace_back(0.f, 0.f);
        curve.keys.emplace_back(0.5f, 1.f);
        curve.keys.emplace_back(1.f, 0.f);

        if (!SR_EQUALS(curve.Evaluate(0.5f), 1.f) || !SR_EQUALS(curve.Evaluate(0.f), 0.f) || !SR_EQUALS(curve.Evaluate(1.f), 0.f)) {
            SR_ERROR("ParticleTest::TestSmoothCurve() : smooth curve must pass through its keys!");
            return false;
        }

        /// Гладкая кривая выше отрезка у вершины и нигде не выходит за значения ключей
        if (curve.Evaluate(0.25f) <= 0.5f + 1e-3f) {
            SR_ERROR("ParticleTest::TestSmoothCurve() : smooth curve is not smooth: {}", curve.Evaluate(0.25f));
            return false;
        }

        for (uint32_t i = 0; i <= 100; ++i) {
            const float_t value = curve.Evaluate(static_cast<float_t>(i) / 100.f);
            if (value > 1.f + 1e-4f || value < -1e-4f) {
                SR_ERROR("ParticleTest::TestSmoothCurve() : smooth curve overshoots: {} at {}", value, i);
                return false;
            }
        }

        return true;
    }

    bool ParticleTest::TestRingBuffer() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 13;
        pEffect->main.maxParticles = 5;
        pEffect->main.startLifetime = SR_GRAPH_NS::ParticleMinMaxCurve(0.1f);
        pEffect->main.ringBufferMode = SR_GRAPH_NS::ParticleRingBufferMode::PauseUntilReplaced;
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.deltaTime = 0.05f;

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.Emit(*pEffect, context, 5);

        for (uint32_t i = 0; i < 20; ++i) {
            simulation.Simulate(*pEffect, context);
        }

        if (simulation.GetParticles().count != 5) {
            SR_ERROR("ParticleTest::TestRingBuffer() : particles must stay alive until replaced, got {}!", simulation.GetParticles().count);
            return false;
        }

        simulation.Emit(*pEffect, context, 3);

        auto&& particles = simulation.GetParticles();
        uint32_t newParticles = 0;
        for (uint32_t i = 0; i < particles.count; ++i) {
            if (SR_EQUALS(particles.ages[i], 0.f)) {
                ++newParticles;
            }
        }

        if (particles.count != 5 || newParticles != 3) {
            SR_ERROR("ParticleTest::TestRingBuffer() : new particles must replace the oldest! Count: {}, new: {}", particles.count, newParticles);
            return false;
        }

        return true;
    }

    bool ParticleTest::TestExternalForces() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 17;
        pEffect->main.startSpeed = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->shape.shapeType = SR_GRAPH_NS::ParticleShapeType::Point;
        pEffect->shape.position = SR_MATH_NS::FVector3(2.f, 0.f, 0.f);
        pEffect->externalForces.enabled = true;

        /// Поле притягивает к началу координат; второе поле вне досягаемости не действует
        SR_UTILS_NS::Vector<SR_GRAPH_NS::ParticleForceFieldData> fields;
        fields.resize(2);
        fields[0].extents = SR_MATH_NS::FVector3(10.f, 10.f, 10.f);
        fields[0].gravity = 5.f;
        fields[1].center = SR_MATH_NS::FVector3(100.f, 0.f, 0.f);
        fields[1].inverseMatrix = SR_MATH_NS::Matrix4x4::FromTranslate(SR_MATH_NS::FVector3(-100.f, 0.f, 0.f));
        fields[1].extents = SR_MATH_NS::FVector3(1.f, 1.f, 1.f);
        fields[1].directional = SR_MATH_NS::FVector3(0.f, 100.f, 0.f);

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.deltaTime = 0.1f;
        context.pForceFields = &fields;

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.Emit(*pEffect, context, 1);
        simulation.Simulate(*pEffect, context);

        auto&& velocity = simulation.GetParticles().velocities[0];
        if (!SR_EQUALS_T(velocity.x, -0.5f, 1e-3f) || !SR_EQUALS_T(velocity.y, 0.f, 1e-3f)) {
            SR_ERROR("ParticleTest::TestExternalForces() : expected velocity (-0.5, 0, 0), got ({}, {}, {})!", velocity.x, velocity.y, velocity.z);
            return false;
        }

        /// Вихрь раскручивает неподвижную частицу и удерживает её на орбите, а не выбрасывает из поля
        SR_UTILS_NS::Vector<SR_GRAPH_NS::ParticleForceFieldData> vortex;
        vortex.resize(1);
        vortex[0].extents = SR_MATH_NS::FVector3(10.f, 10.f, 10.f);
        vortex[0].rotationSpeed = static_cast<float_t>(SR_PI / 2.0);
        vortex[0].rotationAttraction = 3.f;

        pEffect->main.startLifetime = SR_GRAPH_NS::ParticleMinMaxCurve(10.f);
        context.deltaTime = 1.f / 60.f;
        context.pForceFields = &vortex;

        SR_GRAPH_NS::ParticleSimulation vortexSimulation;
        vortexSimulation.Play(*pEffect, context);
        vortexSimulation.Emit(*pEffect, context, 1);

        for (uint32_t i = 0; i < 300; ++i) {
            vortexSimulation.Simulate(*pEffect, context);
        }

        auto&& orbitPosition = vortexSimulation.GetParticles().positions[0];
        auto&& orbitVelocity = vortexSimulation.GetParticles().velocities[0];
        const float_t orbitRadius = SR_MATH_NS::FVector3(orbitPosition.x, 0.f, orbitPosition.z).Length();

        /// Пока частица раскручивается, орбита немного сжимается; целевая скорость на радиусе 2 - π м/с
        if (orbitRadius < 1.4f || orbitRadius > 2.5f || orbitVelocity.Length() < 2.f) {
            SR_ERROR("ParticleTest::TestExternalForces() : vortex lost the particle! Radius: {}, speed: {}", orbitRadius, orbitVelocity.Length());
            return false;
        }

        /// Ветер разгоняет частицу до своей скорости и не мешает ей падать
        pEffect->main.gravityModifier = 1.f;
        pEffect->externalForces.windInfluence = 4.f;
        context.pForceFields = nullptr;
        context.gravity = SR_MATH_NS::FVector3(0.f, -10.f, 0.f);
        context.wind = SR_MATH_NS::FVector3(6.f, 0.f, 0.f);

        SR_GRAPH_NS::ParticleSimulation windSimulation;
        windSimulation.Play(*pEffect, context);
        windSimulation.Emit(*pEffect, context, 1);

        for (uint32_t i = 0; i < 180; ++i) {
            windSimulation.Simulate(*pEffect, context);
        }

        auto&& windVelocity = windSimulation.GetParticles().velocities[0];
        if (!SR_EQUALS_T(windVelocity.x, 6.f, 0.01f) || windVelocity.y > -25.f) {
            SR_ERROR("ParticleTest::TestExternalForces() : wind velocity is wrong, got ({}, {}, {})!", windVelocity.x, windVelocity.y, windVelocity.z);
            return false;
        }

        return true;
    }

    /// Пол y = 0 вместо физики сцены
    class ParticleTestGroundCollider final : public SR_GRAPH_NS::ParticleWorldCollider {
    public:
        bool Raycast(const SR_MATH_NS::FVector3& origin, const SR_MATH_NS::FVector3& direction, float_t distance,
            const SR_UTILS_NS::LayerMask&, SR_MATH_NS::FVector3& hitPosition, SR_MATH_NS::FVector3& hitNormal
        ) override {
            if (origin.y < 0.f || direction.y > -1e-6f) {
                return false;
            }

            const float_t hitDistance = origin.y / -direction.y;
            if (hitDistance > distance) {
                return false;
            }

            hitPosition = origin + direction * hitDistance;
            hitNormal = SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
            return true;
        }
    };

    bool ParticleTest::TestWorldCollision() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 19;
        pEffect->main.startSpeed = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->main.startSize = SR_GRAPH_NS::ParticleMinMaxCurve(0.2f);
        pEffect->main.gravityModifier = 1.f;
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);
        pEffect->shape.shapeType = SR_GRAPH_NS::ParticleShapeType::Point;
        pEffect->shape.position = SR_MATH_NS::FVector3(0.f, 1.f, 0.f);

        pEffect->collision.enabled = true;
        pEffect->collision.type = SR_GRAPH_NS::ParticleCollisionType::World;
        pEffect->collision.bounce = 0.f;
        pEffect->collision.radiusScale = 0.5f;

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.gravity = SR_MATH_NS::FVector3(0.f, -9.81f, 0.f);
        context.deltaTime = 1.f / 60.f;
        context.eventsMask = 1U << static_cast<uint32_t>(SR_GRAPH_NS::ParticleSubEmitterEvent::Collision);

        /// Глобальный коллайдер подменяется на время теста и возвращается обратно
        ParticleTestGroundCollider collider;
        auto&& pPreviousCollider = SR_GRAPH_NS::ParticleWorldCollider::GetInstance();
        SR_GRAPH_NS::ParticleWorldCollider::SetInstance(&collider);

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.Emit(*pEffect, context, 1);

        uint32_t collisions = 0;
        for (uint32_t i = 0; i < 120; ++i) {
            simulation.Simulate(*pEffect, context);
            collisions += simulation.GetEvents(SR_GRAPH_NS::ParticleSubEmitterEvent::Collision).GetCount();
        }

        SR_GRAPH_NS::ParticleWorldCollider::SetInstance(pPreviousCollider);

        auto&& particles = simulation.GetParticles();
        if (particles.count != 1 || collisions == 0) {
            SR_ERROR("ParticleTest::TestWorldCollision() : particle must hit the ground! Count: {}, collisions: {}", particles.count, collisions);
            return false;
        }

        if (particles.positions[0].y < 0.1f - 1e-3f) {
            SR_ERROR("ParticleTest::TestWorldCollision() : particle fell through the ground! y = {}", particles.positions[0].y);
            return false;
        }

        return true;
    }

    bool ParticleTest::TestSubEmitterInheritance() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 23;
        pEffect->main.startLifetime = SR_GRAPH_NS::ParticleMinMaxCurve(2.f);
        pEffect->main.startSize = SR_GRAPH_NS::ParticleMinMaxCurve(1.f);
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);

        SR_GRAPH_NS::ParticleSimulationContext context;

        SR_GRAPH_NS::ParticleSpawnOrigin origin;
        origin.attributes.color = SR_MATH_NS::FVector4(1.f, 0.f, 0.f, 0.5f);
        origin.attributes.size = 3.f;
        origin.attributes.lifetime01 = 0.25f;
        origin.inheritColor = true;
        origin.inheritSize = true;
        origin.inheritLifetime = true;

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.EmitAt(*pEffect, context, origin, 1);

        auto&& particles = simulation.GetParticles();
        if (particles.count != 1) {
            SR_ERROR("ParticleTest::TestSubEmitterInheritance() : expected one particle!");
            return false;
        }

        auto&& color = particles.startColors[0];
        if (!SR_EQUALS(color.x, 1.f) || !SR_EQUALS(color.y, 0.f) || !SR_EQUALS(color.w, 0.5f)) {
            SR_ERROR("ParticleTest::TestSubEmitterInheritance() : color is not inherited!");
            return false;
        }

        if (!SR_EQUALS(particles.startSizes[0], 3.f) || !SR_EQUALS(particles.startSizesYZ[0].y, 3.f) || !SR_EQUALS(particles.lifetimes[0], 0.5f)) {
            SR_ERROR("ParticleTest::TestSubEmitterInheritance() : size or lifetime is not inherited! Size: {}, lifetime: {}", particles.startSizes[0], particles.lifetimes[0]);
            return false;
        }

        return true;
    }

    bool ParticleTest::TestManualEvents() const {
        SR_GRAPH_NS::ParticleEffect::Ptr pEffect = SRNew<SR_GRAPH_NS::ParticleEffect>();

        pEffect->main.randomSeed = 29;
        pEffect->emission.rateOverTime = SR_GRAPH_NS::ParticleMinMaxCurve(0.f);

        SR_GRAPH_NS::ParticleSimulationContext context;
        context.deltaTime = 1.f / 60.f;

        SR_GRAPH_NS::ParticleSimulation simulation;
        simulation.Play(*pEffect, context);
        simulation.Emit(*pEffect, context, 2);
        simulation.AddManualEvent(*pEffect, context, 1);
        simulation.AddManualEvent(*pEffect, context, 5);

        /// Шаг симуляции очищает события кадра, но не Manual: их ещё не прочитали дочерние эмиттеры
        simulation.Simulate(*pEffect, context);

        if (simulation.GetEvents(SR_GRAPH_NS::ParticleSubEmitterEvent::Manual).GetCount() != 1) {
            SR_ERROR("ParticleTest::TestManualEvents() : expected one manual event!");
            return false;
        }

        simulation.ClearManualEvents();

        if (simulation.GetEvents(SR_GRAPH_NS::ParticleSubEmitterEvent::Manual).GetCount() != 0) {
            SR_ERROR("ParticleTest::TestManualEvents() : manual events must be cleared!");
            return false;
        }

        return true;
    }
}
