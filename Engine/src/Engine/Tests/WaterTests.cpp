//
// Created by Monika on 09.12.2026.
//

#include <Engine/Tests/WaterTests.h>
#include <Engine/World/WaterSimulation.h>

#include <Codegen/WaterTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    using WaterTestSolidFunction = SR_HTYPES_NS::Function<bool(const SR_MATH_NS::IVector3& point)>;

    static constexpr float_t WATER_TEST_BASE_HEIGHT = 1000.f;

    static SR_MATH_NS::IVector3 WaterTestPoint(const WaterSimulationBlock& block, int32_t index) {
        constexpr int32_t size = WaterSimulationBlock::SIZE;
        return block.coord * size + SR_MATH_NS::IVector3(index % size, (index / size) % size, index / (size * size));
    }

    static float_t WaterTestHeight(const SR_MATH_NS::IVector3& point, const SR_MATH_NS::FVector3& up) {
        const SR_MATH_NS::FVector3 position(static_cast<float_t>(point.x), static_cast<float_t>(point.y), static_cast<float_t>(point.z));
        return WATER_TEST_BASE_HEIGHT + position.Dot(up);
    }

    static void WaterTestSetup(WaterSimulationBlock& block, const SR_MATH_NS::FVector3& up, const WaterTestSolidFunction& isSolid) {
        for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
            const SR_MATH_NS::IVector3 point = WaterTestPoint(block, index);
            block.height[index] = WaterTestHeight(point, up);
            block.ground[index] = isSolid(point) ? 1.f : 0.f;
        }
    }

    static bool WaterTestIsBoxWall(const SR_MATH_NS::IVector3& point) {
        constexpr int32_t last = WaterSimulationBlock::SIZE - 1;
        return point.x <= 0 || point.y <= 0 || point.z <= 0 || point.x >= last || point.y >= last || point.z >= last;
    }

    static void WaterTestTick(WaterSimulation& simulation, uint32_t ticks) {
        for (uint32_t i = 0; i < ticks; ++i) {
            simulation.Tick(WaterSimulation::BoundaryFunction());
        }
    }

    /// Наибольший потенциал клеток с водой в столбце (x, z) по y
    static float_t WaterTestColumnLevel(const WaterSimulation& simulation, const WaterSimulationBlock& block, int32_t x, int32_t z) {
        float_t level = -1.f;
        for (int32_t y = 0; y < WaterSimulationBlock::SIZE; ++y) {
            const int32_t index = WaterSimulation::GetIndex(x, y, z);
            if (block.mass[index] > 0) {
                level = std::max(level, simulation.GetPotential(block, index));
            }
        }
        return level;
    }

    /// Тик, на котором блок затих; 0 - не затих за maxTicks
    static uint32_t WaterTestCalmTick(WaterSimulation& simulation, uint32_t maxTicks) {
        for (uint32_t tick = 1; tick <= maxTicks; ++tick) {
            simulation.Tick(WaterSimulation::BoundaryFunction());
            if (!simulation.GetCalmBlocks().empty()) {
                return tick;
            }
        }
        return 0;
    }

    SR_UTILS_NS::TestExecutionResult WaterTest::Run() {
        SR_TRACY_ZONE;

        if (!TestFalling())              { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestCommunicatingVessels()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestTiltedGravity())        { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestReservoir())            { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestWakeRequest())          { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestSleep())                { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool WaterTest::TestFalling() const {
        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));
        WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), WaterTestIsBoxWall);

        block.mass[WaterSimulation::GetIndex(5, 12, 5)] = WaterSimulation::UNIT;
        const int64_t totalMass = simulation.GetTotalMass();

        WaterTestTick(simulation, 12);

        int64_t bottomMass = 0;
        for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
            if (WaterTestPoint(block, index).y == 1) {
                bottomMass += block.mass[index];
            }
        }

        if (bottomMass != totalMass) {
            SR_ERROR("WaterTest::TestFalling() : water must fall to the floor in a tick per cell without spreading on the way! Bottom mass: {}, total: {}",
                bottomMass, totalMass);
            return false;
        }

        WaterTestTick(simulation, 200);

        if (simulation.GetTotalMass() != totalMass) {
            SR_ERROR("WaterTest::TestFalling() : mass is not conserved!");
            return false;
        }

        return true;
    }

    bool WaterTest::TestCommunicatingVessels() const {
        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));

        /// Две шахты x = 2 и x = 12, соединённые каналом по дну
        WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), [](const SR_MATH_NS::IVector3& point) {
            if (point.z != 8 || point.y < 1 || point.y > 14) {
                return true;
            }
            if (point.x == 2 || point.x == 12) {
                return false;
            }
            return !(point.y == 1 && point.x > 2 && point.x < 12);
        });

        for (int32_t x = 2; x <= 12; ++x) {
            block.mass[WaterSimulation::GetIndex(x, 1, 8)] = WaterSimulation::UNIT;
        }
        for (int32_t y = 2; y <= 14; ++y) {
            block.mass[WaterSimulation::GetIndex(2, y, 8)] = WaterSimulation::UNIT;
        }

        const int64_t totalMass = simulation.GetTotalMass();

        WaterTestTick(simulation, 2000);

        if (simulation.GetTotalMass() != totalMass) {
            SR_ERROR("WaterTest::TestCommunicatingVessels() : mass is not conserved!");
            return false;
        }

        const float_t left = WaterTestColumnLevel(simulation, block, 2, 8);
        const float_t right = WaterTestColumnLevel(simulation, block, 12, 8);

        /// 13 объёмов над каналом поровну в две шахты подняли бы поверхность на 6.5 клетки над верхом канала (1.5);
        /// около двух объёмов сжато давлением в глубине
        const float_t expected = WATER_TEST_BASE_HEIGHT + 7.f;

        if (std::abs(left - right) > 0.05f || std::abs(left - expected) > 0.5f) {
            SR_ERROR("WaterTest::TestCommunicatingVessels() : levels must be equal! Left: {}, right: {}",
                left - WATER_TEST_BASE_HEIGHT, right - WATER_TEST_BASE_HEIGHT);
            return false;
        }

        return true;
    }

    bool WaterTest::TestTiltedGravity() const {
        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));

        const SR_MATH_NS::FVector3 up = SR_MATH_NS::FVector3(1.f, 2.f, 0.5f).Normalized();
        const SR_MATH_NS::FVector3 center(8.f);

        /// Чаша: шар с плоским дном поперёк "вверх"
        WaterTestSetup(block, up, [&up, &center](const SR_MATH_NS::IVector3& point) {
            const SR_MATH_NS::FVector3 offset = SR_MATH_NS::FVector3(static_cast<float_t>(point.x), static_cast<float_t>(point.y), static_cast<float_t>(point.z)) - center;
            return WaterTestIsBoxWall(point) || offset.Length() > 6.5f || offset.Dot(up) < -3.f;
        });

        for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
            const SR_MATH_NS::IVector3 point = WaterTestPoint(block, index);
            const SR_MATH_NS::FVector3 offset = SR_MATH_NS::FVector3(static_cast<float_t>(point.x), static_cast<float_t>(point.y), static_cast<float_t>(point.z)) - center;
            /// Вода косым слоем: выравниваться ей приходится вдоль наклонной к сетке "вверх"
            if (block.ground[index] < 0.5f && offset.x > 0.f && offset.Dot(up) < 2.f) {
                block.mass[index] = WaterSimulation::UNIT;
            }
        }

        const int64_t totalMass = simulation.GetTotalMass();

        WaterTestTick(simulation, 1500);

        if (simulation.GetTotalMass() != totalMass) {
            SR_ERROR("WaterTest::TestTiltedGravity() : mass is not conserved!");
            return false;
        }

        float_t minLevel = std::numeric_limits<float_t>::max();
        float_t maxLevel = std::numeric_limits<float_t>::lowest();

        for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
            const float_t fill = WaterSimulation::GetFill(block, index);
            if (fill < 0.1f || fill > 0.9f) {
                continue;
            }
            const float_t level = simulation.GetPotential(block, index);
            minLevel = std::min(minLevel, level);
            maxLevel = std::max(maxLevel, level);
        }

        if (maxLevel < minLevel || maxLevel - minLevel > 0.5f) {
            SR_ERROR("WaterTest::TestTiltedGravity() : the surface must be level across the tilted grid! Spread: {}", maxLevel - minLevel);
            return false;
        }

        const uint32_t calmTick = WaterTestCalmTick(simulation, 3000);
        if (calmTick == 0) {
            SR_ERROR("WaterTest::TestTiltedGravity() : water on a tilted grid must become calm!");
            return false;
        }

        return true;
    }

    bool WaterTest::TestReservoir() const {
        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));
        WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), WaterTestIsBoxWall);

        /// Стенка x = 1 - водоём с поверхностью на середине клетки y = 6
        const float_t reservoirLevel = WATER_TEST_BASE_HEIGHT + 6.f;
        for (int32_t z = 1; z < WaterSimulationBlock::SIZE - 1; ++z) {
            for (int32_t y = 1; y < WaterSimulationBlock::SIZE - 1; ++y) {
                block.reservoirLevel[WaterSimulation::GetIndex(1, y, z)] = reservoirLevel;
            }
        }

        WaterTestTick(simulation, 1500);

        const float_t deep = WaterSimulation::GetFill(block, WaterSimulation::GetIndex(12, 3, 7));
        const float_t surface = WaterSimulation::GetFill(block, WaterSimulation::GetIndex(12, 6, 7));
        const float_t above = WaterSimulation::GetFill(block, WaterSimulation::GetIndex(12, 8, 7));

        if (deep < 0.99f || std::abs(surface - 0.5f) > 0.1f || above > 0.01f) {
            SR_ERROR("WaterTest::TestReservoir() : water must stand at the reservoir level! Deep: {}, surface: {}, above: {}", deep, surface, above);
            return false;
        }

        /// Резервуар не держит воду в движении: наполненный от него блок затихает
        const uint32_t calmTick = WaterTestCalmTick(simulation, 3000);
        if (calmTick == 0) {
            SR_ERROR("WaterTest::TestReservoir() : water filled from a reservoir must become calm!");
            return false;
        }

        return true;
    }

    bool WaterTest::TestWakeRequest() const {
        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));

        const SR_MATH_NS::FVector3 up(0.f, 1.f, 0.f);
        auto&& isSolid = [](const SR_MATH_NS::IVector3& point) {
            return point.y <= 0;
        };
        WaterTestSetup(block, up, isSolid);

        block.mass[WaterSimulation::GetIndex(WaterSimulationBlock::SIZE - 1, 1, 8)] = WaterSimulation::UNIT;
        const int64_t totalMass = simulation.GetTotalMass();

        simulation.Tick([&up, &isSolid](const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell) {
            cell.height = WaterTestHeight(point, up);
            cell.ground = isSolid(point) ? 1.f : 0.f;
            return true;
        });

        auto&& requests = simulation.GetWakeRequests();
        if (requests.size() != 1 || requests[0] != SR_MATH_NS::IVector3(1, 0, 0)) {
            SR_ERROR("WaterTest::TestWakeRequest() : flow into an inactive block must request only that block!");
            return false;
        }

        if (simulation.GetTotalMass() != totalMass) {
            SR_ERROR("WaterTest::TestWakeRequest() : water must not leave into an inactive block!");
            return false;
        }

        return true;
    }

    bool WaterTest::TestSleep() const {
        /// Обрушение столба воды: мелкое и глубокое, где почти вся вода под давлением
        for (int32_t depth : { 8, 14 }) {
            WaterSimulation simulation;
            simulation.SetSleepTicks(40);

            auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));
            WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), WaterTestIsBoxWall);

            for (int32_t z = 1; z <= 14; ++z) {
                for (int32_t x = 1; x <= 14; ++x) {
                    for (int32_t y = 1; y <= depth; ++y) {
                        block.mass[WaterSimulation::GetIndex(x, y, z)] = (x < 5 || y <= depth / 2) ? WaterSimulation::UNIT : 0;
                    }
                }
            }

            const int64_t totalMass = simulation.GetTotalMass();
            const uint32_t calmTick = WaterTestCalmTick(simulation, 4000);

            if (calmTick == 0) {
                SR_ERROR("WaterTest::TestSleep() : settled water must become calm! Depth: {}", depth);
                return false;
            }

            if (simulation.GetTotalMass() != totalMass) {
                SR_ERROR("WaterTest::TestSleep() : mass is not conserved!");
                return false;
            }

            SR_LOG("WaterTest::TestSleep() : water {} cells deep became calm in {} ticks", depth, calmTick);
        }

        return true;
    }
}
