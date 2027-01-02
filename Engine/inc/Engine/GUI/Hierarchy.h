//
// Created by Monika on 11.02.2022.
//

#ifndef SR_ENGINE_HIERARCHY_H
#define SR_ENGINE_HIERARCHY_H

#include <Engine/stdInclude.h>

#include <Graphics/GUI/Widget.h>

#include <Utils/World/Scene.h>
#include <Utils/Input/InputEvents.h>
#include <Utils/ECS/GameObject.h>

namespace SR_CORE_NS {
    class Engine;
}

namespace SR_CORE_GUI_NS {
    class Hierarchy : public SR_GRAPH_NS::GUI::Widget {
        SR_CLASS()
        using Super = SR_GRAPH_NS::GUI::Widget;
    public:
        Hierarchy();
        ~Hierarchy() override;

    public:
        void Update(float_t dt) override;

        void SetManager(SR_GRAPH_GUI_NS::WidgetManager* pManager) override;
        void SetScene(const SR_WORLD_NS::Scene::Ptr& scene) override;

        void OnKeyDown(const SR_UTILS_NS::KeyboardInputData* data) override;
        void OnKeyUp(const SR_UTILS_NS::KeyboardInputData* data) override;

        SR_NODISCARD const SR_UTILS_NS::Set<SR_UTILS_NS::SceneObject::Ptr>& GetSelected() const;
        SR_NODISCARD SR_GRAPH_NS::GUI::Widget* GetSceneRunnerWidget() const noexcept;

        void ClearSelected();
        void SelectGameObject(const SR_UTILS_NS::SceneObject::Ptr& ptr);
        void SelectGameObjects(const SR_UTILS_NS::Set<SR_UTILS_NS::SceneObject::Ptr>& ptrs);

        void SetSelectedImpl(const SR_UTILS_NS::Set<SR_UTILS_NS::SceneObject::Ptr>& changeSelected);

    private:
        void ExpandPath(const SR_UTILS_NS::SceneObject::Ptr& gm);
        void Draw() override;
        void CheckSelected(const SR_UTILS_NS::SceneObject::Ptr& gm);
        void SR_INLINE ContextMenu();
        void ChildContextMenu(const SR_UTILS_NS::SceneObject::Ptr& gm, uint64_t id);
        void DrawChild(const SR_UTILS_NS::SceneObject::Ptr& root, uint32_t prefabIndex);
        void AppendSelectedIds(const SR_UTILS_NS::SceneObject::Ptr& root, bool hasSelectedParent);
        SR_NODISCARD bool IsTopLevelSelected(const SR_UTILS_NS::SceneObject::Ptr& sceneObject) const;
        void SR_INLINE Copy() const;
        void SR_INLINE Paste(const SR_UTILS_NS::SceneObject::Ptr& pParent, bool fromGUI);
        void SR_INLINE Delete();

    private:
        Engine* m_engine = nullptr;
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> m_availableUINodes;
        SR_WORLD_NS::Scene::Ptr m_scene;
        SR_UTILS_NS::Vector<uint64_t> m_pointersHolder;
        SR_UTILS_NS::Set<SR_UTILS_NS::SceneObject::Ptr> m_selected;
        SR_UTILS_NS::Vector<SR_UTILS_NS::SceneObject::Ptr> m_tree;
        SR_UTILS_NS::Vector<SR_UTILS_NS::SceneObject::Ptr> m_visibleItems;
        SR_UTILS_NS::Vector<SR_UTILS_NS::SceneObject::Ptr> m_previousVisibleItems;
        SR_UTILS_NS::SceneObject::Ptr m_selectionAnchor;

        std::atomic<bool> m_shiftPressed;
        bool m_ctrlPressed = false;
        bool m_showHidden = false;

        SR_UTILS_NS::EntityId m_renamingId = SR_ID_INVALID;
        SR_UTILS_NS::String m_renameBuffer;
        bool m_renameFocusRequested = false;

        SR_GRAPH_NS::GUI::Widget* m_sceneRunnerWidget = nullptr;

    };
}

#endif //SR_ENGINE_HIERARCHY_H
