//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterBuoyancy.h>
#include <Engine/World/WaterSystem.h>

#include <Physics/3D/Rigidbody3D.h>
#include <Physics/GravityField.h>

#include <Utils/ECS/SceneObject.h>
#include <Utils/ECS/Transform.h>
#include <Utils/Types/Time.h>

#include <Codegen/WaterBuoyancy.generated.hpp>

namespace SR_CORE_NS {
    /// Встроенная гравитация физики: ей подчиняется тело вне полей тяготения
    static const SR_MATH_NS::FVector3 WATER_BUOYANCY_DEFAULT_GRAVITY = SR_MATH_NS::FVector3(0.f, -9.81f, 0.f);

    float_t WaterBuoyancy::GetPartFraction(const WaterSystem& water, const SR_MATH_NS::FVector3& point, float_t partHeight) {
        const float_t depth = water.GetDepthAt(point);
        if (depth <= SR_WATER_NO_DEPTH * 0.5f) {
            return 0.f;
        }

        /// Ниже уровня водоёма бывает сухо: яма в стороне от воды
        if (depth > 0.f && water.GetFillAt(point) <= 0.f) {
            return 0.f;
        }

        return std::clamp(depth / std::max(partHeight, 1e-3f) + 0.5f, 0.f, 1.f);
    }

    void WaterBuoyancy::FixedUpdate() {
        Super::FixedUpdate();

        m_submerged = 0.f;

        auto&& pTransform = GetTransform();
        auto&& pSceneObject = GetSceneObject();
        if (!pTransform || !pSceneObject) {
            return;
        }

        auto&& pRigidbody = pSceneObject->GetComponent<SR_PTYPES_NS::Rigidbody3D>();
        if (!pRigidbody || pRigidbody->IsStatic() || pRigidbody->IsKinematic()) {
            return;
        }

        const SR_MATH_NS::FVector3 position = pTransform->GetGlobalTranslation();
        const SR_MATH_NS::Quaternion rotation = pTransform->GetGlobalRotation();

        WaterSystem* pWater = WaterSystem::FindAt(position + rotation * m_center);
        if (!pWater) {
            return;
        }

        SR_MATH_NS::FVector3 gravity = SR_PTYPES_NS::GravityField::Sample(position);
        if (gravity.Length() < 1e-4f) {
            gravity = WATER_BUOYANCY_DEFAULT_GRAVITY;
        }
        const SR_MATH_NS::FVector3 up = -gravity.Normalized();

        const SR_MATH_NS::FVector3 axisX = rotation * SR_MATH_NS::FVector3(1.f, 0.f, 0.f);
        const SR_MATH_NS::FVector3 axisY = rotation * SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
        const SR_MATH_NS::FVector3 axisZ = rotation * SR_MATH_NS::FVector3(0.f, 0.f, 1.f);

        /// Часть - восьмая коробки: её высота вдоль "вверх" - половина высоты коробки
        const float_t partHeight = 0.5f * (std::abs(axisX.Dot(up)) * m_size.x + std::abs(axisY.Dot(up)) * m_size.y + std::abs(axisZ.Dot(up)) * m_size.z);
        const float_t partVolume = m_size.x * m_size.y * m_size.z / 8.f;
        const float_t mass = std::max(pRigidbody->GetMass(), 1e-3f);
        const float_t partMass = mass / 8.f;

        const SR_MATH_NS::FVector3 centerOfMass = position + rotation * pRigidbody->GetCenterOfMassOffset();
        const SR_MATH_NS::FVector3 velocity = pRigidbody->GetLinearVelocity();
        const SR_MATH_NS::FVector3 angularVelocity = pRigidbody->GetAngularVelocity();

        SR_MATH_NS::FVector3 force(0.f);
        SR_MATH_NS::FVector3 torque(0.f);

        for (int32_t corner = 0; corner < 8; ++corner) {
            const SR_MATH_NS::FVector3 local(
                m_center.x + m_size.x * ((corner & 1) ? 0.25f : -0.25f),
                m_center.y + m_size.y * ((corner & 2) ? 0.25f : -0.25f),
                m_center.z + m_size.z * ((corner & 4) ? 0.25f : -0.25f)
            );
            const SR_MATH_NS::FVector3 point = position + rotation * local;

            const float_t fraction = GetPartFraction(*pWater, point, partHeight);
            if (fraction <= 0.f) {
                continue;
            }

            m_submerged += fraction / 8.f;

            const SR_MATH_NS::FVector3 arm = point - centerOfMass;
            const SR_MATH_NS::FVector3 pointVelocity = velocity + angularVelocity.Cross(arm);
            const SR_MATH_NS::FVector3 relative = pWater->GetFlowAt(point) * m_flowScale - pointVelocity;

            const SR_MATH_NS::FVector3 partForce = gravity * (-m_waterDensity * partVolume * fraction) + relative * (partMass * m_linearDrag * fraction);
            force += partForce;
            torque += arm.Cross(partForce);
        }

        if (m_submerged <= 0.f) {
            return;
        }

        const float_t dt = SR_HTYPES_NS::Time::Instance().FixedDeltaTime();

        /// Момент инерции - сплошной коробки size с массой тела, в его осях
        const float_t inertiaScale = mass / 12.f;
        const SR_MATH_NS::FVector3 inertia(
            std::max(inertiaScale * (m_size.y * m_size.y + m_size.z * m_size.z), 1e-4f),
            std::max(inertiaScale * (m_size.x * m_size.x + m_size.z * m_size.z), 1e-4f),
            std::max(inertiaScale * (m_size.x * m_size.x + m_size.y * m_size.y), 1e-4f)
        );
        const SR_MATH_NS::FVector3 localTorque = rotation.Inverse() * torque;
        const SR_MATH_NS::FVector3 angularAcceleration = rotation * SR_MATH_NS::FVector3(localTorque.x / inertia.x, localTorque.y / inertia.y, localTorque.z / inertia.z);

        const float_t damping = std::min(m_angularDrag * m_submerged * dt, 1.f);

        pRigidbody->AddLinearVelocity(force * (dt / mass));
        pRigidbody->AddAngularVelocity(angularAcceleration * dt - angularVelocity * damping);
    }
}
