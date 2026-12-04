//
// Created by Monika on 18.08.2026.
//

#ifndef SR_ENGINE_CORE_GUI_FLUX_EDITOR_H
#define SR_ENGINE_CORE_GUI_FLUX_EDITOR_H

#include <Engine/GUI/PropertyDrawer.h>
#include <Engine/GUI/FluxEditor/FluxNodeLayout.h>
#include <Engine/GUI/PropertyDrawers/ValuePropertyDrawer.h>
#include <Engine/GUI/PropertyDrawers/ObjectPropertyDrawer.h>

#include <Graphics/GUI/NodeWidget.h>

#include <Utils/Flux/Graph/FluxGraphAsset.h>
#include <Utils/Types/RefObject.h>
#include <Utils/Types/SortedVector.h>

namespace SR_FLUX_NS {
    class FluxRuntime;
}

namespace SR_CORE_GUI_NS {
    class FluxEditor : public SR_GRAPH_GUI_NS::NodeWidget {
        SR_CLASS()
        using Super = SR_GRAPH_GUI_NS::NodeWidget;
    public:
        FluxEditor();
        ~FluxEditor() override = default;

    public:
        void Inspect(const SR_UTILS_NS::Path& path);
        /// Граф, встроенный во владельца: правится на месте и сохраняется вместе с ним.
        /// pOwnerAsset - файл владельца, который сохраняет кнопка Save
        void InspectEmbedded(SR_FLUX_NS::FluxGraph* pGraph, const SR_UTILS_NS::DataAsset::Ptr& pOwnerAsset = SR_UTILS_NS::DataAsset::Ptr());
        void Init() override;

    protected:
        void DrawNodeEditor() override;
        void DrawInspectPanel() override;

        void TopPanelSave() override;
        void TopPanelOpen() override;
        void Execute() override;

        void SyncLogicToVisual();
        void SyncVisualToLogic();

        void OnNodeTypeSelected(SR_UTILS_NS::StringAtom type, SR_MATH_NS::FVector2 pos) override;
        void OnKeyDown(const SR_UTILS_NS::KeyboardInputData* data) override;

    private:
        void DrawPaletteItems(const SR_HTYPES_NS::Function<void(const SR_FLUX_NS::FluxGraphNode&)>& onSelected);
        void AddNodeAt(const SR_FLUX_NS::FluxGraphNode& node, SR_MATH_NS::FVector2 pos);
        void BeginGraphChange();
        void OpenFunction(SR_UTILS_NS::StringAtom name);
        void DrawFunctionsInspector(SR_FLUX_NS::FluxGraph& root);
        void DrawObjectProperties(SR_UTILS_NS::SRClass& object);
        void DrawCreateNodeMenu(const SR_MATH_NS::FVector2& popupPos);
        void DrawLinkDroppedMenu(const SR_MATH_NS::FVector2& popupPos);
        void OnLinkDropped(SR_IMMEDIATE_GUI_NS::PinInstance& pin);
        /// создаёт узел и подключает его первый подходящий пин к пину, от которого тянули связь
        void CreateNodeFromDroppedLink(const SR_FLUX_NS::FluxGraphNode& node, SR_MATH_NS::FVector2 pos);
        void DrawNodeInspector(SR_FLUX_NS::FluxGraphNode& node);
        void DrawConstantInspector(SR_FLUX_NS::FluxGraphNode& node);
        void DrawCallableInspector(SR_FLUX_NS::FluxGraphNode& node);
        void DrawCastInspector(SR_FLUX_NS::FluxGraphNode& node);
        void DrawPropertyInspector(SR_FLUX_NS::FluxGraphNode& node);
        void DrawVariableSelector(SR_FLUX_NS::FluxGraphNode& node);
        void DrawGraphInspector();
        void CopySelectedNodes();
        void PasteNodes();
        void DrawGraphPreviewCode();

        void OnLinkCreated(SR_IMMEDIATE_GUI_NS::LinkInstance& link);
        void OnLinkDeleted(SR_IMMEDIATE_GUI_NS::LinkInstance& link);
        void OnNodeDeleted(SR_IMMEDIATE_GUI_NS::NodeInstance& node);

        /// удаление откладывается до конца кадра: связи редактора адресуются индексами, которые
        /// сдвигаются при удалении, а за один кадр редактор может удалить сразу несколько элементов
        void ApplyPendingRemoves();

        /// граф на холсте: тело открытой функции или сам граф
        SR_NODISCARD SR_FLUX_NS::FluxGraph* GetGraph() const;
        SR_NODISCARD SR_FLUX_NS::FluxGraphNode* GetSelectedNode() const;

        /// узлы адресуются идентификаторами, связи - индексами, так как указатели на элементы
        /// графа инвалидируются при добавлении и удалении
        SR_NODISCARD static void* ToUserData(uint32_t value);
        SR_NODISCARD static uint32_t FromUserData(const void* pUserData);

        SR_NODISCARD bool IsHoveredImpl() const override;
        SR_NODISCARD bool IsFocusedImpl() const override;

    protected:
        /// файл, в котором сохраняется граф: сам граф или его владелец
        SR_UTILS_NS::DataAsset::Ptr m_graphAsset;
        SR_FLUX_NS::FluxGraph::Ptr m_pGraph;
        SR_UTILS_NS::StringAtom m_openedFunction;
        /// смена графа на холсте применяется в начале кадра: во время отрисовки узлы хранят экземпляры редактора
        SR_UTILS_NS::StringAtom m_requestedFunction;
        bool m_hasFunctionRequest = false;
        SR_HTYPES_NS::Ref<ObjectPropertyDrawer> m_propertyDrawer;
        SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativeNode::Ptr> m_nativePrototypes;
        bool m_isNativePaletteBuilt = false;
        SR_UTILS_NS::String m_newFunctionName;
        SR_UTILS_NS::Subscription m_onCommandUndoSubscription;
        SR_UTILS_NS::Subscription m_onCommandRedoSubscription;
        SR_UTILS_NS::Subscription m_doInspectEntitySubscription;
        SR_UTILS_NS::String m_backgroundText;
        bool m_skipInspect = false;
        bool m_previewCompiled = false;
        SR_UTILS_NS::String m_previewCode;
        SR_UTILS_NS::String m_previewLine;
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringView> m_previewCodeLines;
        SR_UTILS_NS::Vector<ValuePropertyDrawer::Ptr> m_valueDrawers;

        SR_UTILS_NS::Vector<SR_FLUX_NS::FluxGraphLink> m_brokenLinks;
        SR_UTILS_NS::Vector<SR_IMMEDIATE_GUI_NS::NodeInstance*> m_nodes;
        SR_UTILS_NS::Vector<FluxNodeLayout> m_layouts;
        SR_UTILS_NS::Vector<uint32_t> m_pendingNodeRemoves;
        SR_UTILS_NS::Vector<SR_FLUX_NS::FluxGraphLink> m_pendingLinkRemoves;
        SR_HTYPES_NS::WeakRef<SR_FLUX_NS::FluxRuntime> m_runtime;

        SR_UTILS_NS::SortedVector<uint32_t> m_executedNodes;

        /// пин, от которого протянули связь в пустое место. Пины редактора пересоздаются каждый
        /// кадр, поэтому хранится не указатель, а идентификатор узла и индекс пина
        struct DroppedLinkPin {
            uint32_t nodeId = SR_UINT32_MAX;
            uint32_t pinIndex = SR_UINT32_MAX;
            bool isInput = false;
            bool isFlow = false;
            /// класс объекта, который выдаёт выходной пин - для него предлагаются свойства и методы
            SR_UTILS_NS::StringAtom className;
        } m_droppedLinkPin;

        std::string m_nameBuffer;
        std::string m_objectBuffer;
        std::string m_functionBuffer;
        std::string m_castTypeBuffer;
        std::string m_newVariableName;

    };
}

#endif //SR_ENGINE_CORE_GUI_FLUX_EDITOR_H
