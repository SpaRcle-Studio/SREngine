//
// Created by Monika on 26.03.2026.
//

#ifndef SR_ENGINE_PHYSX_CHARACTER_CONTROLLER_IMPL_H
#define SR_ENGINE_PHYSX_CHARACTER_CONTROLLER_IMPL_H

#include <Physics/CharacterController.h>

namespace SR_PHYSICS_NS {
    class PhysXCharacterControllerImpl : public CharacterControllerImpl {
        using Super = CharacterControllerImpl;
    public:
        SR_NODISCARD void* GetHandle() const noexcept override { return m_pxController; }

        void SetHandle(void* handle) override {
            m_userData.pUserData = m_controller;
            m_userData.type = RigidActorUserData::Type::CharacterController;

            m_pxController = static_cast<physx::PxController*>(handle);
            m_pxController->setUserData(&m_userData);
            m_pxController->getActor()->userData = &m_userData;
        }

        CharacterControllerCollisionFlags Move(const SR_MATH_NS::FVector3& displacement,
            float_t skinWidth, float_t deltaTime) override;

        SR_NODISCARD bool IsGrounded() const override;

        void SetUpDirection(const SR_MATH_NS::FVector3& up) override;

        void Synchronize() override;
        void Interpolate(float_t alpha) override;
        void OnOriginShifted(const SR_MATH_NS::FVector3& delta) override;

        SR_NODISCARD float_t GetMoveDeltaTime() const noexcept { return m_moveDeltaTime; }

        /// Толкание динамических тел (CharacterControllerConfig::pushStrength), один на все контроллеры
        SR_NODISCARD static physx::PxUserControllerHitReport* GetHitReport();

    private:
        physx::PxController* m_pxController = nullptr;
        RigidActorUserData m_userData;

        /// Шаг текущего Move: отчет о столкновениях приходит изнутри move
        float_t m_moveDeltaTime = 0.f;

        SR_MATH_NS::FVector3 m_translation;
        SR_MATH_NS::Quaternion m_rotation;

        /// Позиция трансформа после двух последних физических шагов
        SR_MATH_NS::FVector3 m_prevPhysicsPosition;
        SR_MATH_NS::FVector3 m_physicsPosition;
        /// Последняя позиция, которую контроллер записал в трансформ. Если трансформ поменяли извне - это телепорт
        SR_MATH_NS::FVector3 m_writtenPosition;
        bool m_hasPhysicsPosition = false;

    };
}

#endif //SR_ENGINE_PHYSX_CHARACTER_CONTROLLER_IMPL_H
