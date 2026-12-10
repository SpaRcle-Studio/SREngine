//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_PROJECTILES_H
#define SR_ENGINE_WORLD_WATER_PROJECTILES_H

#include <Engine/World/WaterSimulation.h>

#include <Utils/Types/Marshal.h>

namespace SR_CORE_NS {
    /// Масса воды вне сетки: летит одной каплей, пока не коснётся опоры
    struct WaterProjectile {
        uint64_t id = 0;
        /// центр масс в координатах террейна
        SR_MATH_NS::FVector3 position;
        /// м/с
        SR_MATH_NS::FVector3 velocity;
        /// WaterSimulation::UNIT на объём клетки: при возвращении в сетку масса сохраняется точно
        int64_t mass = 0;
    };

    /// Летящая вода. Связные части воды активных блоков симуляции, не связанные с опорой, уходят из сетки (Detach) и летят
    /// каплями (Fly): у клеточного автомата нет сцепления, и в сетке масса рвалась бы в полёте на клетки, падающие каждая
    /// сама по себе и с постоянной скоростью. Опора - вода резервуара, вода на клетке с грунтом или над твёрдой клеткой,
    /// вода вне активных блоков и клетка за незагруженной; связанная с опорой вода (поднятая давлением масса, струя с
    /// уступа) остаётся в сетке. Капли, шары объёма которых касаются, сливаются; капля, задевшая грунт или воду, падает:
    /// её масса возвращается в сетку (Fly отдаёт её в landed).
    class WaterProjectiles : public SR_UTILS_NS::NonCopyable {
    public:
        struct Settings {
            SR_MATH_NS::FVector3 voxelSize = SR_MATH_NS::FVector3(1.f);
            /// масса клетки (UNIT), с которой она - вода
            int32_t minPointMass = 1;
            /// масса части (UNIT), с которой она уходит из сетки; меньшая падает в сетке
            int64_t minDetachMass = 1;
        };

        /// Ускорение свободного падения в точке (координаты террейна)
        using GravityFunction = SR_HTYPES_NS::Function<SR_MATH_NS::FVector3(const SR_MATH_NS::FVector3& position)>;
        /// Отрезок пути низа капли from -> to: true - задел опору в hit; false и isWaiting - впереди незагруженная клетка
        using CollisionFunction = SR_HTYPES_NS::Function<bool(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, SR_MATH_NS::FVector3& hit, bool& isWaiting)>;

    public:
        /// Между тиками, в потоке, который ведёт симуляцию: масса оторвавшихся частей обнуляется в клетках (блоки
        /// будятся) и копится в GetDetached
        void Detach(WaterSimulation& simulation, const WaterSimulation::BoundaryFunction& boundary, const Settings& settings);
        /// Оторвавшиеся части - в летящие капли
        void AdoptDetached();

        /// Полёт за dt: капли, задевшие опору, уходят в landed (их положение - место удара). cellVolume - объём клетки (м³)
        void Fly(float_t dt, float_t cellVolume, const GravityFunction& gravity, const CollisionFunction& collision, SR_UTILS_NS::Vector<WaterProjectile>& landed);
        /// Капля, массу которой некуда вернуть, летит дальше с места удара
        void Return(const WaterProjectile& projectile);

        SR_NODISCARD const SR_UTILS_NS::Vector<WaterProjectile>& GetProjectiles() const noexcept { return m_projectiles; }
        SR_NODISCARD const SR_UTILS_NS::Vector<WaterProjectile>& GetDetached() const noexcept { return m_detached; }
        /// Масса всех летящих и оторвавшихся капель (UNIT)
        SR_NODISCARD int64_t GetTotalMass() const;
        /// Радиус шара массы mass (UNIT) при объёме клетки cellVolume
        SR_NODISCARD static float_t GetRadius(int64_t mass, float_t cellVolume);
        void Clear();

        void Save(SR_HTYPES_NS::Marshal& marshal) const;
        /// false - данные испорчены или обрезаны, капли не меняются
        bool Load(SR_HTYPES_NS::Marshal& marshal);

    private:
        /// Состояние клетки при отрыве: не вода, вода, связана с опорой, в части
        enum class PointState : uint8_t {
            None, Water, Rested, Detached
        };

        struct BlockState {
            WaterSimulationBlock* pBlock = nullptr;
            /// ось сетки и её направление, вдоль которых высота клеток падает быстрее всего
            int32_t downAxis = 1;
            int32_t downSign = -1;
            bool isTouched = false;
            std::array<PointState, WaterSimulationBlock::VOLUME> points = { };
        };

        struct QueueItem {
            uint32_t block = 0;
            int32_t index = 0;
        };

    private:
        /// Сосед клетки: в активном блоке - его состояние (block, index); вне их - false и клетка границы в cell
        /// (isOutside = false - клетки нет)
        bool GetNeighbour(uint32_t block, int32_t index, const SR_MATH_NS::IVector3& direction, uint32_t& neighbourBlock, int32_t& neighbourIndex,
            WaterSimulationBoundaryCell& cell, bool& isOutside) const;
        SR_NODISCARD bool IsSupported(uint32_t block, int32_t index) const;
        void Spread(PointState state, SR_UTILS_NS::Vector<QueueItem>* pVisited);
        /// Капли, шары объёма которых касаются, - одна капля
        void Merge(float_t cellVolume);

    private:
        Settings m_settings;
        const WaterSimulation::BoundaryFunction* m_pBoundary = nullptr;

        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, uint32_t> m_index;
        /// Состояния блоков: первые m_count - этого отрыва, остальные хранят память
        SR_UTILS_NS::Vector<SR_UTILS_NS::RawPointerHolder<BlockState>> m_states;
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_coords;
        uint32_t m_count = 0;
        SR_UTILS_NS::Vector<QueueItem> m_queue;
        SR_UTILS_NS::Vector<QueueItem> m_part;

        SR_UTILS_NS::Vector<WaterProjectile> m_detached;
        SR_UTILS_NS::Vector<WaterProjectile> m_projectiles;
        uint64_t m_nextId = 1;

    };
}

#endif //SR_ENGINE_WORLD_WATER_PROJECTILES_H
