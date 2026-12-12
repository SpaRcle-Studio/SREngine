//
// Created by Monika on 12.12.2026.
//

#include <Engine/GUI/AnimationEditor/AnimationEditor.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/GUI/Hierarchy.h>
#include <Engine/EngineCommands.h>

#include <Graphics/Animations/Animator.h>
#include <Graphics/Animations/AnimationPoseNodes.h>
#include <Graphics/Animations/AnimationBlendSpaceNodes.h>
#include <Graphics/Animations/Skeleton.h>
#include <Graphics/Animations/Bone.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Utils/FileSystem/FileDialog.h>
#include <Utils/Events/Broadcaster.h>
#include <Utils/Common/SubscriptionMessage.h>
#include <Utils/Common/StringFormat.h>
#include <Utils/ECS/GameObject.h>
#include <Utils/ECS/Transform.h>

#include <Codegen/AnimationEditor.generated.hpp>

namespace SR_CORE_GUI_NS {
    static const SR_MATH_NS::FColor AnimationEditorHintColor = SR_MATH_NS::FColor(0.6f, 0.6f, 0.65f, 1.f);

    AnimationEditor::AnimationEditor()
        : Super("Animation")
        , m_fileSlot(SR_ANIMATIONS_NS::AnimationClip::GetClassStaticName(), SR_ANIMATIONS_NS::AnimationClipData::GetClassStaticName())
    { }

    void AnimationEditor::Init() {
        Super::Init();

        m_onCommandUndoSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_COMMAND_UNDO_ID, [this](const SR_UTILS_NS::SubscriptionMessage&) {
            m_isPreviewDirty = true;
        });
        m_onCommandRedoSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_COMMAND_REDO_ID, [this](const SR_UTILS_NS::SubscriptionMessage&) {
            m_isPreviewDirty = true;
        });
        m_beforeSceneSaveSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_BEFORE_SCENE_SAVE_ID, [this](const SR_UTILS_NS::SubscriptionMessage&) {
            StopPreview();
        });
        m_doInspectEntitySubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_DO_INSPECT_ENTITY_ID, [this](const SR_UTILS_NS::SubscriptionMessage& message) {
            if (message.GetStringAtom("ClassName") != AnimationEditor::GetClassStaticName()) {
                return;
            }

            auto&& pEngine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
            auto&& pEntity = pEngine->GetScene()->GetEntityController()->FindById(message.GetInt("EntityId"));
            if (auto&& pAnimator = pEntity ? pEntity.DynamicCast<SR_ANIMATIONS_NS::Animator>() : SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator>()) {
                InspectAnimator(pAnimator);
                Open();
            }
        });
    }

    void AnimationEditor::InspectAnimator(const SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator>& pAnimator) {
        StopPreview();

        m_animator = pAnimator;
        m_graphClip = 0;
        if (m_animator && (m_animator->GetClipSlot().GetMode() != SR_UTILS_NS::AssetSlotMode::None || m_animator->GetGraphSlot().GetMode() != SR_UTILS_NS::AssetSlotMode::None)) {
            m_isFileClip = false;
        }

        ResetSelection();
    }

    bool AnimationEditor::OpenFile(const SR_UTILS_NS::Path& path) {
        if (!SR_ANIMATIONS_NS::AnimationClip::GetMetaStatic()->HasExtension(path.GetExtension())) {
            return false;
        }

        StopPreview();

        if (!m_fileSlot.SetFile(path.RemoveSubPath(SR_UTILS_NS::ResourceManager::Instance().GetResPath()))) {
            SR_ERROR("AnimationEditor::OpenFile() : failed to open animation clip \"{}\"!", path);
            return false;
        }

        m_isFileClip = true;
        ResetSelection();
        Open();

        return true;
    }

    void AnimationEditor::OnClose() {
        StopPreview();
        m_isPlaying = false;
        Super::OnClose();
    }

    void AnimationEditor::ResetSelection() {
        m_selection.Clear();
        m_time = 0.f;
        m_isPlaying = false;
        m_isPreviewDirty = true;
    }

    const SR_UTILS_NS::AssetSlot* AnimationEditor::GetClipSlot() {
        if (m_isFileClip && m_fileSlot.GetMode() != SR_UTILS_NS::AssetSlotMode::None) {
            return &m_fileSlot;
        }

        if (m_animator && m_animator->GetClipSlot().GetMode() != SR_UTILS_NS::AssetSlotMode::None) {
            return &m_animator->GetClipSlot();
        }

        if (!m_graphClips.empty()) {
            return m_graphClips[SR_MIN(m_graphClip, static_cast<uint32_t>(m_graphClips.size() - 1))].pSlot;
        }

        return m_fileSlot.GetMode() != SR_UTILS_NS::AssetSlotMode::None ? &m_fileSlot : nullptr;
    }

    void AnimationEditor::AddGraphClip(const SR_UTILS_NS::AssetSlot& slot, const SR_UTILS_NS::String& label) {
        if (slot.GetMode() == SR_UTILS_NS::AssetSlotMode::None) {
            return;
        }

        auto&& clip = m_graphClips.emplace_back();
        clip.pSlot = &slot;
        clip.label = label;
        clip.label += slot.GetMode() == SR_UTILS_NS::AssetSlotMode::File ? SR_UTILS_NS::StringView(" : ") : SR_UTILS_NS::StringView(" : embedded");
        if (slot.GetMode() == SR_UTILS_NS::AssetSlotMode::File) {
            clip.label += slot.GetPath().GetBaseNameView();
        }
    }

    void AnimationEditor::CollectMachineClips(const SR_ANIMATIONS_NS::AnimationStateMachine& machine, const SR_UTILS_NS::String& prefix, uint32_t depth) {
        static constexpr uint32_t maxDepth = 8;
        if (depth > maxDepth) {
            return;
        }

        for (auto&& pState : machine.GetStates()) {
            if (!pState) {
                continue;
            }

            SR_UTILS_NS::String label = prefix;
            label += pState->GetStateName().ToStringView();

            if (auto&& pClipState = dynamic_cast<const SR_ANIMATIONS_NS::AnimationClipState*>(pState.Get())) {
                AddGraphClip(pClipState->GetClipSlot(), label);
                continue;
            }

            if (auto&& pSubState = dynamic_cast<const SR_ANIMATIONS_NS::AnimationSubStateMachineState*>(pState.Get()); pSubState && pSubState->GetSubMachine()) {
                label += " / ";
                CollectMachineClips(*pSubState->GetSubMachine(), label, depth + 1);
            }
        }
    }

    void AnimationEditor::CollectGraphClips() {
        m_graphClips.clear();

        /// граф берётся из слота: вне игры Animator не синхронизирует источники
        auto&& pGraph = m_animator ? m_animator->GetGraphSlot().GetData<SR_ANIMATIONS_NS::AnimationGraph>() : nullptr;
        auto&& pPoseGraph = pGraph ? pGraph->GetPoseGraph() : nullptr;
        if (!pPoseGraph) {
            return;
        }

        for (auto&& node : pPoseGraph->GetNodes()) {
            auto&& pNative = node.GetNative().Get();
            if (!pNative) {
                continue;
            }

            m_label = pNative->GetTitle().ToStringView();

            if (auto&& pPlayer = dynamic_cast<const SR_ANIMATIONS_NS::AnimationClipPlayerNode*>(pNative)) {
                AddGraphClip(pPlayer->GetClipSlot(), m_label);
            }
            else if (auto&& pBlendSpace = dynamic_cast<const SR_ANIMATIONS_NS::AnimationBlendSpaceNode*>(pNative)) {
                auto&& samples = pBlendSpace->GetSamples();
                for (uint32_t i = 0; i < samples.size(); ++i) {
                    SR_UTILS_NS::String label = m_label;
                    SR_UTILS_NS::FormatTo(label, " / point {}", i);
                    AddGraphClip(samples[i].clip, label);
                }
            }
            else if (auto&& pMachineNode = dynamic_cast<const SR_ANIMATIONS_NS::AnimationStateMachineNode*>(pNative); pMachineNode && pMachineNode->GetMachine()) {
                SR_UTILS_NS::String prefix = m_label;
                prefix += " / ";
                CollectMachineClips(*pMachineNode->GetMachine(), prefix, 0);
            }
        }
    }

    SR_ANIMATIONS_NS::AnimationClipData* AnimationEditor::GetClip() {
        auto&& pSlot = GetClipSlot();
        return pSlot ? pSlot->GetData<SR_ANIMATIONS_NS::AnimationClipData>() : nullptr;
    }

    float_t AnimationEditor::GetSnap() const noexcept {
        return m_framesPerSecond > 0 ? 1.f / static_cast<float_t>(m_framesPerSecond) : 0.f;
    }

    bool AnimationEditor::CanPreview() const {
        return m_isPreview && m_animator && !m_animator->IsPlayingMode();
    }

    void AnimationEditor::AdvancePlayback(const SR_ANIMATIONS_NS::AnimationClipData& clip) {
        if (!m_isPlaying) {
            return;
        }

        const float_t duration = clip.GetDuration();

        m_time += SR_IMMEDIATE_GUI_NS::GetDeltaTime();
        if (duration > 0.f && m_time > duration) {
            m_time = std::fmod(m_time, duration);
        }

        m_isPreviewDirty = true;
    }

    void AnimationEditor::Draw() {
        SR_TRACY_ZONE;

        CollectGraphClips();

        auto&& pClip = GetClip();

        DrawToolbar(pClip);

        if (!pClip) {
            StopPreview();
            SR_IMMEDIATE_GUI_NS::TextColored(AnimationEditorHintColor, "Select an Animator with a clip in the hierarchy and press \"Animator from selection\", or open an .animation file.");
            return;
        }

        AdvancePlayback(*pClip);
        AnimationTrackModel::CollectTracks(*pClip, m_tracks);

        if (m_selection.hasTrack && !AnimationTrackModel::IsValid(*pClip, m_selection.track)) {
            m_selection.Clear();
        }
        if (m_selection.HasKey() && m_selection.key >= AnimationTrackModel::GetKeyCount(*pClip, m_selection.track)) {
            m_selection.key = SR_ID_INVALID;
        }

        DrawTrackButtons(*pClip);

        m_axis.start = 0.f;
        m_axis.end = SR_MAX(m_viewLength, 0.1f);

        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();

        const SR_MATH_NS::FVector2 available = SR_IMMEDIATE_GUI_NS::GetContentRegionAvail();
        const SR_MATH_NS::FVector2 origin = SR_IMMEDIATE_GUI_NS::GetCursorScreenPos();
        const float_t bottomHeight = SR_CLAMP(available.y * 0.45f, 120.f * dpiScale, 260.f * dpiScale);

        auto&& onBeforeChange = [this]() {
            BeginChange();
        };

        auto&& timelineResult = m_timeline.Draw(*pClip, m_tracks, m_axis, m_selection, m_time, GetSnap(),
            SR_MATH_NS::FVector2(available.x, SR_MAX(available.y - bottomHeight, 60.f * dpiScale)), onBeforeChange);

        if (timelineResult.isChanged) {
            ApplyEdit(*pClip, timelineResult.isBoneTracksChanged);
        }

        if (timelineResult.isTimeChanged) {
            m_isPlaying = false;
            m_isPreviewDirty = true;
        }

        const float_t bottomTop = origin.y + SR_MAX(available.y - bottomHeight, 60.f * dpiScale) + 4.f * dpiScale;

        SR_IMMEDIATE_GUI_NS::SetCursorScreenPos(SR_MATH_NS::FVector2(origin.x, bottomTop));
        if (SR_IMMEDIATE_GUI_NS::BeginChild("##KeyInspector", SR_MATH_NS::FVector2(AnimationTimelineView::GetLabelWidth() - 6.f * dpiScale, bottomHeight - 8.f * dpiScale), SR_IMMEDIATE_GUI_NS::ChildWindowFlags::Borders)) {
            DrawKeyInspector(*pClip);
        }
        SR_IMMEDIATE_GUI_NS::EndChild();

        SR_IMMEDIATE_GUI_NS::SetCursorScreenPos(SR_MATH_NS::FVector2(m_axis.left, bottomTop));
        if (m_selection.hasTrack && m_selection.track.type == AnimationTrackType::Property) {
            auto&& curveResult = m_curveView.Draw(*pClip, m_selection.track, m_axis, m_selection, GetSnap(), bottomHeight - 8.f * dpiScale, onBeforeChange);
            if (curveResult.isChanged) {
                ApplyEdit(*pClip, false);
            }
        }
        else {
            SR_IMMEDIATE_GUI_NS::TextColored(AnimationEditorHintColor, "Select a property track to edit its curve.");
        }

        CommitChange();
        UpdatePreview();
    }

    void AnimationEditor::DrawToolbar(SR_ANIMATIONS_NS::AnimationClipData* pClip) {
        if (SR_IMMEDIATE_GUI_NS::Button("Animator from selection")) {
            if (auto&& pHierarchy = GetManager()->GetWidget<Hierarchy>()) {
                for (auto&& pObject : pHierarchy->GetSelected()) {
                    if (auto&& pAnimator = pObject ? pObject->GetComponent<SR_ANIMATIONS_NS::Animator>() : SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator>()) {
                        InspectAnimator(pAnimator);
                        break;
                    }
                }
            }
        }

        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::Button("Open clip...")) {
            auto&& path = SR_UTILS_NS::FileDialog::Instance().OpenDialog(SR_UTILS_NS::ResourceManager::Instance().GetResPath(), { { "Animation", "animation" } });
            if (!path.IsEmpty()) {
                SR_MAYBE_UNUSED const bool isOpened = OpenFile(path);
            }
        }

        const bool isGraphClip = !m_isFileClip && m_animator && m_animator->GetClipSlot().GetMode() == SR_UTILS_NS::AssetSlotMode::None && !m_graphClips.empty();
        if (isGraphClip) {
            m_graphClip = SR_MIN(m_graphClip, static_cast<uint32_t>(m_graphClips.size() - 1));
            SR_IMMEDIATE_GUI_NS::SameLine();
            SR_IMMEDIATE_GUI_NS::PushItemWidth(260.f * SR_IMMEDIATE_GUI_NS::GetDpiScale());
            if (SR_IMMEDIATE_GUI_NS::BeginCombo("Clip", m_graphClips[m_graphClip].label.c_str())) {
                for (uint32_t i = 0; i < m_graphClips.size(); ++i) {
                    if (SR_IMMEDIATE_GUI_NS::Selectable(m_graphClips[i].label.c_str(), i == m_graphClip) && i != m_graphClip) {
                        StopPreview();
                        m_graphClip = i;
                        ResetSelection();
                    }
                }
                SR_IMMEDIATE_GUI_NS::EndCombo();
            }
            SR_IMMEDIATE_GUI_NS::PopItemWidth();
        }

        auto&& pSlot = GetClipSlot();
        const bool isFile = pSlot && pSlot->GetMode() == SR_UTILS_NS::AssetSlotMode::File;

        SR_IMMEDIATE_GUI_NS::SameLine();
        if (!isFile) {
            SR_IMMEDIATE_GUI_NS::BeginDisabled();
        }
        if (SR_IMMEDIATE_GUI_NS::Button("Save") && pSlot && !pSlot->SaveFile()) {
            SR_ERROR("AnimationEditor::DrawToolbar() : failed to save animation clip \"{}\"!", pSlot->GetPath());
        }
        if (!isFile) {
            SR_IMMEDIATE_GUI_NS::EndDisabled();
        }

        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::Checkbox("Preview", &m_isPreview)) {
            m_isPreviewDirty = true;
        }

        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::Button(m_isPlaying ? "Pause" : "Play")) {
            m_isPlaying = !m_isPlaying;
        }

        SR_IMMEDIATE_GUI_NS::SameLine();
        SR_IMMEDIATE_GUI_NS::PushItemWidth(80.f * SR_IMMEDIATE_GUI_NS::GetDpiScale());
        if (SR_IMMEDIATE_GUI_NS::DragFloat("Time", &m_time, 0.01f, 0.f, 10000.f)) {
            m_time = SR_MAX(m_time, 0.f);
            m_isPreviewDirty = true;
        }
        SR_IMMEDIATE_GUI_NS::SameLine();
        SR_IMMEDIATE_GUI_NS::DragFloat("View", &m_viewLength, 0.05f, 0.1f, 10000.f, "%.2f s");
        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::InputInt("FPS", &m_framesPerSecond, 0, 0)) {
            m_framesPerSecond = SR_CLAMP(m_framesPerSecond, 0, 240);
        }
        SR_IMMEDIATE_GUI_NS::PopItemWidth();

        m_label.clear();
        if (m_animator) {
            SR_UTILS_NS::FormatTo(m_label, "Animator: {}", m_animator->GetGameObject() ? m_animator->GetGameObject()->GetName() : SR_UTILS_NS::StringAtom("?"));
        }
        else {
            m_label += "No Animator: preview is off";
        }

        if (pSlot) {
            m_label += "   |   Clip: ";
            if (pSlot->GetMode() == SR_UTILS_NS::AssetSlotMode::File) {
                m_label += pSlot->GetPath().ToStringView();
            }
            else {
                m_label += "embedded in the Animator (saved with the scene)";
            }
        }

        if (pClip) {
            SR_UTILS_NS::FormatTo(m_label, "   |   Duration: {:.2f} s", pClip->GetDuration());
        }

        SR_IMMEDIATE_GUI_NS::TextColored(AnimationEditorHintColor, "%s", m_label.c_str());
    }

    void AnimationEditor::DrawTrackButtons(SR_ANIMATIONS_NS::AnimationClipData& clip) {
        const bool isAuthored = clip.GetSource() == SR_ANIMATIONS_NS::AnimationClipSource::Authored;

        if (!isAuthored) {
            SR_IMMEDIATE_GUI_NS::TextColored(AnimationEditorHintColor, "Bone keys come from FBX.");
            SR_IMMEDIATE_GUI_NS::SameLine();
            if (clip.CanMakeEditable() && SR_IMMEDIATE_GUI_NS::Button("Make Editable")) {
                BeginChange();
                clip.MakeEditable();
                ApplyEdit(clip, true);
            }
            SR_IMMEDIATE_GUI_NS::SameLine();
        }

        if (!m_animator) {
            SR_IMMEDIATE_GUI_NS::BeginDisabled();
        }

        if (SR_IMMEDIATE_GUI_NS::Button("+ Property") && m_animator) {
            m_objects.clear();
            if (auto&& pRoot = m_animator->GetSceneObject()) {
                CollectObjects(*pRoot, SR_UTILS_NS::String(), 0);
            }
            m_addObject = 0;
            m_addComponent = SR_UTILS_NS::StringAtom();
            m_addProperties.clear();
            SR_IMMEDIATE_GUI_NS::OpenPopup("##AddProperty");
        }

        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::Button("+ Bone")) {
            m_boneFilter.clear();
            SR_IMMEDIATE_GUI_NS::OpenPopup("##AddBone");
        }

        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::Button("Key") && m_selection.hasTrack) {
            RecordKey(clip, m_selection.track);
        }

        SR_IMMEDIATE_GUI_NS::SameLine();
        if (!isAuthored) {
            SR_IMMEDIATE_GUI_NS::BeginDisabled();
        }
        if (SR_IMMEDIATE_GUI_NS::Button("Key all bones")) {
            RecordAllBones(clip);
        }
        if (!isAuthored) {
            SR_IMMEDIATE_GUI_NS::EndDisabled();
        }

        if (!m_animator) {
            SR_IMMEDIATE_GUI_NS::EndDisabled();
        }

        SR_IMMEDIATE_GUI_NS::SameLine();
        SR_IMMEDIATE_GUI_NS::TextColored(AnimationEditorHintColor, "Key - value of the selected track at the current time from the scene");

        DrawAddPropertyPopup(clip);
        DrawAddBonePopup(clip);
    }

    void AnimationEditor::CollectObjects(SR_UTILS_NS::SceneObject& object, const SR_UTILS_NS::String& path, uint32_t depth) {
        static constexpr uint32_t maxObjects = 512;
        static constexpr uint32_t maxDepth = 16;

        if (m_objects.size() >= maxObjects || depth > maxDepth) {
            return;
        }

        auto&& entry = m_objects.emplace_back();
        entry.path = path;
        entry.pObject = &object;

        for (auto&& pChild : object.GetChildrenRef()) {
            if (!pChild) {
                continue;
            }

            SR_UTILS_NS::String childPath = path;
            if (!childPath.empty()) {
                childPath += "/";
            }
            childPath += pChild->GetName().ToStringView();

            CollectObjects(*pChild, childPath, depth + 1);
        }
    }

    void AnimationEditor::DrawAddPropertyPopup(SR_ANIMATIONS_NS::AnimationClipData& clip) {
        if (!SR_IMMEDIATE_GUI_NS::BeginPopup("##AddProperty")) {
            return;
        }

        if (m_objects.empty()) {
            SR_IMMEDIATE_GUI_NS::Text("Animator has no object.");
            SR_IMMEDIATE_GUI_NS::EndPopup();
            return;
        }

        m_addObject = SR_MIN(m_addObject, static_cast<uint32_t>(m_objects.size() - 1));
        auto&& object = m_objects[m_addObject];

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Object", object.path.empty() ? "<Animator object>" : object.path.c_str())) {
            for (uint32_t i = 0; i < m_objects.size(); ++i) {
                if (SR_IMMEDIATE_GUI_NS::Selectable(m_objects[i].path.empty() ? "<Animator object>" : m_objects[i].path.c_str(), i == m_addObject)) {
                    m_addObject = i;
                    m_addComponent = SR_UTILS_NS::StringAtom();
                    m_addProperties.clear();
                }
            }
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        auto&& pObject = m_objects[m_addObject].pObject;
        static const SR_UTILS_NS::StringAtom transformName = "Transform";

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Component", m_addComponent.empty() ? "Object" : m_addComponent.c_str())) {
            if (SR_IMMEDIATE_GUI_NS::Selectable("Object", m_addComponent.empty())) {
                m_addComponent = SR_UTILS_NS::StringAtom();
                m_addProperties.clear();
            }
            if (dynamic_cast<SR_UTILS_NS::GameObject*>(pObject) && SR_IMMEDIATE_GUI_NS::Selectable("Transform", m_addComponent == transformName)) {
                m_addComponent = transformName;
                m_addProperties.clear();
            }
            for (auto&& pComponent : pObject->GetComponents()) {
                if (!pComponent) {
                    continue;
                }
                const SR_UTILS_NS::StringAtom name = pComponent->GetMeta()->GetFactoryName();
                if (SR_IMMEDIATE_GUI_NS::Selectable(name.c_str(), m_addComponent == name)) {
                    m_addComponent = name;
                    m_addProperties.clear();
                }
            }
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        if (m_addProperties.empty()) {
            if (auto&& pOwner = SR_ANIMATIONS_NS::AnimationPropertyAccess::FindOwner(pObject, std::span<const SR_UTILS_NS::StringAtom>(), m_addComponent)) {
                AnimationTrackModel::CollectAnimatableProperties(*pOwner, m_addProperties);
            }
        }

        if (SR_IMMEDIATE_GUI_NS::BeginChild("##AnimatableProperties", SR_MATH_NS::FVector2(380.f, 280.f) * SR_IMMEDIATE_GUI_NS::GetDpiScale(), SR_IMMEDIATE_GUI_NS::ChildWindowFlags::Borders)) {
            for (auto&& path : m_addProperties) {
                if (!SR_IMMEDIATE_GUI_NS::Selectable(path.c_str())) {
                    continue;
                }

                BeginChange();

                SR_ANIMATIONS_NS::AnimationPropertyCurve curve;
                curve.path = SR_UTILS_NS::StringAtom(m_objects[m_addObject].path);
                curve.component = m_addComponent;
                curve.property = SR_UTILS_NS::StringAtom(path);

                auto&& curves = clip.GetPropertyCurvesMutable();
                curves.emplace_back(curve);

                const AnimationTrackRef track { AnimationTrackType::Property, static_cast<uint32_t>(curves.size() - 1) };
                m_selection.Select(track, SR_ID_INVALID);
                RecordKey(clip, track);
                ApplyEdit(clip, false);

                SR_IMMEDIATE_GUI_NS::CloseCurrentPopup();
                break;
            }

            if (m_addProperties.empty()) {
                SR_IMMEDIATE_GUI_NS::TextColored(AnimationEditorHintColor, "No numeric properties.");
            }
        }
        SR_IMMEDIATE_GUI_NS::EndChild();

        SR_IMMEDIATE_GUI_NS::EndPopup();
    }

    void AnimationEditor::DrawAddBonePopup(SR_ANIMATIONS_NS::AnimationClipData& clip) {
        if (!SR_IMMEDIATE_GUI_NS::BeginPopup("##AddBone")) {
            return;
        }

        auto&& pSkeleton = m_animator ? m_animator->GetSkeleton() : SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Skeleton>();

        if (clip.GetSource() != SR_ANIMATIONS_NS::AnimationClipSource::Authored) {
            SR_IMMEDIATE_GUI_NS::Text("Bone keys are edited in an authored clip: press Make Editable.");
        }
        else if (!pSkeleton) {
            SR_IMMEDIATE_GUI_NS::Text("The Animator has no skeleton.");
        }
        else {
            SR_IMMEDIATE_GUI_NS::InputText("Filter", &m_boneFilter);

            if (SR_IMMEDIATE_GUI_NS::BeginChild("##Bones", SR_MATH_NS::FVector2(320.f, 320.f) * SR_IMMEDIATE_GUI_NS::GetDpiScale(), SR_IMMEDIATE_GUI_NS::ChildWindowFlags::Borders)) {
                auto&& hierarchy = pSkeleton->GetBoneHierarchy();
                auto&& tracks = clip.GetBoneTracksMutable();

                for (uint16_t bone = 1; bone < hierarchy.GetBonesCount(); ++bone) {
                    const SR_UTILS_NS::StringAtom name = hierarchy.GetName(bone);
                    if (!m_boneFilter.empty() && name.ToStringView().find(m_boneFilter.ToStringView()) == SR_UTILS_NS::StringView::npos) {
                        continue;
                    }

                    bool isExists = false;
                    for (auto&& track : tracks) {
                        isExists |= track.bone == name;
                    }
                    if (isExists || !SR_IMMEDIATE_GUI_NS::Selectable(name.c_str())) {
                        continue;
                    }

                    BeginChange();
                    tracks.emplace_back().bone = name;
                    const uint32_t trackIndex = static_cast<uint32_t>(tracks.size() - 1);
                    RecordKey(clip, AnimationTrackRef { AnimationTrackType::BoneTranslation, trackIndex });
                    RecordKey(clip, AnimationTrackRef { AnimationTrackType::BoneRotation, trackIndex });
                    m_selection.Select(AnimationTrackRef { AnimationTrackType::BoneRotation, trackIndex }, m_selection.key);
                    ApplyEdit(clip, true);
                    SR_IMMEDIATE_GUI_NS::CloseCurrentPopup();
                    break;
                }
            }
            SR_IMMEDIATE_GUI_NS::EndChild();
        }

        SR_IMMEDIATE_GUI_NS::EndPopup();
    }

    uint32_t AnimationEditor::FindOrAddKey(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track) {
        const float_t tolerance = GetSnap() > 0.f ? GetSnap() * 0.5f : 0.0001f;

        const uint32_t keysCount = AnimationTrackModel::GetKeyCount(clip, track);
        for (uint32_t key = 0; key < keysCount; ++key) {
            if (SR_ABS(AnimationTrackModel::GetKeyTime(clip, track, key) - m_time) <= tolerance) {
                return key;
            }
        }

        return AnimationTrackModel::AddKey(clip, track, m_time);
    }

    void AnimationEditor::RecordKey(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track) {
        if (!m_animator || !AnimationTrackModel::IsValid(clip, track)) {
            return;
        }

        switch (track.type) {
            case AnimationTrackType::Property: {
                auto&& curve = clip.GetPropertyCurves()[track.index];

                SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> objectPath;
                SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> propertyPath;
                SR_ANIMATIONS_NS::AnimationPropertyAccess::SplitPath(curve.path, '/', objectPath);
                SR_ANIMATIONS_NS::AnimationPropertyAccess::SplitPath(curve.property, '.', propertyPath);

                float_t value = 0.f;
                auto&& pOwner = SR_ANIMATIONS_NS::AnimationPropertyAccess::FindOwner(m_animator->GetSceneObject().Get(), objectPath, curve.component);
                if (!pOwner || !SR_ANIMATIONS_NS::AnimationPropertyAccess::Read(*pOwner, propertyPath, value)) {
                    SR_WARN("AnimationEditor::RecordKey() : failed to read property \"{}\" of the animated object!", curve.property);
                    return;
                }

                BeginChange();
                const uint32_t key = FindOrAddKey(clip, track);
                clip.GetPropertyCurvesMutable()[track.index].curve.keys[key].value = value;
                m_selection.Select(track, key);
                ApplyEdit(clip, false);
                return;
            }
            case AnimationTrackType::Events:
            case AnimationTrackType::SyncMarkers: {
                BeginChange();
                m_selection.Select(track, FindOrAddKey(clip, track));
                ApplyEdit(clip, false);
                return;
            }
            default:
                break;
        }

        auto&& pSkeleton = m_animator->GetSkeleton();
        auto&& pBone = pSkeleton ? pSkeleton->GetBone(clip.GetBoneTracks()[track.index].bone) : nullptr;
        auto&& pBoneObject = pBone ? pBone->GetGameObject() : SR_UTILS_NS::GameObject::Ptr();
        if (!pBoneObject) {
            SR_WARN("AnimationEditor::RecordKey() : bone \"{}\" is not found in the skeleton!", clip.GetBoneTracks()[track.index].bone);
            return;
        }

        auto&& pTransform = pBoneObject->GetTransform();

        BeginChange();
        const uint32_t key = FindOrAddKey(clip, track);
        auto&& boneTrack = clip.GetBoneTracksMutable()[track.index];

        switch (track.type) {
            case AnimationTrackType::BoneTranslation: boneTrack.translation.keys[key].value = pTransform->GetTranslation(); break;
            case AnimationTrackType::BoneRotation: boneTrack.rotation.keys[key].value = pTransform->GetQuaternion(); break;
            case AnimationTrackType::BoneScale: boneTrack.scale.keys[key].value = pTransform->GetScale(); break;
            default: break;
        }

        m_selection.Select(track, key);
        ApplyEdit(clip, true);
    }

    void AnimationEditor::RecordAllBones(SR_ANIMATIONS_NS::AnimationClipData& clip) {
        auto&& pSkeleton = m_animator ? m_animator->GetSkeleton() : SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Skeleton>();
        if (!pSkeleton || clip.GetSource() != SR_ANIMATIONS_NS::AnimationClipSource::Authored) {
            return;
        }

        BeginChange();

        auto&& hierarchy = pSkeleton->GetBoneHierarchy();
        for (uint16_t bone = 1; bone < hierarchy.GetBonesCount(); ++bone) {
            const SR_UTILS_NS::StringAtom name = hierarchy.GetName(bone);
            auto&& pBone = pSkeleton->GetBone(name);
            auto&& pBoneObject = pBone ? pBone->GetGameObject() : SR_UTILS_NS::GameObject::Ptr();
            if (!pBoneObject) {
                continue;
            }

            auto&& tracks = clip.GetBoneTracksMutable();
            uint32_t trackIndex = static_cast<uint32_t>(tracks.size());
            for (uint32_t i = 0; i < tracks.size(); ++i) {
                if (tracks[i].bone == name) {
                    trackIndex = i;
                    break;
                }
            }
            if (trackIndex == tracks.size()) {
                tracks.emplace_back().bone = name;
            }

            auto&& pTransform = pBoneObject->GetTransform();

            const AnimationTrackRef translation { AnimationTrackType::BoneTranslation, trackIndex };
            const uint32_t translationKey = FindOrAddKey(clip, translation);
            clip.GetBoneTracksMutable()[trackIndex].translation.keys[translationKey].value = pTransform->GetTranslation();

            const AnimationTrackRef rotation { AnimationTrackType::BoneRotation, trackIndex };
            const uint32_t rotationKey = FindOrAddKey(clip, rotation);
            clip.GetBoneTracksMutable()[trackIndex].rotation.keys[rotationKey].value = pTransform->GetQuaternion();
        }

        ApplyEdit(clip, true);
    }

    void AnimationEditor::DrawKeyInspector(SR_ANIMATIONS_NS::AnimationClipData& clip) {
        if (!m_selection.hasTrack) {
            SR_IMMEDIATE_GUI_NS::TextWrapped("Click a track or a key. Double click on a track adds a key, right click - key and track menu.");
            return;
        }

        AnimationTrackModel::GetLabel(clip, m_selection.track, m_label);
        SR_IMMEDIATE_GUI_NS::TextWrapped("%s", m_label.c_str());
        SR_IMMEDIATE_GUI_NS::Separator();

        if (!m_selection.HasKey()) {
            SR_IMMEDIATE_GUI_NS::TextColored(AnimationEditorHintColor, "No key selected.");
            return;
        }

        const AnimationTrackRef track = m_selection.track;
        const bool isBone = track.IsBone();

        SR_IMMEDIATE_GUI_NS::PushItemWidth(150.f * SR_IMMEDIATE_GUI_NS::GetDpiScale());

        float_t time = AnimationTrackModel::GetKeyTime(clip, track, m_selection.key);
        if (SR_IMMEDIATE_GUI_NS::DragFloat("Time", &time, 0.01f, 0.f, 10000.f)) {
            BeginChange();
            m_selection.key = AnimationTrackModel::SetKeyTime(clip, track, m_selection.key, SR_MAX(time, 0.f));
            ApplyEdit(clip, isBone);
        }

        if (auto&& pInterpolation = AnimationTrackModel::GetInterpolation(clip, track, m_selection.key)) {
            if (SR_IMMEDIATE_GUI_NS::BeginCombo("Interpolation", SR_UTILS_NS::EnumReflector::ToStringAtom(*pInterpolation).c_str())) {
                for (auto&& interpolation : { SR_ANIMATIONS_NS::AnimationInterpolation::Constant, SR_ANIMATIONS_NS::AnimationInterpolation::Linear,
                    SR_ANIMATIONS_NS::AnimationInterpolation::Cubic, SR_ANIMATIONS_NS::AnimationInterpolation::Auto }
                ) {
                    if (SR_IMMEDIATE_GUI_NS::Selectable(SR_UTILS_NS::EnumReflector::ToStringAtom(interpolation).c_str(), *pInterpolation == interpolation)) {
                        BeginChange();
                        *pInterpolation = interpolation;
                        ApplyEdit(clip, isBone);
                    }
                }
                SR_IMMEDIATE_GUI_NS::EndCombo();
            }
        }

        auto&& editFloat = [this, &clip, isBone](const char* label, float_t& target, float_t speed) {
            float_t value = target;
            if (SR_IMMEDIATE_GUI_NS::DragFloat(label, &value, speed)) {
                BeginChange();
                target = value;
                ApplyEdit(clip, isBone);
            }
        };

        auto&& editText = [this, &clip](const char* label, SR_UTILS_NS::StringAtom& target) {
            m_textBuffer = target.ToStringView();
            if (SR_IMMEDIATE_GUI_NS::InputText(label, &m_textBuffer)) {
                BeginChange();
                target = SR_UTILS_NS::StringAtom(m_textBuffer);
                ApplyEdit(clip, false);
            }
        };

        switch (track.type) {
            case AnimationTrackType::Property: {
                auto&& key = clip.GetPropertyCurvesMutable()[track.index].curve.keys[m_selection.key];
                editFloat("Value", key.value, 0.01f);
                if (key.interpolation == SR_ANIMATIONS_NS::AnimationInterpolation::Cubic) {
                    editFloat("In tangent", key.inTangent, 0.01f);
                    editFloat("Out tangent", key.outTangent, 0.01f);
                }
                break;
            }
            case AnimationTrackType::BoneTranslation:
            case AnimationTrackType::BoneScale: {
                auto&& boneTrack = clip.GetBoneTracksMutable()[track.index];
                auto&& key = track.type == AnimationTrackType::BoneTranslation ? boneTrack.translation.keys[m_selection.key] : boneTrack.scale.keys[m_selection.key];
                float_t values[3] = { key.value.x, key.value.y, key.value.z };
                if (SR_IMMEDIATE_GUI_NS::DragFloat3("Value", values, 0.005f)) {
                    BeginChange();
                    key.value = SR_MATH_NS::FVector3(values[0], values[1], values[2]);
                    ApplyEdit(clip, true);
                }
                break;
            }
            case AnimationTrackType::BoneRotation: {
                auto&& key = clip.GetBoneTracksMutable()[track.index].rotation.keys[m_selection.key];
                const SR_MATH_NS::FVector3 euler = key.value.EulerAngle();
                float_t values[3] = { euler.x, euler.y, euler.z };
                if (SR_IMMEDIATE_GUI_NS::DragFloat3("Euler", values, 0.5f)) {
                    BeginChange();
                    key.value = SR_MATH_NS::FVector3(values[0], values[1], values[2]).Radians().ToQuat();
                    ApplyEdit(clip, true);
                }
                break;
            }
            case AnimationTrackType::Events: {
                auto&& event = clip.GetEventsMutable()[m_selection.key];
                editText("Name", event.name);
                editText("Payload", event.payload);
                float_t minWeight = event.minWeight;
                if (SR_IMMEDIATE_GUI_NS::DragFloat("Min weight", &minWeight, 0.01f, 0.f, 1.f)) {
                    BeginChange();
                    event.minWeight = SR_CLAMP(minWeight, 0.f, 1.f);
                    ApplyEdit(clip, false);
                }
                break;
            }
            case AnimationTrackType::SyncMarkers: {
                editText("Name", clip.GetSyncMarkersMutable()[m_selection.key].name);
                break;
            }
        }

        SR_IMMEDIATE_GUI_NS::PopItemWidth();
    }

    void AnimationEditor::BeginChange() {
        if (m_serializer) {
            return;
        }

        auto&& pClip = GetClip();
        if (!pClip) {
            return;
        }

        m_serializer = SR_CORE_NS::Commands::CreateSerializer();
        SR_UTILS_NS::Serialization::Save(*m_serializer, *pClip, SR_UTILS_NS::COMMAND_DATA_ID);
    }

    void AnimationEditor::CommitChange() {
        /// перетаскивание и ввод текста дают одну команду undo на всё изменение
        if (!m_serializer || SR_IMMEDIATE_GUI_NS::IsAnyItemActive()) {
            return;
        }

        auto&& pClip = GetClip();
        if (!pClip) {
            m_serializer.reset();
            return;
        }

        auto&& pEngine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
        auto&& pRoot = SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationClipData>(pClip).DynamicCast<SR_UTILS_NS::SRClass>();
        auto&& pCommand = new SR_CORE_NS::Commands::SerializableChange(pEngine, pRoot, std::move(m_serializer));
        pEngine->GetCmdManager()->Store(pCommand);
    }

    void AnimationEditor::ApplyEdit(SR_ANIMATIONS_NS::AnimationClipData& clip, bool isBoneTracks) {
        clip.MarkEdited(isBoneTracks);
        m_isPreviewDirty = true;
    }

    void AnimationEditor::UpdatePreview() {
        if (!CanPreview()) {
            StopPreview();
            return;
        }

        auto&& pSlot = GetClipSlot();
        if (!pSlot) {
            StopPreview();
            return;
        }

        if (!m_isPreviewDirty) {
            return;
        }

        if (m_animator->PreviewClip(*pSlot, m_time)) {
            m_isPreviewDirty = false;
        }
    }

    void AnimationEditor::StopPreview() {
        if (m_animator && m_animator->IsPreviewing()) {
            m_animator->StopPreview();
        }
        m_isPreviewDirty = true;
    }
}
