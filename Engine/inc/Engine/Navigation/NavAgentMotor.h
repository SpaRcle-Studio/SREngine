//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_AGENT_MOTOR_H
#define SR_ENGINE_NAVIGATION_NAV_AGENT_MOTOR_H

#include <Engine/stdInclude.h>

#include <Utils/Math/Quaternion.h>

namespace SR_UTILS_NS {
    class Transform;
}

namespace SR_PHYSICS_NS {
    class CharacterController;
}

namespace SR_CORE_NS {
    /// Движение агента навигации по поверхности: CharacterController по скорости с гравитацией вдоль «вверх» навигации
    /// и поворот к направлению движения. Агент без контроллера только поворачивается.
    /// Агент падает, только если под ним есть коллизия: сетка навигации бывает готова раньше коллизии под ней
    class NavAgentMotor {
    public:
        struct Settings {
            float_t gravity = 9.81f;
            /// градусы в секунду; 0 - не поворачивать
            float_t angularSpeed = 360.f;
        };

    public:
        /// Трансформ контроллера - центр капсулы минус offset; без контроллера ноги - трансформ
        SR_NODISCARD static SR_MATH_NS::FVector3 GetFootPosition(const SR_UTILS_NS::Transform* pTransform, const SR_PHYSICS_NS::CharacterController* pController,
            const SR_MATH_NS::FVector3& up);
        static void SetFootPosition(SR_UTILS_NS::Transform* pTransform, const SR_PHYSICS_NS::CharacterController* pController,
            const SR_MATH_NS::FVector3& foot, const SR_MATH_NS::FVector3& up);

        void Reset() noexcept { m_verticalSpeed = 0.f; }

        /// velocity - мировая скорость по поверхности
        void Move(SR_UTILS_NS::Transform* pTransform, SR_PHYSICS_NS::CharacterController* pController, const SR_MATH_NS::FVector3& velocity,
            const SR_MATH_NS::FVector3& up, const Settings& settings, float_t dt);

    private:
        SR_NODISCARD static bool HasGroundBelow(const SR_MATH_NS::FVector3& foot, const SR_MATH_NS::FVector3& up, float_t distance);

    private:
        float_t m_verticalSpeed = 0.f;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_AGENT_MOTOR_H
