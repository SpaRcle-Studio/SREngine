//
// Created by Monika on 24.12.2026.
//

#include <Engine/Navigation/NavModifierVolume.h>
#include <Engine/Navigation/NavigationSystem.h>

#include <Utils/ECS/Transform.h>
#include <Utils/World/Scene.h>

#include <Codegen/NavModifierVolume.generated.hpp>

namespace SR_CORE_NS {
    void NavModifierVolume::OnEnable() {
        Register();
        MarkChanged();
        Super::OnEnable();
    }

    void NavModifierVolume::OnDisable() {
        Unregister();
        Super::OnDisable();
    }

    void NavModifierVolume::OnDestroy() {
        Unregister();
        Super::OnDestroy();
    }

    void NavModifierVolume::OnMatrixDirty() {
        m_isDirty = true;
        Super::OnMatrixDirty();
    }

    void NavModifierVolume::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        Super::OnOriginShifted(delta);

        if (m_hasAppliedBounds) {
            m_appliedBounds.min -= delta;
            m_appliedBounds.max -= delta;
            for (auto&& corner : m_appliedCorners) {
                corner -= delta;
            }
        }
    }

    void NavModifierVolume::SetPassable(bool isPassable) {
        if (m_isPassable == isPassable) {
            return;
        }

        m_isPassable = isPassable;
        m_isPassableDirty = true;
    }

    void NavModifierVolume::GetWorldCorners(std::array<SR_MATH_NS::FVector3, 8>& corners) const {
        auto&& pTransform = GetTransform();
        const SR_MATH_NS::FVector3 center = pTransform ? pTransform->GetGlobalTranslation() : SR_MATH_NS::FVector3::Zero();
        const SR_MATH_NS::Quaternion rotation = pTransform ? pTransform->GetGlobalRotation() : SR_MATH_NS::Quaternion::Identity();

        for (int32_t i = 0; i < 8; ++i) {
            const SR_MATH_NS::FVector3 corner(
                (i & 1) ? m_halfExtents.x : -m_halfExtents.x,
                (i & 2) ? m_halfExtents.y : -m_halfExtents.y,
                (i & 4) ? m_halfExtents.z : -m_halfExtents.z
            );
            corners[i] = center + rotation * corner;
        }
    }

    SR_MATH_NS::AABB NavModifierVolume::GetWorldBounds() const {
        std::array<SR_MATH_NS::FVector3, 8> corners;
        GetWorldCorners(corners);

        SR_MATH_NS::AABB bounds(corners[0], corners[0]);
        for (auto&& corner : corners) {
            bounds.min = bounds.min.Min(corner);
            bounds.max = bounds.max.Max(corner);
        }

        return bounds;
    }

    void NavModifierVolume::MarkChanged() {
        m_isPropertiesDirty = true;
        m_isDefaultAreaWarned = false;
    }

    void NavModifierVolume::Register() {
        auto&& pScene = TryGetScene();
        if (m_pRegisteredScene || !pScene) {
            return;
        }

        pScene->RegisterActiveComponent(this);
        m_pRegisteredScene = pScene;
    }

    void NavModifierVolume::Unregister() {
        if (!m_pRegisteredScene) {
            return;
        }

        /// Выключенный объём система больше не видит: его тайлы перестраиваются сейчас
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
