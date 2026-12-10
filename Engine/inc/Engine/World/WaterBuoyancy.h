//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_BUOYANCY_H
#define SR_ENGINE_WORLD_WATER_BUOYANCY_H

#include <Engine/stdInclude.h>

#include <Utils/ECS/Component.h>

namespace SR_CORE_NS {
    class WaterSystem;

    /// Тело в воде (WaterSystem): ставится на объект с Rigidbody3D. Коробка size делится на восемь частей; каждая получает
    /// силу Архимеда по своей доле под водой и сопротивление воды, которое тянет её скорость к течению
    /// (WaterSystem::GetFlowAt). Плотность тела - его масса на объём коробки: легче воды - всплывает.
    /// Силы идут приращением скорости, как у GravityBody: по массе тела и моменту инерции сплошной коробки, а не по тому,
    /// что насчитала физика из форм.
    /// @category(World)
    class WaterBuoyancy : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        SR_CLASS()
    public:
        void FixedUpdate() override;

        /// Доля объёма коробки под водой на последнем шаге, 0..1
        /// @method @evaluate
        SR_NODISCARD float_t GetSubmergedFraction() const noexcept { return m_submerged; }

    private:
        /// Доля части коробки с центром в мировой точке под водой; partHeight - высота части вдоль "вверх"
        SR_NODISCARD static float_t GetPartFraction(const WaterSystem& water, const SR_MATH_NS::FVector3& point, float_t partHeight);

    private:
        /// @property @drag(0.01f) @tooltip(Размеры коробки тела по его осям, м: объём и точки погружения)
        SR_MATH_NS::FVector3 m_size = SR_MATH_NS::FVector3(1.f);
        /// @property @drag(0.01f) @tooltip(Центр коробки в осях тела, м)
        SR_MATH_NS::FVector3 m_center = SR_MATH_NS::FVector3(0.f);
        /// @property @drag(1.f) @tooltip(Плотность воды, кг/м^3)
        float_t m_waterDensity = 1000.f;
        /// @property @drag(0.01f) @tooltip(Сопротивление воды, 1/с: с этой частотой гаснет скорость тела относительно воды)
        float_t m_linearDrag = 1.f;
        /// @property @drag(0.01f) @tooltip(Гашение вращения тела под водой, 1/с)
        float_t m_angularDrag = 1.f;
        /// @property @drag(0.01f) @tooltip(Множитель скорости течения, к которой тянет сопротивление; 0 - вода стоячая)
        float_t m_flowScale = 1.f;

        /// @property @readOnly @dontSave
        float_t m_submerged = 0.f;

    };
}

#endif //SR_ENGINE_WORLD_WATER_BUOYANCY_H
