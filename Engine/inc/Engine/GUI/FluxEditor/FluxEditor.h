//
// Created by Monika on 18.08.2026.
//

#ifndef SR_ENGINE_CORE_GUI_FLUX_EDITOR_H
#define SR_ENGINE_CORE_GUI_FLUX_EDITOR_H

#include <Engine/GUI/PropertyDrawer.h>
#include <Engine/GUI/FluxEditor/FluxNodeLayout.h>
#include <Engine/GUI/FluxEditor/AnimatorStateMachineView.h>
#include <Engine/GUI/FluxEditor/AnimationBlendSpaceView.h>
#include <Engine/GUI/PropertyDrawers/ValuePropertyDrawer.h>
#include <Engine/GUI/PropertyDrawers/ObjectPropertyDrawer.h>

#include <Graphics/GUI/NodeWidget.h>
#include <Graphics/Animations/AnimationGraph.h>

#include <Utils/Flux/Graph/FluxGraphAsset.h>
#include <Utils/Types/RefObject.h>
#include <Utils/Types/SortedVector.h>

namespace SR_FLUX_NS {
    class FluxRuntime;
    class FluxComponent;
}

namespace SR_ANIMATIONS_NS {
    class Animator;
    class AnimationStateMachineNode;
    class AnimationStateTransition;
    struct AnimationStateMachineRuntime;
}

namespace SR_CORE_GUI_NS {
    class FluxEditor : public SR_GRAPH_GUI_NS::NodeWidget {
        SR_CLASS()
        using Super = SR_GRAPH_GUI_NS::NodeWidget;
    public:
        FluxEditor();
        ~FluxEditor() override = default;

    public:
        /// .flux или .animator: у аниматора на холсте его граф позы, машины узлов открываются внутри окна
        void Inspect(const SR_UTILS_NS::Path& path);
        /// Live-режим аниматора: граф Animator (из файла или встроенный) правится на месте, видны активные стейты
        void InspectAnimator(const SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator>& pAnimator);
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
        void ResetInspected();
        void InspectAnimationGraph(const SR_ANIMATIONS_NS::AnimationGraph::Ptr& pGraph, const SR_UTILS_NS::DataAsset::Ptr& pAsset);
        /// объект, который сохраняет команда undo: граф аниматора целиком или Flux-граф
        SR_NODISCARD SR_HTYPES_NS::Ref<SR_UTILS_NS::SRClass> GetCommandRoot() const;
        struct AnimatorLocation {
            SR_FLUX_NS::FluxGraph* pGraph = nullptr;
            /// nullptr - на холсте граф pGraph
            SR_ANIMATIONS_NS::AnimationStateMachine* pMachine = nullptr;
            /// число шагов m_animatorPath, которые удалось пройти
            uint32_t depth = 0;
        };

        /// onStep получает глубину после шага и имя того, что шаг открыл
        SR_NODISCARD AnimatorLocation ResolveAnimatorPath(const SR_HTYPES_NS::Function<void(uint32_t, SR_UTILS_NS::StringAtom)>* pOnStep = nullptr) const;
        /// шаг применяется в начале кадра: в графе - идентификатор узла State Machine или Sub-graph, в машине - индекс стейта
        /// или правило перехода (MakeTransitionStep)
        void OpenAnimatorStep(uint32_t step);
        SR_NODISCARD static uint32_t MakeTransitionStep(uint32_t stateIndex, uint32_t transitionIndex);
        void DrawTransitionRule(SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateTransition& transition);
        void OpenAnimatorDepth(uint32_t depth);
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationStateMachine* GetOpenedMachine() const;
        /// домен графа на холсте: в режиме аниматора это может быть Logic-граф Event Graph
        SR_NODISCARD SR_FLUX_NS::FluxGraphDomain GetCanvasDomain() const;
        /// nullptr вне live-режима
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationStateMachineRuntime* GetOpenedMachineRuntime() const;
        void ApplyCanvasRequests();
        void DrawBreadcrumbs();
        void DrawParameterSelector(SR_FLUX_NS::FluxNativeNode& native);
        void DrawLiveParameters();
        void DrawLiveSlots();
        SR_NODISCARD static SR_UTILS_NS::StringAtom GetPaletteCategory(SR_FLUX_NS::FluxGraphNodeType type);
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

        /// FluxComponent пересоздаёт рантайм по ревизии программы: подсветка переподключается к текущему
        void AttachRuntime();
        void DetachRuntime();
        /// FluxInstruction::debugGraph инструкций узлов графа
        SR_NODISCARD static uint32_t GetDebugGraph(const SR_FLUX_NS::FluxGraph& graph);
        SR_NODISCARD static uint64_t MakeExecutedNodeKey(uint32_t debugGraph, uint32_t nodeId);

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

        /// режим аниматора: m_pGraph - граф позы этого графа
        SR_ANIMATIONS_NS::AnimationGraph::Ptr m_animationGraph;
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator> m_animator;
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> m_liveSlots;
        SR_UTILS_NS::Path m_oneShotClip;
        static constexpr uint32_t TransitionStepFlag = 1u << 31;
        /// первый шаг пути, открывающий Event Graph графа аниматора
        static constexpr uint32_t EventGraphStep = SR_UINT32_MAX - 1;

        /// путь от графа позы до открытого на холсте, шаги - как у OpenAnimatorStep; пустой - на холсте граф позы
        SR_UTILS_NS::Vector<uint32_t> m_animatorPath;
        uint32_t m_requestedStep = SR_ID_INVALID;
        uint32_t m_requestedDepth = SR_ID_INVALID;
        AnimatorStateMachineView m_machineView;
        AnimationBlendSpaceView m_blendSpaceView;
        SR_HTYPES_NS::Ref<ObjectPropertyDrawer> m_propertyDrawer;
        SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativeNode::Ptr> m_nativePrototypes;
        bool m_isNativePaletteBuilt = false;

        struct PaletteItem {
            SR_UTILS_NS::StringAtom category;
            SR_UTILS_NS::StringAtom label;
            SR_FLUX_NS::FluxGraphNode node;
            /// у нативного узла в граф добавляется копия прототипа
            const SR_FLUX_NS::FluxNativeNode* pPrototype = nullptr;
        };
        SR_UTILS_NS::Vector<PaletteItem> m_paletteItems;
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> m_paletteCategories;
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
        SR_HTYPES_NS::WeakRef<SR_FLUX_NS::FluxComponent> m_fluxComponent;
        SR_HTYPES_NS::WeakRef<SR_FLUX_NS::FluxRuntime> m_runtime;

        /// ключи MakeExecutedNodeKey
        SR_UTILS_NS::SortedVector<uint64_t> m_executedNodes;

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

        SR_UTILS_NS::String m_nameBuffer;
        SR_UTILS_NS::String m_objectBuffer;
        SR_UTILS_NS::String m_functionBuffer;
        SR_UTILS_NS::String m_castTypeBuffer;
        SR_UTILS_NS::String m_newVariableName;

    };
}

#endif //SR_ENGINE_CORE_GUI_FLUX_EDITOR_H
