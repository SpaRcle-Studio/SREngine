//
// Created by Monika on 09.12.2026.
//

#include <Engine/Tests/WaterTests.h>
#include <Engine/World/WaterSimulation.h>
#include <Engine/World/WaterLakes.h>
#include <Engine/World/WaterSimulationWorker.h>
#include <Engine/World/WaterStore.h>
#include <Engine/World/WaterProjectiles.h>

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

        /// Все проверки независимы: по одному прогону видно все сломанные
        bool isSuccess = TestFalling();
        isSuccess = TestCommunicatingVessels() && isSuccess;
        isSuccess = TestTiltedGravity() && isSuccess;
        isSuccess = TestReservoir() && isSuccess;
        isSuccess = TestReservoirExchange() && isSuccess;
        isSuccess = TestWakeRequest() && isSuccess;
        isSuccess = TestSleep() && isSuccess;
        isSuccess = TestThinFilm() && isSuccess;
        isSuccess = TestExternalChange() && isSuccess;
        isSuccess = TestParallelOrder() && isSuccess;
        isSuccess = TestStore() && isSuccess;
        isSuccess = TestProjectileDetach() && isSuccess;

        return isSuccess ? SR_UTILS_NS::TestExecutionResult::Success : SR_UTILS_NS::TestExecutionResult::Error;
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

        return TestDeepTiltedBowl();
    }

    bool WaterTest::TestDeepTiltedBowl() const {
        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));

        const SR_MATH_NS::FVector3 up = SR_MATH_NS::FVector3(1.f, 2.f, 0.5f).Normalized();
        const SR_MATH_NS::FVector3 center(8.f);

        /// Грунт как у террейна: доля клетки под ним плавно меняется у стенки чаши
        for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
            const SR_MATH_NS::IVector3 point = WaterTestPoint(block, index);
            const SR_MATH_NS::FVector3 offset = SR_MATH_NS::FVector3(static_cast<float_t>(point.x), static_cast<float_t>(point.y), static_cast<float_t>(point.z)) - center;
            const float_t outside = std::max(offset.Length() - 7.f, -3.f - offset.Dot(up));

            block.height[index] = WaterTestHeight(point, up);
            block.ground[index] = WaterTestIsBoxWall(point) ? 1.f : std::clamp(0.5f + outside, 0.f, 1.f);
        }

        /// Глубокая вода с одного края: обрушение, почти вся вода под давлением
        for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
            const SR_MATH_NS::IVector3 point = WaterTestPoint(block, index);
            const SR_MATH_NS::FVector3 offset = SR_MATH_NS::FVector3(static_cast<float_t>(point.x), static_cast<float_t>(point.y), static_cast<float_t>(point.z)) - center;
            if (offset.x > 1.f && offset.Dot(up) < 3.f) {
                block.mass[index] = static_cast<int32_t>((1.f - block.ground[index]) * static_cast<float_t>(WaterSimulation::UNIT));
            }
        }

        const int64_t totalMass = simulation.GetTotalMass();
        const uint32_t calmTick = WaterTestCalmTick(simulation, 4000);

        if (simulation.GetTotalMass() != totalMass) {
            SR_ERROR("WaterTest::TestDeepTiltedBowl() : mass is not conserved!");
            return false;
        }

        if (calmTick == 0) {
            int32_t worstFlow = 0;
            for (int32_t i = 0; i < 200; ++i) {
                simulation.Tick(WaterSimulation::BoundaryFunction());
                worstFlow = std::max(worstFlow, block.maxFlow);
            }
            SR_ERROR("WaterTest::TestDeepTiltedBowl() : deep water on a tilted grid must become calm! Max flow: {}", worstFlow);
            return false;
        }

        SR_LOG("WaterTest::TestDeepTiltedBowl() : became calm in {} ticks", calmTick);

        return TestSleepingBlocks();
    }

    bool WaterTest::TestSleepingBlocks() const {
        /// Как WaterSystem: затихший блок уходит из симуляции с точной массой, поток в него будит его
        struct WorldBlock {
            SR_MATH_NS::IVector3 coord;
            std::array<float_t, WaterSimulationBlock::VOLUME> height = { };
            std::array<float_t, WaterSimulationBlock::VOLUME> ground = { };
            std::array<int32_t, WaterSimulationBlock::VOLUME> mass = { };
        };

        const SR_MATH_NS::FVector3 up = SR_MATH_NS::FVector3(1.f, 2.f, 0.5f).Normalized();
        const SR_MATH_NS::FVector3 center(16.f, 8.f, 8.f);

        SR_UTILS_NS::Vector<WorldBlock> world;
        world.resize(2);
        world[0].coord = SR_MATH_NS::IVector3(0, 0, 0);
        world[1].coord = SR_MATH_NS::IVector3(1, 0, 0);

        for (auto&& worldBlock : world) {
            for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
                constexpr int32_t size = WaterSimulationBlock::SIZE;
                const SR_MATH_NS::IVector3 point = worldBlock.coord * size + SR_MATH_NS::IVector3(index % size, (index / size) % size, index / (size * size));
                const SR_MATH_NS::FVector3 offset = SR_MATH_NS::FVector3(static_cast<float_t>(point.x), static_cast<float_t>(point.y), static_cast<float_t>(point.z)) - center;
                const float_t outside = std::max(offset.Length() - 7.f, -3.f - offset.Dot(up));
                const bool isWall = point.y <= 0 || point.z <= 0 || point.y >= size - 1 || point.z >= size - 1 || point.x <= 0 || point.x >= size * 2 - 1;

                worldBlock.height[index] = WaterTestHeight(point, up);
                worldBlock.ground[index] = isWall ? 1.f : std::clamp(0.5f + outside, 0.f, 1.f);
                if (offset.x > 1.f && offset.Dot(up) < 3.f) {
                    worldBlock.mass[index] = static_cast<int32_t>((1.f - worldBlock.ground[index]) * static_cast<float_t>(WaterSimulation::UNIT));
                }
            }
        }

        auto&& findWorld = [&world](const SR_MATH_NS::IVector3& coord) -> WorldBlock* {
            for (auto&& worldBlock : world) {
                if (worldBlock.coord == coord) {
                    return &worldBlock;
                }
            }
            return nullptr;
        };

        WaterSimulation simulation;
        auto&& activate = [&](const SR_MATH_NS::IVector3& coord) {
            WorldBlock* pWorld = findWorld(coord);
            auto&& block = simulation.Activate(coord);
            block.height = pWorld->height;
            block.ground = pWorld->ground;
            block.mass = pWorld->mass;
        };

        int64_t totalMass = 0;
        for (auto&& worldBlock : world) {
            for (auto&& mass : worldBlock.mass) {
                totalMass += mass;
            }
            activate(worldBlock.coord);
        }

        auto&& boundary = [&findWorld](const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell) {
            constexpr int32_t size = WaterSimulationBlock::SIZE;
            const SR_MATH_NS::IVector3 coord(point.x >= 0 ? point.x / size : (point.x - size + 1) / size, point.y >= 0 ? point.y / size : -1, point.z >= 0 ? point.z / size : -1);
            WorldBlock* pWorld = (point.y >= 0 && point.z >= 0 && point.y < size && point.z < size) ? findWorld(coord) : nullptr;
            if (!pWorld) {
                return false;
            }
            const SR_MATH_NS::IVector3 local = point - coord * size;
            const int32_t index = WaterSimulation::GetIndex(local.x, local.y, local.z);
            cell.height = pWorld->height[index];
            cell.ground = pWorld->ground[index];
            cell.mass = static_cast<float_t>(pWorld->mass[index]) / static_cast<float_t>(WaterSimulation::UNIT);
            return true;
        };

        uint32_t quietTicks = 0;
        uint32_t wakes = 0;
        uint32_t tick = 0;
        for (; tick < 8000 && quietTicks < 400; ++tick) {
            simulation.Tick(boundary);

            for (auto&& coord : simulation.GetCalmBlocks()) {
                findWorld(coord)->mass = simulation.FindBlock(coord)->mass;
                simulation.Deactivate(coord);
            }
            for (auto&& coord : simulation.GetWakeRequests()) {
                if (findWorld(coord) && !simulation.FindBlock(coord)) {
                    activate(coord);
                    ++wakes;
                }
            }

            quietTicks = simulation.GetBlocks().empty() ? quietTicks + 1 : 0;

        }

        int64_t finalMass = simulation.GetTotalMass();
        for (auto&& worldBlock : world) {
            if (!simulation.FindBlock(worldBlock.coord)) {
                for (auto&& mass : worldBlock.mass) {
                    finalMass += mass;
                }
            }
        }

        if (finalMass != totalMass) {
            SR_ERROR("WaterTest::TestSleepingBlocks() : mass is not conserved across sleep and wake! Before: {}, after: {}", totalMass, finalMass);
            return false;
        }

        if (quietTicks < 400) {
            SR_ERROR("WaterTest::TestSleepingBlocks() : blocks keep waking each other! Wakes: {}", wakes);
            return false;
        }

        SR_LOG("WaterTest::TestSleepingBlocks() : all blocks asleep after {} ticks, wakes: {}", tick, wakes);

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

    bool WaterTest::TestReservoirExchange() const {
        constexpr uint32_t lakeId = 7;

        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));
        WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), WaterTestIsBoxWall);

        for (int32_t z = 1; z < WaterSimulationBlock::SIZE - 1; ++z) {
            for (int32_t y = 1; y < WaterSimulationBlock::SIZE - 1; ++y) {
                const int32_t index = WaterSimulation::GetIndex(1, y, z);
                block.reservoirLevel[index] = WATER_TEST_BASE_HEIGHT + 6.f;
                block.reservoirId[index] = lakeId;
            }
        }

        /// Вся вода блока, кроме резервуара, пришла из него: масса равна ушедшему из водоёма
        int64_t exchanged = 0;
        for (uint32_t tick = 0; tick < 600; ++tick) {
            simulation.Tick(WaterSimulation::BoundaryFunction());
            auto&& exchange = simulation.GetReservoirExchange();
            auto&& pIt = exchange.find(lakeId);
            if (pIt != exchange.end()) {
                exchanged += pIt->second.mass;
            }
        }

        const int64_t total = simulation.GetTotalMass();
        if (total <= 0 || total != -exchanged) {
            SR_ERROR("WaterTest::TestReservoirExchange() : the exchange must match the water taken from the reservoir! Mass: {}, exchange: {}", total, exchanged);
            return false;
        }

        /// Плоское дно на 2 м ниже уровня, 100 клеток по 1 м²: 50 м³ опускают уровень на 0.5 м
        WaterLakes lakes;
        auto&& lake = lakes.Touch(lakeId, SR_MATH_NS::IVector3(0));
        lake.level = 100.f;
        lake.hasLevel = true;
        lake.surveyQueue.clear();
        for (uint32_t cell = 0; cell < 100; ++cell) {
            lakes.AddSurveyCell(lake, 98.f, 101.f, 1.f);
        }
        lakes.FinishSurveyBlock(lake, SR_MATH_NS::IVector3(0), false);
        lakes.AddExchange(lake, -50.0);

        if (!lake.isSurveyed || std::abs(lake.drop - 0.5f) > 0.01f) {
            SR_ERROR("WaterTest::TestReservoirExchange() : a flat lake bed must drop by volume / area! Surveyed: {}, drop: {}", lake.isSurveyed, lake.drop);
            return false;
        }

        /// Вернувшаяся вода поднимает уровень, но не выше исходного
        lakes.AddExchange(lake, 80.0);
        if (lake.drop > 0.001f || lake.removed > 0.0) {
            SR_ERROR("WaterTest::TestReservoirExchange() : a lake must not rise above its original level! Drop: {}, removed: {}", lake.drop, lake.removed);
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

    bool WaterTest::TestThinFilm() const {
        WaterSimulation simulation;
        simulation.SetSleepTicks(40);

        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));
        WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), WaterTestIsBoxWall);

        /// Слой в несколько сантиметров полосой на ровном дне: так остаётся вода в русле стёкшего ручья
        constexpr float_t filmMass = 0.05f;
        for (int32_t x = 3; x <= 12; ++x) {
            block.mass[WaterSimulation::GetIndex(x, 1, 7)] = static_cast<int32_t>(filmMass * static_cast<float_t>(WaterSimulation::UNIT));
        }

        const int64_t totalMass = simulation.GetTotalMass();
        const uint32_t calmTick = WaterTestCalmTick(simulation, 4000);

        if (calmTick == 0) {
            SR_ERROR("WaterTest::TestThinFilm() : a thin layer must become calm!");
            return false;
        }

        if (simulation.GetTotalMass() != totalMass) {
            SR_ERROR("WaterTest::TestThinFilm() : mass is not conserved!");
            return false;
        }

        /// Слой растекается, пока перепад с сухим соседом больше порога растекания (1% вокселя): уснувший блок не
        /// держит слой толще
        float_t thickest = 0.f;
        for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
            thickest = std::max(thickest, WaterSimulation::GetFill(block, index));
        }

        if (thickest > 0.015f) {
            SR_ERROR("WaterTest::TestThinFilm() : a calm block must not keep a layer thicker than the spreading threshold! Thickest: {}, calm after {} ticks",
                thickest, calmTick);
            return false;
        }

        SR_LOG("WaterTest::TestThinFilm() : the layer spread to {} of a cell and became calm in {} ticks", thickest, calmTick);

        return true;
    }

    bool WaterTest::TestParallelOrder() const {
        /// Плотина в одном блоке обрушивается в соседний: поток через общую грань на каждом тике
        auto&& setup = [](WaterSimulation& simulation) {
            for (int32_t blockX = 0; blockX < 2; ++blockX) {
                auto&& block = simulation.Activate(SR_MATH_NS::IVector3(blockX, 0, 0));
                WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), [](const SR_MATH_NS::IVector3& point) {
                    constexpr int32_t last = WaterSimulationBlock::SIZE - 1;
                    return point.x <= 0 || point.x >= WaterSimulationBlock::SIZE * 2 - 1 || point.y <= 0 || point.z <= 0 || point.y >= last || point.z >= last;
                });

                for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
                    const SR_MATH_NS::IVector3 point = WaterTestPoint(block, index);
                    if (block.ground[index] < 0.5f && point.x <= 10 && point.y <= 10) {
                        block.mass[index] = WaterSimulation::UNIT;
                    }
                }
            }
        };

        WaterSimulation sequential;
        WaterSimulation reversed;
        setup(sequential);
        setup(reversed);

        const int64_t totalMass = sequential.GetTotalMass();

        const SR_HTYPES_NS::Function<void(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job)> reverse =
            [](uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job) {
                for (uint32_t i = count; i > 0; --i) {
                    job(i - 1);
                }
            };

        /// Как в WaterSystem: тик в рабочем потоке, блоки - заданиями его помощников
        WaterSimulation threaded;
        setup(threaded);
        WaterSimulationWorker worker;
        const SR_HTYPES_NS::Function<void(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job)> parallel =
            [&worker](uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job) {
                worker.ParallelFor(count, job);
            };
        worker.SetJob([&threaded, &parallel]() {
            threaded.Tick(WaterSimulation::BoundaryFunction(), parallel);
        });

        for (uint32_t tick = 0; tick < 300; ++tick) {
            sequential.Tick(WaterSimulation::BoundaryFunction());
            reversed.Tick(WaterSimulation::BoundaryFunction(), reverse);
            worker.Request();
            worker.Wait();
        }
        worker.Stop();

        for (int32_t blockX = 0; blockX < 2; ++blockX) {
            const SR_MATH_NS::IVector3 coord(blockX, 0, 0);
            if (sequential.FindBlock(coord)->mass != reversed.FindBlock(coord)->mass || sequential.FindBlock(coord)->mass != threaded.FindBlock(coord)->mass) {
                SR_ERROR("WaterTest::TestParallelOrder() : the tick must not depend on the order and threads of blocks! Block x: {}", blockX);
                return false;
            }
        }

        if (sequential.GetTotalMass() != totalMass || reversed.GetTotalMass() != totalMass || threaded.GetTotalMass() != totalMass) {
            SR_ERROR("WaterTest::TestParallelOrder() : mass is not conserved across blocks!");
            return false;
        }

        return true;
    }

    bool WaterTest::TestExternalChange() const {
        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));
        WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), WaterTestIsBoxWall);

        for (int32_t z = 1; z <= 14; ++z) {
            for (int32_t x = 1; x <= 14; ++x) {
                block.mass[WaterSimulation::GetIndex(x, 1, z)] = WaterSimulation::UNIT;
            }
        }

        if (WaterTestCalmTick(simulation, 1000) == 0) {
            SR_ERROR("WaterTest::TestExternalChange() : still water must become calm!");
            return false;
        }

        WaterTestTick(simulation, 1);
        if (block.isChanged) {
            SR_ERROR("WaterTest::TestExternalChange() : a block without flows must not be reported as changed!");
            return false;
        }

        /// Как при опускании водоёма: масса клеток убрана снаружи, и тик в блоке ничего не двигает
        simulation.Activate(block.coord);
        block.mass.fill(0);

        WaterTestTick(simulation, 1);
        if (!block.isChanged) {
            SR_ERROR("WaterTest::TestExternalChange() : a block changed outside the tick must be reported as changed after it!");
            return false;
        }

        return true;
    }

    bool WaterTest::TestStore() const {
        WaterStore::Mass mass = { };
        for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
            const int32_t y = (index / WaterBlock::SIZE) % WaterBlock::SIZE;
            mass[index] = y < 5 ? WaterSimulation::UNIT + (5 - y) * 1311 : (y == 5 ? index * 7 : 0);
        }

        const SR_UTILS_NS::Vector<WaterStoredLake> lakes = { WaterStoredLake { 3, 0.25f } };
        const SR_MATH_NS::IVector3 coord(-7, 1200, 42);

        WaterStore store;
        store.Store(coord, mass, lakes);
        store.Store(SR_MATH_NS::IVector3(0), WaterStore::Mass { }, { });

        WaterLakes waterLakes;
        auto&& lake = waterLakes.Touch(3, coord);
        lake.level = 100.f;
        lake.hasLevel = true;
        lake.surveyQueue.clear();
        for (uint32_t cell = 0; cell < 100; ++cell) {
            waterLakes.AddSurveyCell(lake, 98.f, 101.f, 1.f);
        }
        waterLakes.FinishSurveyBlock(lake, coord, false);
        waterLakes.AddExchange(lake, -50.0);
        lake.appliedDrop = 0.25f;
        waterLakes.Touch(4, SR_MATH_NS::IVector3(1, 2, 3));

        SR_HTYPES_NS::Marshal marshal;
        store.Save(marshal);
        waterLakes.Save(marshal);

        SR_HTYPES_NS::Marshal copy = SR_HTYPES_NS::Marshal::LoadFromMemory(marshal.ToStringView());
        WaterStore loadedStore;
        WaterLakes loadedLakes;
        if (!loadedStore.Load(copy) || !loadedLakes.Load(copy)) {
            SR_ERROR("WaterTest::TestStore() : saved water must load!");
            return false;
        }

        WaterStore::Mass loadedMass = { };
        SR_UTILS_NS::Vector<WaterStoredLake> loadedBlockLakes;
        if (!loadedStore.Take(coord, loadedMass, loadedBlockLakes) || loadedMass != mass || loadedBlockLakes.size() != 1 ||
            loadedBlockLakes[0].id != 3 || !SR_EQUALS(loadedBlockLakes[0].drop, 0.25f)
        ) {
            SR_ERROR("WaterTest::TestStore() : a block must keep its exact mass and lakes through the store and saving!");
            return false;
        }

        if (loadedStore.Contains(coord) || !loadedStore.Contains(SR_MATH_NS::IVector3(0))) {
            SR_ERROR("WaterTest::TestStore() : a taken block must leave the store, the others must stay!");
            return false;
        }

        const WaterLake* pLake = loadedLakes.Find(3);
        if (!pLake || !pLake->isSurveyed || std::abs(pLake->drop - 0.5f) > 0.01f || !SR_EQUALS(pLake->appliedDrop, 0.25f)) {
            SR_ERROR("WaterTest::TestStore() : a surveyed lake must keep its removed volume, curve and applied drop!");
            return false;
        }

        const WaterLake* pUnsurveyed = loadedLakes.Find(4);
        if (!pUnsurveyed || pUnsurveyed->isSurveyed || pUnsurveyed->surveyQueue.size() != 1 || pUnsurveyed->surveyQueue[0] != SR_MATH_NS::IVector3(1, 2, 3)) {
            SR_ERROR("WaterTest::TestStore() : an unsurveyed lake must start its survey again from its seed!");
            return false;
        }

        /// Обрезанные данные не загружаются и не портят загруженное
        const SR_UTILS_NS::StringView data = marshal.ToStringView();
        SR_HTYPES_NS::Marshal truncated = SR_HTYPES_NS::Marshal::LoadFromMemory(data.substr(0, data.size() / 2));
        if (loadedStore.Load(truncated) || !loadedStore.Contains(SR_MATH_NS::IVector3(0))) {
            SR_ERROR("WaterTest::TestStore() : truncated water must not load!");
            return false;
        }

        return true;
    }

    bool WaterTest::TestProjectileDetach() const {
        WaterSimulation simulation;
        auto&& block = simulation.Activate(SR_MATH_NS::IVector3(0));
        WaterTestSetup(block, SR_MATH_NS::FVector3(0.f, 1.f, 0.f), [](const SR_MATH_NS::IVector3& point) {
            return point.y <= 0;
        });

        /// Лужа на дне и капля 3x3x3 в воздухе над ней
        for (int32_t z = 4; z <= 8; ++z) {
            for (int32_t x = 4; x <= 8; ++x) {
                block.mass[WaterSimulation::GetIndex(x, 1, z)] = WaterSimulation::UNIT;
            }
        }
        for (int32_t z = 5; z <= 7; ++z) {
            for (int32_t y = 10; y <= 12; ++y) {
                for (int32_t x = 5; x <= 7; ++x) {
                    block.mass[WaterSimulation::GetIndex(x, y, z)] = WaterSimulation::UNIT;
                }
            }
        }

        const int64_t before = simulation.GetTotalMass();

        WaterProjectiles projectiles;
        WaterProjectiles::Settings settings;
        settings.minPointMass = WaterSimulation::UNIT / 40;
        settings.minDetachMass = WaterSimulation::UNIT / 100;
        projectiles.Detach(simulation, WaterSimulation::BoundaryFunction(), settings);

        if (simulation.GetTotalMass() + projectiles.GetTotalMass() != before) {
            SR_ERROR("WaterTest::TestProjectileDetach() : mass is not conserved! Before: {}, grid: {}, drops: {}", before, simulation.GetTotalMass(), projectiles.GetTotalMass());
            return false;
        }

        auto&& detached = projectiles.GetDetached();
        if (detached.size() != 1 || detached[0].mass != 27 * static_cast<int64_t>(WaterSimulation::UNIT)) {
            SR_ERROR("WaterTest::TestProjectileDetach() : the water in the air must leave the grid as one drop! Drops: {}", detached.size());
            return false;
        }

        if (block.mass[WaterSimulation::GetIndex(6, 1, 6)] != WaterSimulation::UNIT || block.mass[WaterSimulation::GetIndex(6, 11, 6)] != 0) {
            SR_ERROR("WaterTest::TestProjectileDetach() : the puddle must stay in the grid and the drop must leave it!");
            return false;
        }

        /// Точка d лежит на (d - 0.5) * voxel
        if (!detached[0].position.IsEquals(SR_MATH_NS::FVector3(5.5f, 10.5f, 5.5f), 1e-3f)) {
            SR_ERROR("WaterTest::TestProjectileDetach() : the drop must be at the centre of mass of its water! Position: {} {} {}",
                detached[0].position.x, detached[0].position.y, detached[0].position.z);
            return false;
        }

        return true;
    }
}
