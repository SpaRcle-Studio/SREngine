//
// Created by Monika on 08.12.2026.
//

#include <Engine/GUI/LightGizmos.h>

#include <Graphics/Lighting/PointLight.h>

#include <Utils/DebugDraw.h>

namespace SR_CORE_GUI_NS {
    LightGizmos::~LightGizmos() {
        Clear();
    }

    void LightGizmos::Clear() {
        for (auto&& gizmo : m_gizmos) {
            Remove(gizmo);
        }
        m_gizmos.clear();
    }

    void LightGizmos::Update(const SR_UTILS_NS::Set<SR_UTILS_NS::SceneObject::Ptr>& selected) {
        SR_TRACY_ZONE;

        /// id фигур действительны только у рендерера сцены, в которой их нарисовали
        if (void* pOwner = SR_UTILS_NS::DebugDraw::Instance().GetUserIdentifier(); pOwner != m_debugDrawOwner) {
            Clear();
            m_debugDrawOwner = pOwner;
        }

        m_selectedLights.clear();

        for (auto&& pObject : selected) {
            if (!pObject) {
                continue;
            }

            for (auto&& pComponent : pObject->GetComponents()) {
                auto&& pLight = dynamic_cast<const SR_GRAPH_NS::PointLight*>(pComponent.Get());
                if (pLight && pLight->IsActive()) {
                    m_selectedLights.emplace_back(pLight);
                }
            }
        }

        for (uint32_t i = 0; i < m_gizmos.size();) {
            if (m_selectedLights.find(m_gizmos[i].pLight) == m_selectedLights.end()) {
                Remove(m_gizmos[i]);
                m_gizmos.erase(m_gizmos.begin() + i);
            }
            else {
                ++i;
            }
        }

        for (const SR_GRAPH_NS::PointLight* pLight : m_selectedLights) {
            auto&& gizmoIt = m_gizmos.find_if([pLight](const Gizmo& gizmo) {
                return gizmo.pLight == pLight;
            });

            Gizmo* pGizmo = nullptr;
            if (gizmoIt == m_gizmos.end()) {
                pGizmo = &m_gizmos.emplace_back();
                pGizmo->pLight = pLight;
            }
            else {
                pGizmo = &*gizmoIt;
            }

            if (pGizmo->isDirty || IsChanged(pGizmo->params, pLight->GetLocalParams())) {
                pGizmo->params = pLight->GetLocalParams();
                pGizmo->isDirty = false;
                Draw(*pGizmo);
            }
        }
    }

    bool LightGizmos::IsChanged(const SR_GRAPH_NS::LocalLightParams& left, const SR_GRAPH_NS::LocalLightParams& right) {
        return left.position != right.position
            || left.direction != right.direction
            || !SR_EQUALS(left.attenuationRadius, right.attenuationRadius)
            || !SR_EQUALS(left.spotScale, right.spotScale)
            || !SR_EQUALS(left.spotOffset, right.spotOffset);
    }

    void LightGizmos::Remove(Gizmo& gizmo) {
        auto&& debugDraw = SR_UTILS_NS::DebugDraw::Instance();

        if (gizmo.sphereId != SR_ID_INVALID) {
            debugDraw.RemoveFrom(m_debugDrawOwner, gizmo.sphereId);
            gizmo.sphereId = SR_ID_INVALID;
        }

        for (auto&& id : gizmo.lineIds) {
            if (id != SR_ID_INVALID) {
                debugDraw.RemoveFrom(m_debugDrawOwner, id);
            }
        }
        gizmo.lineIds.clear();
    }

    void LightGizmos::Draw(Gizmo& gizmo) {
        auto&& debugDraw = SR_UTILS_NS::DebugDraw::Instance();
        auto&& params = gizmo.params;

        const SR_MATH_NS::FColor color(0.55f, 0.8f, 1.f, 1.f);
        const float_t radius = params.attenuationRadius;

        if (params.spotScale <= 0.f) {
            gizmo.sphereId = debugDraw.DrawSphere(gizmo.sphereId, params.position, SR_MATH_NS::Quaternion::Identity(),
                SR_MATH_NS::FVector3(radius), color, SR_FLOAT_MAX);
            return;
        }

        const float_t cosOuter = SR_CLAMP(-params.spotOffset / params.spotScale, -1.f, 1.f);
        const float_t sinOuter = std::sqrt(SR_MAX(1.f - cosOuter * cosOuter, 0.f));

        const SR_MATH_NS::FVector3 axis = params.direction;
        const SR_MATH_NS::FVector3 up = SR_MATH_NS::Abs(axis.y) > 0.99f ? SR_MATH_NS::FVector3::UnitZ() : SR_MATH_NS::FVector3::Up();
        const SR_MATH_NS::FVector3 tangent = SR_MATH_NS::FVector3::Cross(axis, up).Normalize();
        const SR_MATH_NS::FVector3 bitangent = SR_MATH_NS::FVector3::Cross(tangent, axis);

        const SR_MATH_NS::FVector3 baseCenter = params.position + axis * (radius * cosOuter);
        const float_t baseRadius = radius * sinOuter;

        auto&& circlePoint = [&](uint32_t index, uint32_t count) {
            const float_t angle = static_cast<float_t>(index) / static_cast<float_t>(count) * 2.f * static_cast<float_t>(SR_PI);
            return baseCenter + (tangent * std::cos(angle) + bitangent * std::sin(angle)) * baseRadius;
        };

        gizmo.lineIds.resize(CONE_EDGES + CIRCLE_SEGMENTS, SR_ID_INVALID);

        for (uint32_t i = 0; i < CONE_EDGES; ++i) {
            gizmo.lineIds[i] = debugDraw.DrawLine(gizmo.lineIds[i], params.position, circlePoint(i, CONE_EDGES), color, SR_FLOAT_MAX);
        }

        for (uint32_t i = 0; i < CIRCLE_SEGMENTS; ++i) {
            auto&& id = gizmo.lineIds[CONE_EDGES + i];
            id = debugDraw.DrawLine(id, circlePoint(i, CIRCLE_SEGMENTS), circlePoint(i + 1, CIRCLE_SEGMENTS), color, SR_FLOAT_MAX);
        }
    }
}
