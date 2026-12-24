//
// Created by Monika on 24.12.2026.
//

#include <Engine/Navigation/NavLink.h>
#include <Engine/Navigation/NavigationSystem.h>

#include <Utils/ECS/Transform.h>
#include <Utils/World/Scene.h>

#include <Codegen/NavLink.generated.hpp>

namespace SR_CORE_NS {
    void NavLink::OnEnable() {
        Register();
        MarkChanged();
        Super::OnEnable();
    }

    void NavLink::OnDisable() {
        Unregister();
        Super::OnDisable();
    }

    void NavLink::OnDestroy() {
        Unregister();
        Super::OnDestroy();
    }

    void NavLink::OnMatrixDirty() {
        m_isDirty = true;
        m_isTooLongWarned = false;
        Super::OnMatrixDirty();
    }

    void NavLink::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        Super::OnOriginShifted(delta);

        if (m_hasAppliedBounds) {
            m_appliedBounds.min -= delta;
            m_appliedBounds.max -= delta;
            m_appliedStart -= delta;
            m_appliedEnd -= delta;
        }
    }

    SR_MATH_NS::FVector3 NavLink::GetWorldStart() const {
        auto&& pTransform = GetTransform();
        return pTransform ? pTransform->GetGlobalTranslation() : SR_MATH_NS::FVector3::Zero();
    }

    SR_MATH_NS::FVector3 NavLink::GetWorldEnd() const {
        auto&& pTransform = GetTransform();
        if (!pTransform) {
            return m_end;
        }

        return pTransform->GetGlobalTranslation() + pTransform->GetGlobalRotation() * m_end;
    }

    SR_MATH_NS::AABB NavLink::GetWorldBounds() const {
        const SR_MATH_NS::FVector3 start = GetWorldStart();
        const SR_MATH_NS::FVector3 end = GetWorldEnd();
        const SR_MATH_NS::FVector3 radius(m_radius);
        return SR_MATH_NS::AABB(start.Min(end) - radius, start.Max(end) + radius);
    }

    void NavLink::MarkChanged() {
        m_isPropertiesDirty = true;
        m_isTooLongWarned = false;
    }

    void NavLink::Register() {
        auto&& pScene = TryGetScene();
        if (m_pRegisteredScene || !pScene) {
            return;
        }

        pScene->RegisterActiveComponent(this);
        m_pRegisteredScene = pScene;
    }

    void NavLink::Unregister() {
        if (!m_pRegisteredScene) {
            return;
        }

        /// Выключенную связь система больше не видит: её тайлы перестраиваются сейчас
        if (m_hasAppliedBounds) {
            if (auto&& pSystem = NavigationSystem::Find(m_pRegisteredScene)) {
                pSystem->MarkWorldDirty(m_appliedBounds);
            }
            m_hasAppliedBounds = false;
        }

        m_pRegisteredScene->UnregisterActiveComponent(this);
        m_pRegisteredScene = nullptr;
        m_isPropertiesDirty = true;
    }
}
