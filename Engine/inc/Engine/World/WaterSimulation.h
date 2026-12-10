//
// Created by Monika on 09.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_SIMULATION_H
#define SR_ENGINE_WORLD_WATER_SIMULATION_H

#include <Engine/stdInclude.h>

#include <Utils/Types/FlatHashMap.h>
#include <Utils/Types/RawPointerHolder.h>
#include <Utils/Types/Function.h>

namespace SR_CORE_NS {
    /// Клетка вне активных блоков, с которой граничит симуляция
    struct WaterSimulationBoundaryCell {
        /// высота центра клетки: расстояние до центра сферы или Y плоского мира
        float_t height = 0.f;
        /// доля высоты клетки, занятая грунтом снизу, 0..1
        float_t ground = 0.f;
        /// масса воды в объёмах клетки
        float_t mass = 0.f;
        /// вода с постоянным уровнем reservoirLevel: отдаёт и принимает сколько угодно
        bool isReservoir = false;
        float_t reservoirLevel = 0.f;
        /// водоём резервуара для учёта обмена с ним (WaterSimulation::GetReservoirExchange); 0 - без учёта
        uint32_t reservoirId = 0;
    };

    /// Обмен симуляции с резервуарами одного водоёма за тик
    struct WaterSimulationReservoirExchange {
        /// масса, ушедшая в резервуары, в WaterSimulation::UNIT; отрицательная - пришедшая из них
        int64_t mass = 0;
        /// одна из клеток резервуара
        SR_MATH_NS::IVector3 point;
    };

    /// Активный блок воды: SIZE^3 клеток, индекс (z * SIZE + y) * SIZE + x.
    /// mass, ground и reservoirLevel снаружи меняются только после Activate или WakeAround этого блока, до следующего тика:
    /// по ним тик заново берёт массу и клетки-резервуары
    struct WaterSimulationBlock {
        static constexpr int32_t SIZE = 16;
        static constexpr int32_t VOLUME = SIZE * SIZE * SIZE;

        SR_MATH_NS::IVector3 coord;
        /// масса воды в WaterSimulation::UNIT на объём клетки; больше ёмкости - сжатая давлением
        std::array<int32_t, VOLUME> mass = { };
        std::array<float_t, VOLUME> height = { };
        /// доля высоты клетки, занятая грунтом снизу, 0..1; ёмкость клетки - 1 - ground
        std::array<float_t, VOLUME> ground = { };
        /// уровень воды-резервуара в клетке; WaterSimulation::NO_RESERVOIR - обычная клетка
        std::array<float_t, VOLUME> reservoirLevel = { };
        /// водоём резервуара клетки (WaterSimulationBoundaryCell::reservoirId)
        std::array<uint32_t, VOLUME> reservoirId = { };
        /// растекание из клетки через грань на прошлом тике в долях объёма клетки, индекс index * 6 + направление
        /// (+x, -x, +y, -y, +z, -z); течение через грань - разность встречных потоков
        std::array<float_t, VOLUME * 6> flux = { };
        /// масса или поток клетки менялись на прошлом тике: она и её соседи считаются на следующем
        std::array<uint8_t, VOLUME> changed = { };
        /// на следующем тике считаются все клетки: блок только активирован, у него или соседа сменился грунт
        bool isAllAwake = true;
        /// тиков подряд без заметных потоков
        uint32_t calmTicks = 0;
        /// наибольший поток через грань клетки блока за прошлый тик, в UNIT
        int32_t maxFlow = 0;
        /// масса блока менялась на прошлом тике или до него снаружи (активация, смена уровня резервуаров)
        bool isChanged = true;

        struct TickExchange {
            uint32_t id = 0;
            int64_t mass = 0;
            SR_MATH_NS::IVector3 point;
        };

        /// Состояние тика, которое пишет только поток, считающий этот блок
        struct TickState {
            /// масса, ушедшая из клетки через грань за тик (UNIT), индекс index * 6 + направление; у грани без активного
            /// соседа отрицательная - приток из резервуара. Ненулевая только у клеток flowCells
            std::array<int32_t, VOLUME * 6> outflow = { };
            /// масса после тика; между тиками равна mass
            std::array<int32_t, VOLUME> next = { };
            /// клетки с потоком через грань на этом тике
            SR_UTILS_NS::Vector<int32_t> flowCells;
            /// клетки, масса которых могла смениться на этом тике
            SR_UTILS_NS::Vector<int32_t> touchedCells;
            /// клетки с changed
            SR_UTILS_NS::Vector<int32_t> changedCells;
            SR_UTILS_NS::Vector<int32_t> reservoirCells;
            SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> wakeRequests;
            /// обмен блока с резервуарами по водоёмам
            SR_UTILS_NS::Vector<TickExchange> exchanges;
            /// активные соседи по направлениям на этом тике
            std::array<WaterSimulationBlock*, 6> neighbours = { };
            /// масса блока изменилась вне тика: до него или сбросом резервуаров к их уровню
            bool isExternallyChanged = false;
            bool isCalm = false;
        };
        TickState tick;
    };

    /// Вода как сжимаемая жидкость на сетке клеток: клеточный автомат с массой.
    /// Потенциал клетки - высота поверхности её воды, у переполненной клетки - верх клетки плюс давление (избыток массы
    /// над ёмкостью / сжимаемость), поэтому вода в сообщающихся сосудах встаёт на один уровень. Поток через грань выравнивает
    /// потенциалы пары клеток; сначала вниз в свободный объём, затем доля остатка по всем граням. Потоки считаются от состояния
    /// прошлого тика и ограничены массой клетки, масса - целая, поэтому сохраняется точно. Растекание инерционно: доля
    /// inertia потока прошлого тика через грань сохраняется, иначе под давлением (малый перепад массы на большой перепад
    /// потенциала) вода шла бы по затопленному каналу тысячи тиков.
    /// "Вниз" - по высоте клеток, сетка может быть наклонена к нему как угодно.
    /// Блок без заметных потоков sleepTicks тиков подряд попадает в GetCalmBlocks: его можно убрать из симуляции.
    /// Поток в неактивный блок не идёт, а попадает в GetWakeRequests: этот блок нужно активировать.
    class WaterSimulation {
    public:
        using Block = WaterSimulationBlock;
        /// Клетка сетки вне активных блоков; false - клетки нет, грань - стена
        using BoundaryFunction = SR_HTYPES_NS::Function<bool(const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell)>;

        static constexpr int32_t UNIT = 1 << 16;
        static constexpr float_t NO_RESERVOIR = -1e30f;

    public:
        void SetVoxelHeight(float_t voxelHeight);
        void SetCompressibility(float_t compressibility);
        void SetSleepTicks(uint32_t ticks) { m_sleepTicks = ticks; }
        /// Доля потока прошлого тика, сохраняемая в растекании, 0..0.95
        void SetInertia(float_t inertia);

        /// Новый блок пуст: клетки - воздух без воды. Уже активный возвращается как есть. На следующем тике считаются все
        /// клетки блока и его активных соседей: вода соседа могла упираться в него как в стену
        Block& Activate(const SR_MATH_NS::IVector3& coord);
        void Deactivate(const SR_MATH_NS::IVector3& coord);
        /// Клетка вне активных блоков у coord изменилась: активный блок coord и его активные соседи считаются целиком
        void WakeAround(const SR_MATH_NS::IVector3& coord);
        void Clear();

        SR_NODISCARD Block* FindBlock(const SR_MATH_NS::IVector3& coord);
        SR_NODISCARD const Block* FindBlock(const SR_MATH_NS::IVector3& coord) const;
        SR_NODISCARD const SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<Block>>& GetBlocks() const noexcept { return m_blocks; }

        void Tick(const BoundaryFunction& boundary);
        /// Тик, в котором блоки считаются заданиями parallel(count, job): job(i) для i в [0, count) в любом порядке и потоках,
        /// возврат - когда выполнены все. Блок пишет только своё состояние, поэтому результат от порядка не зависит.
        /// boundary вызывается из этих потоков одновременно
        void Tick(const BoundaryFunction& boundary,
            const SR_HTYPES_NS::Function<void(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job)>& parallel);

        /// Неактивные блоки, с которыми у активных есть поток (по последнему тику)
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::IVector3>& GetWakeRequests() const noexcept { return m_wakeRequests; }
        /// Блоки, затихшие на последнем тике
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::IVector3>& GetCalmBlocks() const noexcept { return m_calmBlocks; }
        /// Обмен с резервуарами за последний тик по водоёмам (reservoirId), кроме нулевого
        SR_NODISCARD const SR_HTYPES_NS::FlatHashMap<uint32_t, WaterSimulationReservoirExchange>& GetReservoirExchange() const noexcept { return m_reservoirExchange; }

        /// Высота поверхности воды в клетке (у переполненной - с давлением); у клетки без воды - дно её пустоты
        SR_NODISCARD float_t GetPotential(const Block& block, int32_t index) const;
        /// Доля объёма клетки, занятая водой, 0..1
        SR_NODISCARD static float_t GetFill(const Block& block, int32_t index);
        /// Масса всех активных клеток, кроме резервуаров, в UNIT
        SR_NODISCARD int64_t GetTotalMass() const;

        /// Масса в объёмах клетки, при которой поверхность её воды стоит на level
        SR_NODISCARD float_t GetMassForLevel(float_t height, float_t ground, float_t level) const;

        SR_NODISCARD static int32_t GetIndex(int32_t x, int32_t y, int32_t z) { return (z * Block::SIZE + y) * Block::SIZE + x; }

    private:
        struct Cell {
            float_t height = 0.f;
            float_t ground = 0.f;
            float_t mass = 0.f;
        };

        SR_NODISCARD float_t GetCellPotential(const Cell& cell) const;
        /// Масса, после перетока которой из from в to потенциалы пары равны; не больше массы from. difference - разность
        /// потенциалов пары до перетока
        SR_NODISCARD float_t GetEqualizingFlow(const Cell& from, const Cell& to, float_t difference) const;
        /// Поток из from в to за тик в долях объёма клетки: падение в свободный объём и растекание; падение клетки
        /// забирает её массу раньше растекания. Потенциалы - GetCellPotential клеток
        void GetFlow(const Cell& from, const Cell& to, float_t fromPotential, float_t toPotential, float_t& falling, float_t& spreading) const;

        /// Первая фаза тика: потоки клеток блока через грани (TickState::outflow) по массам прошлого тика
        void ComputeOutflows(Block& block, const BoundaryFunction& boundary);
        /// Вторая фаза: масса клеток блока из его потоков и потоков соседей через общие грани
        void ApplyFlows(Block& block);
        void TickCell(Block& block, int32_t x, int32_t y, int32_t z, const BoundaryFunction& boundary);
        /// Клетка или её сосед менялись на прошлом тике
        SR_NODISCARD static bool IsAwake(const Block& block, int32_t x, int32_t y, int32_t z);
        /// Масса клеток-резервуаров - по уровню резервуара; true - она изменилась
        bool ResetReservoirs(Block& block) const;
        static void AddTickWakeRequest(Block& block, const SR_MATH_NS::IVector3& coord);
        static void AddTickExchange(Block& block, uint32_t id, int64_t mass, const SR_MATH_NS::IVector3& point);
        void AddWakeRequest(const SR_MATH_NS::IVector3& coord);
        void AddReservoirExchange(uint32_t id, int64_t mass, const SR_MATH_NS::IVector3& point);

    private:
        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<Block>> m_blocks;
        /// Блоки тика по порядку заданий
        SR_UTILS_NS::Vector<Block*> m_order;
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_wakeRequests;
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_calmBlocks;
        SR_HTYPES_NS::FlatHashMap<uint32_t, WaterSimulationReservoirExchange> m_reservoirExchange;

        float_t m_voxelHeight = 1.f;
        /// доля, на которую сжимается вода в клетке под столбом воды высотой в клетку
        float_t m_compressibility = 0.02f;
        float_t m_inertia = 0.95f;
        uint32_t m_sleepTicks = 40;

    };
}

#endif //SR_ENGINE_WORLD_WATER_SIMULATION_H
