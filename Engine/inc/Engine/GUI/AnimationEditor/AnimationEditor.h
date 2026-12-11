//
// Created by Monika on 12.12.2026.
//

#ifndef SR_ENGINE_GUI_ANIMATION_EDITOR_H
#define SR_ENGINE_GUI_ANIMATION_EDITOR_H

#include <Engine/GUI/AnimationEditor/AnimationTimelineView.h>
#include <Engine/GUI/AnimationEditor/AnimationCurveView.h>

#include <Graphics/GUI/Widget.h>

#include <Utils/Serialization/Serializer.h>

namespace SR_ANIMATIONS_NS {
    class Animator;
    class AnimationStateMachine;
}

namespace SR_CORE_GUI_NS {
    /// Окно Animation: ключи клипа на таймлайне, редактор кривой свойства, инспектор ключа и события, добавление дорожек,
    /// запись ключей из текущего состояния объектов и предпросмотр клипа на Animator вне игры.
    /// Клип берётся у Animator (слот клипа, файл или встроенный) или открывается из файла
    class AnimationEditor : public SR_GRAPH_GUI_NS::Widget {
        SR_CLASS()
        using Super = SR_GRAPH_GUI_NS::Widget;
    public:
        AnimationEditor();
        ~AnimationEditor() override = default;

    public:
        void Init() override;
        bool OpenFile(const SR_UTILS_NS::Path& path) override;

        /// Клип Animator, если он в режиме клипа; иначе остаётся открытый клип, а Animator служит целью предпросмотра
        void InspectAnimator(const SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator>& pAnimator);

    protected:
        void Draw() override;
        void OnClose() override;

    private:
        SR_NODISCARD SR_UTILS_NS::AssetSlot* GetClipSlot();
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationClipData* GetClip();
        SR_NODISCARD float_t GetSnap() const noexcept;
        SR_NODISCARD bool CanPreview() const;
        /// Время идёт в отрисовке окна: Update редактор вызывает только у части окон
        void AdvancePlayback(const SR_ANIMATIONS_NS::AnimationClipData& clip);

        void DrawToolbar(SR_ANIMATIONS_NS::AnimationClipData* pClip);
        void DrawTrackButtons(SR_ANIMATIONS_NS::AnimationClipData& clip);
        void DrawAddPropertyPopup(SR_ANIMATIONS_NS::AnimationClipData& clip);
        void DrawAddBonePopup(SR_ANIMATIONS_NS::AnimationClipData& clip);
        /// Инспектор выделенного ключа, события или метки
        void DrawKeyInspector(SR_ANIMATIONS_NS::AnimationClipData& clip);

        /// Ключ выделенной дорожки (или всех костей) во время m_time из текущего значения свойства или трансформа кости
        void RecordKey(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track);
        void RecordAllBones(SR_ANIMATIONS_NS::AnimationClipData& clip);
        /// Индекс ключа дорожки во время m_time: существующий в пределах полкадра или новый
        SR_NODISCARD uint32_t FindOrAddKey(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track);

        void CollectObjects(SR_UTILS_NS::SceneObject& object, const SR_UTILS_NS::String& path, uint32_t depth);
        /// Клипы графа Animator: узлы Clip Player, точки blend space и клип-стейты машин корневого графа позы
        void CollectGraphClips();
        void CollectMachineClips(SR_ANIMATIONS_NS::AnimationStateMachine& machine, const SR_UTILS_NS::String& prefix, uint32_t depth);
        void AddGraphClip(SR_UTILS_NS::AssetSlot& slot, const SR_UTILS_NS::String& label);

        void BeginChange();
        void CommitChange();
        void ApplyEdit(SR_ANIMATIONS_NS::AnimationClipData& clip, bool isBoneTracks);
        void UpdatePreview();
        void StopPreview();
        void ResetSelection();

    private:
        struct SceneObjectEntry {
            SR_UTILS_NS::String path;
            SR_UTILS_NS::SceneObject* pObject = nullptr;
        };

        struct GraphClip {
            SR_UTILS_NS::String label;
            SR_UTILS_NS::AssetSlot* pSlot = nullptr;
        };

        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator> m_animator;
        /// клип из файла; используется, если у Animator нет клипа или клип открыт из файла
        SR_UTILS_NS::AssetSlot m_fileSlot;
        bool m_isFileClip = false;
        /// собираются заново каждый кадр: правка графа меняет узлы и стейты
        SR_UTILS_NS::Vector<GraphClip> m_graphClips;
        uint32_t m_graphClip = 0;

        AnimationTimelineView m_timeline;
        AnimationCurveView m_curveView;
        AnimationTimeAxis m_axis;
        AnimationEditorSelection m_selection;
        SR_UTILS_NS::Vector<AnimationTrackRef> m_tracks;

        float_t m_time = 0.f;
        float_t m_viewLength = 2.f;
        int32_t m_framesPerSecond = 30;
        bool m_isPlaying = false;
        bool m_isPreview = true;
        bool m_isPreviewDirty = true;
        const SR_ANIMATIONS_NS::Animator* m_pPreviewAnimator = nullptr;

        SR_UTILS_NS::ISerializer::UniquePtr m_serializer;
        SR_UTILS_NS::Subscription m_onCommandUndoSubscription;
        SR_UTILS_NS::Subscription m_onCommandRedoSubscription;
        SR_UTILS_NS::Subscription m_doInspectEntitySubscription;
        SR_UTILS_NS::Subscription m_beforeSceneSaveSubscription;

        SR_UTILS_NS::Vector<SceneObjectEntry> m_objects;
        uint32_t m_addObject = 0;
        SR_UTILS_NS::StringAtom m_addComponent;
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> m_addProperties;
        SR_UTILS_NS::String m_boneFilter;
        SR_UTILS_NS::String m_textBuffer;
        SR_UTILS_NS::String m_label;

    };
}

#endif //SR_ENGINE_GUI_ANIMATION_EDITOR_H
