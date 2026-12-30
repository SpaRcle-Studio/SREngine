//
// Created by Monika on 24.12.2026.
//

#include <Engine/Navigation/NavAgentMotor.h>

#include <Physics/3D/Raycast3D.h>
#include <Physics/CharacterController.h>

#include <Utils/ECS/Transform.h>

namespace SR_CORE_NS {
    static constexpr float_t SR_NAV_MOTOR_GROUND_PROBE = 4.f;

    SR_MATH_NS::FVector3 NavAgentMotor::GetFootPosition(const SR_UTILS_NS::Transform* pTransform, const SR_PHYSICS_NS::CharacterController* pController,
        const SR_MATH_NS::FVector3& up
    ) {
        const SR_MATH_NS::FVector3 position = pTransform ? pTransform->GetGlobalTranslation() : SR_MATH_NS::FVector3::Zero();
        if (!pController) {
            return position;
        }

        auto&& config = pController->GetConfig();
        return position + config.offset - up * (config.height * 0.5f + config.radius);
    }

    void NavAgentMotor::SetFootPosition(SR_UTILS_NS::Transform* pTransform, const SR_PHYSICS_NS::CharacterController* pController,
        const SR_MATH_NS::FVector3& foot, const SR_MATH_NS::FVector3& up
    ) {
        if (!pTransform) {
            return;
        }

        SR_MATH_NS::FVector3 position = foot;
        if (pController) {
            auto&& config = pController->GetConfig();
            position = foot - config.offset + up * (config.height * 0.5f + config.radius);
        }

        pTransform->SetGlobalTranslation(position);
    }

    void NavAgentMotor::Move(SR_UTILS_NS::Transform* pTransform, SR_PHYSICS_NS::CharacterController* pController, const SR_MATH_NS::FVector3& velocity,
        const SR_MATH_NS::FVector3& up, const Settings& settings, float_t dt
    ) {
        SR_TRACY_ZONE;

        if (!pTransform) {
            return;
        }

        if (pController) {
            pController->SetUpDirection(up);

            if (pController->IsGrounded()) {
                m_verticalSpeed = -1.f;
            }
            else if (HasGroundBelow(GetFootPosition(pTransform, pController, up), up, SR_NAV_MOTOR_GROUND_PROBE)) {
                m_verticalSpeed = SR_MAX(m_verticalSpeed - settings.gravity * dt, -50.f);
            }
            else {
                m_verticalSpeed = 0.f;
            }

            pController->Move(velocity * dt + up * (m_verticalSpeed * dt), 0.001f, dt);
        }

        const float_t speed = velocity.Length();
        if (settings.angularSpeed <= 0.f || speed < 0.1f) {
            return;
        }

        const SR_MATH_NS::Quaternion current = pTransform->GetGlobalRotation();
        const SR_MATH_NS::Quaternion target = SR_MATH_NS::Quaternion::LookRotation(velocity / speed, up);
        const float_t angle = SR_MATH_NS::Quaternion::Angle(current, target);
        if (angle < 0.1f) {
            pTransform->SetGlobalRotation(target);
            return;
        }

        const float_t step = SR_MIN(settings.angularSpeed * dt / angle, 1.f);
        pTransform->SetGlobalRotation(SR_MATH_NS::Quaternion::Slerp(current, target, step));
    }

    bool NavAgentMotor::HasGroundBelow(const SR_MATH_NS::FVector3& foot, const SR_MATH_NS::FVector3& up, float_t distance) {
        SR_TRACY_ZONE;

        /// Луч от точки чуть ниже капсулы: изнутри он упёрся бы в саму капсулу
        const SR_MATH_NS::FVector3 origin = foot - up * 0.05f;
        if (auto&& hit = SR_PHYSICS_NS::RayCast3D::Instance().CastSingle(origin, -up, distance)) {
            return true;
        }
        return false;
    }
}
