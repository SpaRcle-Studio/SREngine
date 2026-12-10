//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_LAKES_H
#define SR_ENGINE_WORLD_WATER_LAKES_H

#include <Engine/stdInclude.h>

#include <Utils/Types/FlatHashMap.h>
#include <Utils/Types/Marshal.h>

namespace SR_CORE_NS {
    /// Водоём конечного объёма: его уровень опускается на объём воды, ушедшей из него в симуляцию
    struct WaterLake {
        uint32_t id = 0;
        /// исходный уровень (высота, как WaterBlock::height); известен с первой точки обмера
        float_t level = 0.f;
        bool hasLevel = false;
        /// объём, ушедший из водоёма (м³), не меньше нуля: выше исходного уровня водоём не наполняется
        double removed = 0.0;
        /// опускание уровня по кривой объёма и опускание, применённое к блокам воды (м)
        float_t drop = 0.f;
        float_t appliedDrop = 0.f;
        /// ложе обмерено: drop следует за removed
        bool isSurveyed = false;
        /// блок, с которого начат обмер; после загрузки необмеренный водоём обмеряется с него заново
        SR_MATH_NS::IVector3 seed;
        /// объём (м³) слоёв высотой SR_WATER_LAKE_LAYER от исходного уровня вниз
        SR_UTILS_NS::Vector<double_t> layers;
        /// блоки, которые обмер ещё не запросил, ждёт и уже прошёл
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> surveyQueue;
        SR_HTYPES_NS::FlatHashSet<SR_MATH_NS::IVector3> surveyRequested;
        SR_HTYPES_NS::FlatHashSet<SR_MATH_NS::IVector3> surveyVisited;
    };

    /// Высота слоя кривой объёма водоёма (м)
    static constexpr float_t SR_WATER_LAKE_LAYER = 0.05f;

    /// Водоёмы конечного объёма. Кривая "объём -> уровень" - обмер ложа: обход блоков от точки первого обмена с
    /// симуляцией через блоки, где есть пустота водоёма ниже исходного уровня; объём пустоты клеток водоёма
    /// раскладывается по слоям высоты. До конца обмера ушедший объём копится, а уровень стоит.
    class WaterLakes : public SR_UTILS_NS::NonCopyable {
    public:
        /// Водоём id; новый начинает обмер с блока seed
        WaterLake& Touch(uint32_t id, const SR_MATH_NS::IVector3& seed);
        SR_NODISCARD WaterLake* Find(uint32_t id);
        SR_NODISCARD const WaterLake* Find(uint32_t id) const;
        SR_NODISCARD SR_HTYPES_NS::FlatHashMap<uint32_t, WaterLake>& GetLakes() noexcept { return m_lakes; }
        SR_NODISCARD const SR_HTYPES_NS::FlatHashMap<uint32_t, WaterLake>& GetLakes() const noexcept { return m_lakes; }
        void Clear();

        /// volume (м³) пришло в водоём из симуляции; отрицательный - ушло из него
        void AddExchange(WaterLake& lake, double_t volume);

        /// Клетка водоёма в обмере: пустота между верхом грунта и верхом клетки (высоты), area - сечение клетки поперёк
        /// "вверх" (м²). Вызывается после того, как задан исходный уровень
        void AddSurveyCell(WaterLake& lake, float_t groundTop, float_t cellTop, float_t area) const;
        /// Блок пройден; hasWater - в нём есть пустота водоёма ниже исходного уровня, обмер идёт в его соседей
        void FinishSurveyBlock(WaterLake& lake, const SR_MATH_NS::IVector3& coord, bool hasWater);

        /// Ушедший объём, применённое опускание и кривая обмеренных водоёмов; необмеренные обмеряются заново
        void Save(SR_HTYPES_NS::Marshal& marshal) const;
        /// false - данные испорчены или обрезаны, водоёмы не меняются
        bool Load(SR_HTYPES_NS::Marshal& marshal);

    private:
        void UpdateDrop(WaterLake& lake) const;
        void UpdateSurveyed(WaterLake& lake) const;

    private:
        SR_HTYPES_NS::FlatHashMap<uint32_t, WaterLake> m_lakes;

    };
}

#endif //SR_ENGINE_WORLD_WATER_LAKES_H
