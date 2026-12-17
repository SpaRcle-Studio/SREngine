//
// Created by Monika on 03.02.2024.
//

#ifndef SR_ENGINE_EDITOR_GIZMO_H
#define SR_ENGINE_EDITOR_GIZMO_H

#include <Engine/stdInclude.h>

#include <Graphics/UI/Gizmo.h>

#include <Utils/Reflection/Property.h>
#include <Utils/Serialization/Serializer.h>

namespace SR_CORE_GUI_NS {
    class Hierarchy;

    /// @dontScript @category(Editor)
    class EditorGizmo final : public SR_GRAPH_UI_NS::Gizmo {
        SR_CLASS()
        using Super = SR_GRAPH_UI_NS::Gizmo;
    public:
        ~EditorGizmo() override;

        SR_NODISCARD SR_FORCE_INLINE bool ExecuteInEditMode() const override { return true; }

        void SetHierarchy(Hierarchy* pHierarchy) { m_hierarchy = pHierarchy; }

        SR_NODISCARD SR_MATH_NS::Matrix4x4 GetGizmoMatrix() const override;
        SR_NODISCARD bool IsHandledAnotherObject() const override { return true; }
        SR_NODISCARD bool IsGizmoAvailable() const override;

        SR_NODISCARD SR_GRAPH_UI_NS::GizmoMode GetMode() const override;

        void OnGizmoTranslated(const SR_MATH_NS::FVector3& delta) override;
        void OnGizmoScaled(const SR_MATH_NS::FVector3& delta) override;
        void OnGizmoRotated(const SR_MATH_NS::Quaternion& delta) override;

        void Update(float_t dt) override;

        void PrepareGizmo() override;
        void BeginGizmo() override;
        void EndGizmo() override;

        void BeginBoundsEdit(const SR_UTILS_NS::Component::Ptr& pComponent, const SR_UTILS_NS::Reflection::Property* pProperty);
        void StopBoundsEdit();
        SR_NODISCARD bool IsBoundsEdit(const SR_UTILS_NS::Component* pComponent, const SR_UTILS_NS::Reflection::Property* pProperty) const;

    protected:
        SR_NODISCARD bool GetBounds(SR_MATH_NS::AABB& bounds, SR_MATH_NS::Matrix4x4& matrix) const override;
        void OnBoundsChanged(const SR_MATH_NS::AABB& bounds) override;

    private:
        SR_NODISCARD bool IsBoundsEditValid() const;
        SR_NODISCARD bool IsObjectBoundsEdit() const { return !m_boundsComponent; }
        SR_NODISCARD SR_UTILS_NS::GameObject::Ptr GetObjectBoundsTarget() const;

    private:
        SR_UTILS_NS::Component::Ptr m_boundsComponent;
        const SR_UTILS_NS::Reflection::Property* m_boundsProperty = nullptr;
        SR_UTILS_NS::ISerializer::UniquePtr m_boundsSerializer;
        SR_MATH_NS::FVector3 m_objectTranslationStart;
        SR_MATH_NS::FVector3 m_objectScaleStart;
        SR_GRAPH_UI_NS::GizmoOperation m_operationBeforeBounds = SR_GRAPH_UI_NS::GizmoOperation::TranslateAll;

        bool m_holding = false;
        Hierarchy* m_hierarchy = nullptr;
        SR_UTILS_NS::Vector<SR_UTILS_NS::Pair<uint64_t, SR_UTILS_NS::ISerializer::UniquePtr>> m_pSerializers;

    };
}

#endif //SR_ENGINE_EDITOR_GIZMO_H
