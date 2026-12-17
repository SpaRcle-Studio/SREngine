//
// Created by Monika on 14.02.2022.
//

#ifndef SR_ENGINE_CORE_INSPECTOR_H
#define SR_ENGINE_CORE_INSPECTOR_H

#include <Engine/GUI/PropertyDrawer.h>
#include <Engine/GUI/PropertyDrawers/ObjectPropertyDrawer.h>
#include <Engine/GUI/PropertyDrawers/PointerPropertyDrawer.h>

#include <Utils/ECS/GameObject.h>
#include <Utils/Types/RawPointerHolder.h>
#include <Utils/World/Scene.h>

#include <Graphics/GUI/Widget.h>

namespace SR_UTILS_NS {
    class Transform3D;
}

namespace SR_CORE_GUI_NS {
    class EditorGUI;
    class Hierarchy;

    class Inspector : public SR_GRAPH_GUI_NS::Widget {
        SR_CLASS()
        struct ComponentCategory {
            struct ComponentInfo {
                SR_UTILS_NS::StringAtom name;
                SR_UTILS_NS::StringAtom displayName;
                bool isBehaviour = false;
            };
            SR_UTILS_NS::Vector<ComponentInfo> components;
            SR_UTILS_NS::Map<SR_UTILS_NS::StringAtom, ComponentCategory> categories;
        };
    public:
        Inspector();

        void Update(float_t dt) override;

        void SetScene(const SR_WORLD_NS::Scene::Ptr& scene) override;

    protected:
        void Draw() override;
        void Init() override;

        void InspectGameObject();
        void InspectScene();

        void DrawComponents(SR_UTILS_NS::IComponentable* pIComponentable);

        void InspectTag(SR_UTILS_NS::StringAtom tag, const SR_HTYPES_NS::Function<void(SR_UTILS_NS::StringAtom)>& callback);
        void InspectLayer(SR_UTILS_NS::StringAtom layer, const SR_HTYPES_NS::Function<void(SR_UTILS_NS::StringAtom)>& callback);
        void DrawComponent(SR_UTILS_NS::Component* pComponent, uint32_t& index);

        void InitCategories();

    private:
        void DrawSceneObject(SR_UTILS_NS::SceneObject::Ptr& pSceneObject);

        void DrawComponentCategory(SR_UTILS_NS::IComponentable* pComponentable, ComponentCategory& category, SR_UTILS_NS::StringAtom categoryName);

        SR_NODISCARD PropertyDrawerContext CreateDrawerContext(SR_UTILS_NS::Reflection::Value* pValue);

    private:
        SR_UTILS_NS::String m_componentSearchBuffer;
        bool m_componentSearchOpened = false;

        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> m_availableComponents;
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> m_availableCppBehaviours;
        ComponentCategory m_componentsCategories;

        SR_UTILS_NS::Vector<SR_UTILS_NS::EntityId> m_pointersHolder;
        SR_UTILS_NS::SceneObject::Ptr m_sceneObject;
        Hierarchy* m_hierarchy = nullptr;
        SR_WORLD_NS::Scene::Ptr m_scene;

        struct ComponentContext {
            SR_UTILS_NS::TimePointType lastUsage;
            ObjectPropertyDrawer::Ptr pObjectDrawer;
        };
        SR_UTILS_NS::Map<SR_UTILS_NS::EntityId, ComponentContext> m_componentContexts;
        uint64_t m_maxComponentContexts = 100;

        SR_CORE_GUI_NS::PointerPropertyDrawer::Ptr m_pPointerDrawer;

        float_t m_scrollBarWidth = 0.0f;

        bool m_isDragMode = false;
        SR_HTYPES_NS::Function<void(bool drag)> m_onBeforeChangeCallback;
        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::ISerializer> m_pSOSerializer;
        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::ISerializer> m_pTransformSerializer;
        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::ISerializer> m_pComponentsSerializer;
        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::ISerializer> m_pComponentSerializer;
        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::ISerializer> m_pPrefabSOSerializer;
        SR_HTYPES_NS::Ref<SR_UTILS_NS::Component> m_editableComponent;
        SR_UTILS_NS::SceneObject::Ptr m_editablePrefabOwner;
        SR_UTILS_NS::Subscription m_moduleReloadSubscription;
        SR_UTILS_NS::String m_comboBoxBuffer;
        SR_UTILS_NS::String m_tmpBuffer;

    };
}

#endif //SR_ENGINE_CORE_INSPECTOR_H
