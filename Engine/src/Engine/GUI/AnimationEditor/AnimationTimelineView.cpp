//
// Created by Monika on 12.12.2026.
//

#include <Engine/GUI/AnimationEditor/AnimationTimelineView.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Utils/Common/StringFormat.h>

namespace SR_CORE_GUI_NS {
    static constexpr float_t AnimationTimelineRowHeight = 20.f;
    static constexpr float_t AnimationTimelineRulerHeight = 22.f;
    static constexpr float_t AnimationTimelineKeySize = 5.f;
    static constexpr float_t AnimationTimelineKeyPickRadius = 7.f;

    static uint32_t AnimationTimelineColor(float_t r, float_t g, float_t b, float_t a) {
        return SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(r, g, b, a));
    }

    float_t AnimationTimeAxis::ToX(float_t time) const noexcept {
        const float_t span = SR_MAX(end - start, 0.0001f);
        return left + (time - start) / span * (right - left);
    }

    float_t AnimationTimeAxis::ToTime(float_t x) const noexcept {
        const float_t width = SR_MAX(right - left, 1.f);
        return start + (x - left) / width * (end - start);
    }

    void AnimationEditorSelection::Select(const AnimationTrackRef& selectedTrack, uint32_t selectedKey) noexcept {
        track = selectedTrack;
        key = selectedKey;
        hasTrack = true;
    }

    void AnimationEditorSelection::Clear() noexcept {
        hasTrack = false;
        key = SR_ID_INVALID;
    }

    float_t AnimationTimelineView::GetLabelWidth() noexcept {
        return 280.f * SR_IMMEDIATE_GUI_NS::GetDpiScale();
    }

    float_t AnimationTimelineView::Snap(float_t time, float_t snap) noexcept {
        if (snap <= 0.f) {
            return SR_MAX(time, 0.f);
        }
        return SR_MAX(std::round(time / snap) * snap, 0.f);
    }

    AnimationEditResult AnimationTimelineView::Draw(SR_ANIMATIONS_NS::AnimationClipData& clip, const SR_UTILS_NS::Vector<AnimationTrackRef>& tracks, AnimationTimeAxis& axis,
        AnimationEditorSelection& selection, float_t& time, float_t snap, const SR_MATH_NS::FVector2& size, const ChangeCallback& onBeforeChange
    ) {
        AnimationEditResult result;

        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();
        const float_t rowHeight = AnimationTimelineRowHeight * dpiScale;
        const float_t rulerHeight = AnimationTimelineRulerHeight * dpiScale;
        const float_t keyBaseSize = AnimationTimelineKeySize * dpiScale;

        SR_IMMEDIATE_GUI_NS::PushID("AnimationTimeline");

        const SR_MATH_NS::FVector2 origin = SR_IMMEDIATE_GUI_NS::GetCursorScreenPos();
        const float_t scrollbarWidth = SR_IMMEDIATE_GUI_NS::GetScrollbarSize();

        axis.left = origin.x + GetLabelWidth();
        axis.right = SR_MAX(origin.x + size.x - scrollbarWidth - 4.f * dpiScale, axis.left + 1.f);

        const SR_MATH_NS::FVector2 mouse = SR_IMMEDIATE_GUI_NS::GetMousePos();

        const SR_MATH_NS::FVector2 rulerMin(axis.left, origin.y);
        const SR_MATH_NS::FVector2 rulerMax(axis.right, origin.y + rulerHeight);
        SR_IMMEDIATE_GUI_NS::SetCursorScreenPos(rulerMin);
        SR_IMMEDIATE_GUI_NS::InvisibleButton("##Ruler", SR_MATH_NS::FVector2(rulerMax.x - rulerMin.x, rulerHeight));
        if (SR_IMMEDIATE_GUI_NS::IsItemClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Left)) {
            m_isScrubbing = true;
        }

        if (m_isScrubbing) {
            if (SR_IMMEDIATE_GUI_NS::IsMouseDown(SR_IMMEDIATE_GUI_NS::MouseButton::Left)) {
                time = Snap(axis.ToTime(mouse.x), snap);
                result.isTimeChanged = true;
            }
            else {
                m_isScrubbing = false;
            }
        }

        DrawRuler(SR_IMMEDIATE_GUI_NS::GetWindowDrawList(), axis, rulerMin, rulerMax, time);

        SR_IMMEDIATE_GUI_NS::SetCursorScreenPos(SR_MATH_NS::FVector2(origin.x, origin.y + rulerHeight));
        const SR_MATH_NS::FVector2 rowsSize(size.x, SR_MAX(size.y - rulerHeight, rowHeight));

        if (SR_IMMEDIATE_GUI_NS::BeginChild("##Tracks", rowsSize, SR_IMMEDIATE_GUI_NS::ChildWindowFlags::None)) {
            auto&& pDrawList = SR_IMMEDIATE_GUI_NS::GetWindowDrawList();
            const SR_MATH_NS::FVector2 rowsOrigin = SR_IMMEDIATE_GUI_NS::GetCursorScreenPos();
            const auto tracksCount = static_cast<uint32_t>(tracks.size());
            const float_t contentHeight = SR_MAX(static_cast<float_t>(tracksCount) * rowHeight, rowHeight);

            SR_IMMEDIATE_GUI_NS::InvisibleButton("##TrackArea", SR_MATH_NS::FVector2(SR_MAX(size.x - scrollbarWidth, 1.f), contentHeight));
            const bool isHovered = SR_IMMEDIATE_GUI_NS::IsItemHovered();

            uint32_t hoveredRow = SR_ID_INVALID;
            uint32_t hoveredKey = SR_ID_INVALID;
            if (isHovered) {
                const auto row = static_cast<int32_t>((mouse.y - rowsOrigin.y) / rowHeight);
                if (row >= 0 && static_cast<uint32_t>(row) < tracksCount) {
                    hoveredRow = static_cast<uint32_t>(row);
                    if (mouse.x >= axis.left) {
                        hoveredKey = FindKey(clip, tracks[hoveredRow], axis, mouse.x);
                    }
                }
            }

            if (SR_IMMEDIATE_GUI_NS::IsItemClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Left) && hoveredRow != SR_ID_INVALID) {
                selection.Select(tracks[hoveredRow], hoveredKey);
                if (hoveredKey != SR_ID_INVALID) {
                    m_isDraggingKey = true;
                    m_dragOffset = AnimationTrackModel::GetKeyTime(clip, tracks[hoveredRow], hoveredKey) - axis.ToTime(mouse.x);
                }
                else if (mouse.x >= axis.left) {
                    time = Snap(axis.ToTime(mouse.x), snap);
                    result.isTimeChanged = true;
                }
            }

            if (isHovered && hoveredRow != SR_ID_INVALID && hoveredKey == SR_ID_INVALID && mouse.x >= axis.left &&
                SR_IMMEDIATE_GUI_NS::IsMouseDoubleClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Left)
            ) {
                auto&& track = tracks[hoveredRow];
                onBeforeChange();
                selection.Select(track, AnimationTrackModel::AddKey(clip, track, Snap(axis.ToTime(mouse.x), snap)));
                result.isChanged = true;
                result.isBoneTracksChanged |= track.IsBone();
            }

            if (SR_IMMEDIATE_GUI_NS::IsItemClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Right) && hoveredRow != SR_ID_INVALID) {
                selection.Select(tracks[hoveredRow], hoveredKey);
                SR_IMMEDIATE_GUI_NS::OpenPopup(hoveredKey != SR_ID_INVALID ? "##KeyMenu" : "##TrackMenu");
            }

            if (m_isDraggingKey) {
                if (SR_IMMEDIATE_GUI_NS::IsMouseDown(SR_IMMEDIATE_GUI_NS::MouseButton::Left) && selection.HasKey()) {
                    const float_t keyTime = Snap(axis.ToTime(mouse.x) + m_dragOffset, snap);
                    if (!SR_EQUALS(keyTime, AnimationTrackModel::GetKeyTime(clip, selection.track, selection.key))) {
                        onBeforeChange();
                        selection.key = AnimationTrackModel::SetKeyTime(clip, selection.track, selection.key, keyTime);
                        result.isChanged = true;
                        result.isBoneTracksChanged |= selection.track.IsBone();
                    }
                }
                else {
                    m_isDraggingKey = false;
                }
            }

            for (uint32_t row = 0; row < tracksCount; ++row) {
                auto&& track = tracks[row];
                const float_t top = rowsOrigin.y + static_cast<float_t>(row) * rowHeight;
                const float_t bottom = top + rowHeight;
                const bool isSelectedTrack = selection.hasTrack && selection.track == track;

                const uint32_t rowColor = isSelectedTrack ? AnimationTimelineColor(0.25f, 0.35f, 0.55f, 0.6f) :
                    (row % 2 == 0 ? AnimationTimelineColor(1.f, 1.f, 1.f, 0.03f) : AnimationTimelineColor(0.f, 0.f, 0.f, 0.f));
                SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, SR_MATH_NS::FVector2(origin.x, top), SR_MATH_NS::FVector2(axis.right, bottom), rowColor);

                AnimationTrackModel::GetLabel(clip, track, m_label);
                SR_IMMEDIATE_GUI_NS::AddText(pDrawList, SR_MATH_NS::FVector2(origin.x + 6.f * dpiScale, top + 3.f * dpiScale), AnimationTimelineColor(0.85f, 0.85f, 0.88f, 1.f), m_label.c_str());

                /// фон шкалы закрывает длинную подпись
                SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, SR_MATH_NS::FVector2(axis.left, top), SR_MATH_NS::FVector2(axis.right, bottom),
                    isSelectedTrack ? AnimationTimelineColor(0.16f, 0.2f, 0.28f, 1.f) : AnimationTimelineColor(0.13f, 0.13f, 0.15f, 1.f));
                SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, SR_MATH_NS::FVector2(origin.x, bottom), SR_MATH_NS::FVector2(axis.right, bottom), AnimationTimelineColor(1.f, 1.f, 1.f, 0.05f));

                uint32_t keyColor = AnimationTimelineColor(0.8f, 0.8f, 0.82f, 1.f);
                switch (track.type) {
                    case AnimationTrackType::Events: keyColor = AnimationTimelineColor(0.95f, 0.65f, 0.25f, 1.f); break;
                    case AnimationTrackType::SyncMarkers: keyColor = AnimationTimelineColor(0.45f, 0.85f, 0.55f, 1.f); break;
                    case AnimationTrackType::Property: keyColor = AnimationTimelineColor(0.55f, 0.75f, 1.f, 1.f); break;
                    default: break;
                }

                const uint32_t keysCount = AnimationTrackModel::GetKeyCount(clip, track);
                const float_t centerY = (top + bottom) * 0.5f;
                for (uint32_t key = 0; key < keysCount; ++key) {
                    const float_t x = axis.ToX(AnimationTrackModel::GetKeyTime(clip, track, key));
                    if (x < axis.left - keyBaseSize || x > axis.right + keyBaseSize) {
                        continue;
                    }

                    const bool isSelected = isSelectedTrack && selection.key == key;
                    const bool isKeyHovered = hoveredRow == row && hoveredKey == key;
                    const float_t keySize = isSelected || isKeyHovered ? keyBaseSize + 1.5f * dpiScale : keyBaseSize;
                    const uint32_t color = isSelected ? AnimationTimelineColor(1.f, 0.9f, 0.3f, 1.f) : (isKeyHovered ? AnimationTimelineColor(1.f, 1.f, 1.f, 1.f) : keyColor);

                    SR_IMMEDIATE_GUI_NS::DrawListAddTriangleFilled(pDrawList, SR_MATH_NS::FVector2(x, centerY - keySize), SR_MATH_NS::FVector2(x - keySize, centerY), SR_MATH_NS::FVector2(x + keySize, centerY), color);
                    SR_IMMEDIATE_GUI_NS::DrawListAddTriangleFilled(pDrawList, SR_MATH_NS::FVector2(x - keySize, centerY), SR_MATH_NS::FVector2(x, centerY + keySize), SR_MATH_NS::FVector2(x + keySize, centerY), color);
                }
            }

            const float_t timeX = axis.ToX(time);
            if (timeX >= axis.left && timeX <= axis.right) {
                SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, SR_MATH_NS::FVector2(timeX, rowsOrigin.y), SR_MATH_NS::FVector2(timeX, rowsOrigin.y + contentHeight),
                    AnimationTimelineColor(1.f, 0.35f, 0.3f, 0.9f), 1.5f);
            }

            auto&& keyMenuResult = DrawKeyMenu(clip, selection, onBeforeChange);
            auto&& trackMenuResult = DrawTrackMenu(clip, selection, onBeforeChange);
            result.isChanged |= keyMenuResult.isChanged || trackMenuResult.isChanged;
            result.isBoneTracksChanged |= keyMenuResult.isBoneTracksChanged || trackMenuResult.isBoneTracksChanged;
        }
        SR_IMMEDIATE_GUI_NS::EndChild();

        SR_IMMEDIATE_GUI_NS::PopID();

        return result;
    }

    void AnimationTimelineView::DrawRuler(void* pDrawList, const AnimationTimeAxis& axis, const SR_MATH_NS::FVector2& min, const SR_MATH_NS::FVector2& max, float_t time) {
        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();

        SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, min, max, AnimationTimelineColor(0.1f, 0.1f, 0.12f, 1.f));

        static constexpr std::array<float_t, 11> steps = { 0.01f, 0.02f, 0.05f, 0.1f, 0.2f, 0.5f, 1.f, 2.f, 5.f, 10.f, 30.f };
        const float_t pixelsPerSecond = (axis.right - axis.left) / SR_MAX(axis.end - axis.start, 0.0001f);

        float_t step = steps.back();
        for (const float_t candidate : steps) {
            if (candidate * pixelsPerSecond >= 70.f * dpiScale) {
                step = candidate;
                break;
            }
        }

        const float_t firstTick = std::ceil(axis.start / step) * step;
        for (float_t tick = firstTick; tick <= axis.end + step * 0.001f; tick += step) {
            const float_t x = axis.ToX(tick);
            SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, SR_MATH_NS::FVector2(x, max.y - 8.f * dpiScale), SR_MATH_NS::FVector2(x, max.y), AnimationTimelineColor(1.f, 1.f, 1.f, 0.4f));

            m_label.clear();
            SR_UTILS_NS::FormatTo(m_label, step < 0.1f ? "{:.2f}" : "{:.1f}", tick);
            SR_IMMEDIATE_GUI_NS::AddText(pDrawList, SR_MATH_NS::FVector2(x + 3.f * dpiScale, min.y + 2.f * dpiScale), AnimationTimelineColor(1.f, 1.f, 1.f, 0.55f), m_label.c_str());
        }

        const float_t timeX = axis.ToX(time);
        if (timeX >= axis.left && timeX <= axis.right) {
            SR_IMMEDIATE_GUI_NS::DrawListAddTriangleFilled(pDrawList, SR_MATH_NS::FVector2(timeX - 6.f * dpiScale, min.y), SR_MATH_NS::FVector2(timeX + 6.f * dpiScale, min.y),
                SR_MATH_NS::FVector2(timeX, min.y + 9.f * dpiScale), AnimationTimelineColor(1.f, 0.35f, 0.3f, 1.f));
            SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, SR_MATH_NS::FVector2(timeX, min.y), SR_MATH_NS::FVector2(timeX, max.y), AnimationTimelineColor(1.f, 0.35f, 0.3f, 1.f), 1.5f);
        }
    }

    uint32_t AnimationTimelineView::FindKey(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, const AnimationTimeAxis& axis, float_t mouseX) const {
        uint32_t nearest = SR_ID_INVALID;
        float_t nearestDistance = AnimationTimelineKeyPickRadius * SR_IMMEDIATE_GUI_NS::GetDpiScale();

        const uint32_t keysCount = AnimationTrackModel::GetKeyCount(clip, track);
        for (uint32_t key = 0; key < keysCount; ++key) {
            const float_t distance = SR_ABS(axis.ToX(AnimationTrackModel::GetKeyTime(clip, track, key)) - mouseX);
            if (distance <= nearestDistance) {
                nearestDistance = distance;
                nearest = key;
            }
        }

        return nearest;
    }

    AnimationEditResult AnimationTimelineView::DrawKeyMenu(SR_ANIMATIONS_NS::AnimationClipData& clip, AnimationEditorSelection& selection, const ChangeCallback& onBeforeChange) {
        AnimationEditResult result;

        if (!SR_IMMEDIATE_GUI_NS::BeginPopup("##KeyMenu")) {
            return result;
        }

        if (selection.HasKey()) {
            if (SR_IMMEDIATE_GUI_NS::MenuItem("Delete key")) {
                onBeforeChange();
                AnimationTrackModel::RemoveKey(clip, selection.track, selection.key);
                result.isChanged = true;
                result.isBoneTracksChanged = selection.track.IsBone();
                selection.key = SR_ID_INVALID;
            }
        }

        if (selection.HasKey()) {
            if (auto&& pInterpolation = AnimationTrackModel::GetInterpolation(clip, selection.track, selection.key)) {
                SR_IMMEDIATE_GUI_NS::Separator();
                for (auto&& interpolation : { SR_ANIMATIONS_NS::AnimationInterpolation::Constant, SR_ANIMATIONS_NS::AnimationInterpolation::Linear,
                    SR_ANIMATIONS_NS::AnimationInterpolation::Cubic, SR_ANIMATIONS_NS::AnimationInterpolation::Auto }
                ) {
                    const SR_UTILS_NS::StringAtom name = SR_UTILS_NS::EnumReflector::ToStringAtom(interpolation);
                    if (SR_IMMEDIATE_GUI_NS::MenuItem(name.c_str(), nullptr, *pInterpolation == interpolation)) {
                        onBeforeChange();
                        *pInterpolation = interpolation;
                        result.isChanged = true;
                        result.isBoneTracksChanged = selection.track.IsBone();
                    }
                }
            }
        }

        SR_IMMEDIATE_GUI_NS::EndPopup();

        return result;
    }

    AnimationEditResult AnimationTimelineView::DrawTrackMenu(SR_ANIMATIONS_NS::AnimationClipData& clip, AnimationEditorSelection& selection, const ChangeCallback& onBeforeChange) {
        AnimationEditResult result;

        if (!SR_IMMEDIATE_GUI_NS::BeginPopup("##TrackMenu")) {
            return result;
        }

        if (selection.hasTrack) {
            const bool isList = selection.track.type == AnimationTrackType::Events || selection.track.type == AnimationTrackType::SyncMarkers;
            if (SR_IMMEDIATE_GUI_NS::MenuItem(isList ? "Remove all keys" : "Remove track")) {
                onBeforeChange();
                AnimationTrackModel::RemoveTrack(clip, selection.track);
                result.isChanged = true;
                result.isBoneTracksChanged = selection.track.IsBone();
                selection.Clear();
            }
        }

        SR_IMMEDIATE_GUI_NS::EndPopup();

        return result;
    }
}
