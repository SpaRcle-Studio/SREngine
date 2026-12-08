//
// Created by Monika on 08.12.2026.
//

#ifndef SR_ENGINE_LIGHT_GIZMOS_H
#define SR_ENGINE_LIGHT_GIZMOS_H

#include <Engine/stdInclude.h>

#include <Graphics/Lighting/LightType.h>

#include <Utils/ECS/SceneObject.h>

namespace SR_GRAPH_NS {
    class PointLight;
}

namespace SR_CORE_GUI_NS {
    class LightGizmos : public SR_UTILS_NS::NonCopyable {
    public:
        ~LightGizmos() override;

        void Update(const SR_UTILS_NS::Set<SR_UTILS_NS::SceneObject::Ptr>& selected);
        void Clear();

    private:
        static constexpr uint32_t CIRCLE_SEGMENTS = 24;
        static constexpr uint32_t CONE_EDGES = 8;

        struct Gizmo {
            const SR_GRAPH_NS::PointLight* pLight = nullptr;
            SR_GRAPH_NS::LocalLightParams params;
            bool isDirty = true;
            uint64_t sphereId = SR_ID_INVALID;
            SR_UTILS_NS::Vector<uint64_t> lineIds;
        };

        void Draw(Gizmo& gizmo);
        void Remove(Gizmo& gizmo);
        SR_NODISCARD static bool IsChanged(const SR_GRAPH_NS::LocalLightParams& left, const SR_GRAPH_NS::LocalLightParams& right);

    private:
        SR_UTILS_NS::Vector<Gizmo> m_gizmos;
        SR_UTILS_NS::Vector<const SR_GRAPH_NS::PointLight*> m_selectedLights;
        void* m_debugDrawOwner = nullptr;

    };
}

#endif //SR_ENGINE_LIGHT_GIZMOS_H
