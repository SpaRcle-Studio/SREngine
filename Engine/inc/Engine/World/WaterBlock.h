//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_BLOCK_H
#define SR_ENGINE_WORLD_WATER_BLOCK_H

#include <Engine/World/Terrain.h>

#include <Utils/Types/FlatHashMap.h>
#include <Utils/Types/RawPointerHolder.h>

namespace SR_CORE_NS {
    /// Глубина под поверхностью водоёма в точке без водоёма или вне загруженных блоков
    static constexpr float_t SR_WATER_NO_DEPTH = -1e6f;
    /// Наибольшая скорость течения (м/с), которую хранит WaterBlock::flow
    static constexpr float_t SR_WATER_MAX_FLOW = 4.f;
    /// Заполненность точки (из 255), с которой вода у поверхности рисуется: тонкая плёнка воды мигала бы
    static constexpr uint8_t SR_WATER_SURFACE_MIN_FILL = 6;

    /// Вода в блоке правок плотности террейна: SR_TERRAIN_EDIT_BLOCK_SIZE^3 точек сетки LOD0, индекс (z * size + y) * size + x
    struct WaterBlock {
        static constexpr int32_t SIZE = SR_TERRAIN_EDIT_BLOCK_SIZE;
        static constexpr int32_t VOLUME = SIZE * SIZE * SIZE;

        SR_MATH_NS::IVector3 coord;
        /// заполненность точки водой, 255 - полная
        std::array<uint8_t, VOLUME> fill = { };
        /// 1 - вода в точке есть и без правок плотности: отсюда она заливает выкопанное
        std::array<uint8_t, VOLUME> source = { };
        /// глубина точки под поверхностью своего водоёма (м), выше поверхности - отрицательная, SR_WATER_NO_DEPTH - водоёма нет
        std::array<float_t, VOLUME> depth = { };
        /// верх грунта в клетке точки от её центра, 0..255 на [-воксель/2, воксель/2]: сейчас и без правок плотности
        std::array<uint8_t, VOLUME> ground = { };
        std::array<uint8_t, VOLUME> originalGround = { };
        /// высота точки (м): расстояние до центра сферы или Y плоского мира
        std::array<float_t, VOLUME> height = { };
        /// высота поверхности воды в точке с fill > 0, в тех же единицах, что height: в выкопанном - уровень источника заливки
        std::array<float_t, VOLUME> level = { };
        /// номер уровня заливки, занявшей точку (WaterFlood); 0 - не занята
        std::array<uint16_t, VOLUME> floodGroup = { };
        /// течение в точке блока симуляции по последнему тику, оси сетки: x, y, z подряд, 127 - SR_WATER_MAX_FLOW м/с
        std::array<int8_t, VOLUME * 3> flow = { };
        /// водоём конечного объёма, уровень которого у точки (WaterLakes); 0 - уровень постоянный или водоёма нет
        std::array<uint32_t, VOLUME> lake = { };
        /// 1 - точка внутри водоёма (второе значение waterShader)
        std::array<uint8_t, VOLUME> inside = { };
        /// в блоке есть точки водоёмов конечного объёма (их может быть несколько)
        bool hasLakes = false;
        /// растёт при каждом изменении блока
        uint64_t version = 0;
        /// Terrain::GetDensityRevision плотности, по которой посчитан блок
        uint64_t densityRevision = 0;
        /// номер игрока, симулирующего блок; 0 - блок не симулируется
        uint32_t owner = 0;
        /// В запросе блока были правки плотности: вода в нём - только связанная с водоёмом (заливка)
        bool isTouched = false;
        /// Заливка блока с правками посчитана при загруженных соседях; до неё fill - прежний результат или пусто
        bool isFlooded = false;
        /// Вода блока - результат симуляции (WaterSimulation), активной или уснувшей: заливка его не трогает, блок не выгружается
        bool isSimulated = false;
        /// Масса уснувшего блока симуляции (WaterSimulation::UNIT): по fill она восстанавливалась бы с округлением, и тонкий
        /// слой таял бы с каждым пробуждением
        SR_UTILS_NS::RawPointerHolder<std::array<int32_t, VOLUME>> sleepingMass;
        bool hasWater = false;
        /// Есть пустые точки внутри водоёма ниже его уровня: без поточечных данных шейдер поверхности поставил бы здесь воду
        bool hasZoneWater = false;
        /// Вода у поверхности водоёма по столбцам для шейдера поверхности (WaterSurface::BuildColumns)
        std::array<float_t, 16> surfaceWords = { };
        int32_t surfaceAxis = 0;
        /// высота поверхности воды блока для шейдера поверхности; 0 - в блоке нет воды, уровень - водоёма из шейдера
        float_t surfaceLevel = 0.f;
        bool hasSurface = false;
    };
}

#endif //SR_ENGINE_WORLD_WATER_BLOCK_H
