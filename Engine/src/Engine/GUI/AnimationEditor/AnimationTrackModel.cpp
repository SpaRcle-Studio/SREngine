//
// Created by Monika on 12.12.2026.
//

#include <Engine/GUI/AnimationEditor/AnimationTrackModel.h>

#include <Utils/Reflection/Property.h>
#include <Utils/Reflection/Value.h>

namespace SR_CORE_GUI_NS {
    namespace AnimationTrackModelHelpers {
        template<typename Key> uint32_t MoveKey(SR_UTILS_NS::Vector<Key>& keys, uint32_t index, float_t time) {
            if (index >= keys.size()) {
                return index;
            }

            keys[index].time = time;

            while (index > 0 && keys[index - 1].time > keys[index].time) {
                std::swap(keys[index - 1], keys[index]);
                --index;
            }

            while (index + 1 < keys.size() && keys[index + 1].time < keys[index].time) {
                std::swap(keys[index + 1], keys[index]);
                ++index;
            }

            return index;
        }

        template<typename Key> uint32_t InsertKey(SR_UTILS_NS::Vector<Key>& keys, const Key& key) {
            uint32_t index = static_cast<uint32_t>(keys.size());
            while (index > 0 && keys[index - 1].time > key.time) {
                --index;
            }
            keys.insert(keys.begin() + index, key);
            return index;
        }

        template<typename Key> void RemoveKey(SR_UTILS_NS::Vector<Key>& keys, uint32_t index) {
            if (index < keys.size()) {
                keys.erase(keys.begin() + index);
            }
        }

        /// Отрезок ключей вокруг time: from и to - соседние ключи, t - доля между ними
        template<typename Key> bool FindSegment(const SR_UTILS_NS::Vector<Key>& keys, float_t time, uint32_t& from, uint32_t& to, float_t& t) {
            if (keys.empty()) {
                return false;
            }

            from = 0;
            to = 0;
            t = 0.f;

            if (time <= keys.front().time) {
                return true;
            }

            if (time >= keys.back().time) {
                from = to = static_cast<uint32_t>(keys.size() - 1);
                return true;
            }

            for (uint32_t i = 0; i + 1 < keys.size(); ++i) {
                if (time >= keys[i].time && time < keys[i + 1].time) {
                    from = i;
                    to = i + 1;
                    const float_t span = keys[to].time - keys[from].time;
                    t = span > 0.f ? (time - keys[from].time) / span : 0.f;
                    return true;
                }
            }

            return true;
        }

        SR_MATH_NS::FVector3 VectorValueAt(const SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationVectorKey>& keys, float_t time, const SR_MATH_NS::FVector3& fallback) {
            uint32_t from = 0;
            uint32_t to = 0;
            float_t t = 0.f;
            if (!FindSegment(keys, time, from, to, t)) {
                return fallback;
            }
            return keys[from].value.Lerp(keys[to].value, t);
        }

        SR_MATH_NS::Quaternion RotationValueAt(const SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationRotationKey>& keys, float_t time, const SR_MATH_NS::Quaternion& fallback) {
            uint32_t from = 0;
            uint32_t to = 0;
            float_t t = 0.f;
            if (!FindSegment(keys, time, from, to, t)) {
                return fallback;
            }
            return keys[from].value.Nlerp(keys[to].value, t);
        }
    }

    bool AnimationTrackRef::IsBone() const noexcept {
        return type == AnimationTrackType::BoneTranslation || type == AnimationTrackType::BoneRotation || type == AnimationTrackType::BoneScale;
    }

    void AnimationTrackModel::CollectTracks(const SR_ANIMATIONS_NS::AnimationClipData& clip, SR_UTILS_NS::Vector<AnimationTrackRef>& tracks) {
        tracks.clear();

        tracks.emplace_back(AnimationTrackRef { AnimationTrackType::Events, 0 });
        tracks.emplace_back(AnimationTrackRef { AnimationTrackType::SyncMarkers, 0 });

        for (uint32_t i = 0; i < clip.GetPropertyCurves().size(); ++i) {
            tracks.emplace_back(AnimationTrackRef { AnimationTrackType::Property, i });
        }

        if (clip.GetSource() != SR_ANIMATIONS_NS::AnimationClipSource::Authored) {
            return;
        }

        for (uint32_t i = 0; i < clip.GetBoneTracks().size(); ++i) {
            tracks.emplace_back(AnimationTrackRef { AnimationTrackType::BoneTranslation, i });
            tracks.emplace_back(AnimationTrackRef { AnimationTrackType::BoneRotation, i });
            tracks.emplace_back(AnimationTrackRef { AnimationTrackType::BoneScale, i });
        }
    }

    bool AnimationTrackModel::IsValid(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track) {
        switch (track.type) {
            case AnimationTrackType::Property:
                return track.index < clip.GetPropertyCurves().size();
            case AnimationTrackType::BoneTranslation:
            case AnimationTrackType::BoneRotation:
            case AnimationTrackType::BoneScale:
                return track.index < clip.GetBoneTracks().size();
            default:
                return true;
        }
    }

    void AnimationTrackModel::GetLabel(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, SR_UTILS_NS::String& label) {
        label.clear();

        if (!IsValid(clip, track)) {
            return;
        }

        switch (track.type) {
            case AnimationTrackType::Events:
                label = "Events";
                return;
            case AnimationTrackType::SyncMarkers:
                label = "Sync Markers";
                return;
            case AnimationTrackType::Property: {
                auto&& curve = clip.GetPropertyCurves()[track.index];
                if (!curve.path.empty()) {
                    label += curve.path.ToStringView();
                    label += " / ";
                }
                label += curve.component.empty() ? SR_UTILS_NS::StringView("Object") : curve.component.ToStringView();
                label += " . ";
                label += curve.property.ToStringView();
                return;
            }
            default:
                break;
        }

        label += clip.GetBoneTracks()[track.index].bone.ToStringView();
        switch (track.type) {
            case AnimationTrackType::BoneTranslation: label += " : Position"; break;
            case AnimationTrackType::BoneRotation: label += " : Rotation"; break;
            case AnimationTrackType::BoneScale: label += " : Scale"; break;
            default: break;
        }
    }

    uint32_t AnimationTrackModel::GetKeyCount(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track) {
        if (!IsValid(clip, track)) {
            return 0;
        }

        switch (track.type) {
            case AnimationTrackType::Property: return static_cast<uint32_t>(clip.GetPropertyCurves()[track.index].curve.keys.size());
            case AnimationTrackType::BoneTranslation: return static_cast<uint32_t>(clip.GetBoneTracks()[track.index].translation.keys.size());
            case AnimationTrackType::BoneRotation: return static_cast<uint32_t>(clip.GetBoneTracks()[track.index].rotation.keys.size());
            case AnimationTrackType::BoneScale: return static_cast<uint32_t>(clip.GetBoneTracks()[track.index].scale.keys.size());
            case AnimationTrackType::Events: return static_cast<uint32_t>(clip.GetEvents().size());
            case AnimationTrackType::SyncMarkers: return static_cast<uint32_t>(clip.GetSyncMarkers().size());
        }

        return 0;
    }

    float_t AnimationTrackModel::GetKeyTime(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, uint32_t key) {
        if (key >= GetKeyCount(clip, track)) {
            return 0.f;
        }

        switch (track.type) {
            case AnimationTrackType::Property: return clip.GetPropertyCurves()[track.index].curve.keys[key].time;
            case AnimationTrackType::BoneTranslation: return clip.GetBoneTracks()[track.index].translation.keys[key].time;
            case AnimationTrackType::BoneRotation: return clip.GetBoneTracks()[track.index].rotation.keys[key].time;
            case AnimationTrackType::BoneScale: return clip.GetBoneTracks()[track.index].scale.keys[key].time;
            case AnimationTrackType::Events: return clip.GetEvents()[key].time;
            case AnimationTrackType::SyncMarkers: return clip.GetSyncMarkers()[key].time;
        }

        return 0.f;
    }

    uint32_t AnimationTrackModel::SetKeyTime(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, uint32_t key, float_t time) {
        if (key >= GetKeyCount(clip, track)) {
            return key;
        }

        switch (track.type) {
            case AnimationTrackType::Property: return AnimationTrackModelHelpers::MoveKey(clip.GetPropertyCurvesMutable()[track.index].curve.keys, key, time);
            case AnimationTrackType::BoneTranslation: return AnimationTrackModelHelpers::MoveKey(clip.GetBoneTracksMutable()[track.index].translation.keys, key, time);
            case AnimationTrackType::BoneRotation: return AnimationTrackModelHelpers::MoveKey(clip.GetBoneTracksMutable()[track.index].rotation.keys, key, time);
            case AnimationTrackType::BoneScale: return AnimationTrackModelHelpers::MoveKey(clip.GetBoneTracksMutable()[track.index].scale.keys, key, time);
            case AnimationTrackType::Events: return AnimationTrackModelHelpers::MoveKey(clip.GetEventsMutable(), key, time);
            case AnimationTrackType::SyncMarkers: return AnimationTrackModelHelpers::MoveKey(clip.GetSyncMarkersMutable(), key, time);
        }

        return key;
    }

    void AnimationTrackModel::RemoveKey(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, uint32_t key) {
        if (!IsValid(clip, track)) {
            return;
        }

        switch (track.type) {
            case AnimationTrackType::Property: AnimationTrackModelHelpers::RemoveKey(clip.GetPropertyCurvesMutable()[track.index].curve.keys, key); break;
            case AnimationTrackType::BoneTranslation: AnimationTrackModelHelpers::RemoveKey(clip.GetBoneTracksMutable()[track.index].translation.keys, key); break;
            case AnimationTrackType::BoneRotation: AnimationTrackModelHelpers::RemoveKey(clip.GetBoneTracksMutable()[track.index].rotation.keys, key); break;
            case AnimationTrackType::BoneScale: AnimationTrackModelHelpers::RemoveKey(clip.GetBoneTracksMutable()[track.index].scale.keys, key); break;
            case AnimationTrackType::Events: AnimationTrackModelHelpers::RemoveKey(clip.GetEventsMutable(), key); break;
            case AnimationTrackType::SyncMarkers: AnimationTrackModelHelpers::RemoveKey(clip.GetSyncMarkersMutable(), key); break;
        }
    }

    uint32_t AnimationTrackModel::AddKey(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, float_t time) {
        if (!IsValid(clip, track)) {
            return SR_ID_INVALID;
        }

        switch (track.type) {
            case AnimationTrackType::Property: {
                auto&& curve = clip.GetPropertyCurvesMutable()[track.index].curve;
                const float_t value = curve.keys.empty() ? 0.f : curve.Evaluate(time);
                return AnimationTrackModelHelpers::InsertKey(curve.keys, SR_ANIMATIONS_NS::AnimationCurveKey(time, value, SR_ANIMATIONS_NS::AnimationInterpolation::Auto));
            }
            case AnimationTrackType::BoneTranslation: {
                auto&& boneTrack = clip.GetBoneTracksMutable()[track.index];
                auto&& keys = boneTrack.translation.keys;
                const SR_MATH_NS::FVector3 value = AnimationTrackModelHelpers::VectorValueAt(keys, time, boneTrack.restTranslation.value_or(SR_MATH_NS::FVector3::Zero()));
                return AnimationTrackModelHelpers::InsertKey(keys, SR_ANIMATIONS_NS::AnimationVectorKey(time, value, SR_ANIMATIONS_NS::AnimationInterpolation::Linear));
            }
            case AnimationTrackType::BoneRotation: {
                auto&& boneTrack = clip.GetBoneTracksMutable()[track.index];
                auto&& keys = boneTrack.rotation.keys;
                const SR_MATH_NS::Quaternion value = AnimationTrackModelHelpers::RotationValueAt(keys, time, boneTrack.restRotation.value_or(SR_MATH_NS::Quaternion::Identity()));
                return AnimationTrackModelHelpers::InsertKey(keys, SR_ANIMATIONS_NS::AnimationRotationKey(time, value, SR_ANIMATIONS_NS::AnimationInterpolation::Linear));
            }
            case AnimationTrackType::BoneScale: {
                auto&& keys = clip.GetBoneTracksMutable()[track.index].scale.keys;
                const SR_MATH_NS::FVector3 value = AnimationTrackModelHelpers::VectorValueAt(keys, time, SR_MATH_NS::FVector3::One());
                return AnimationTrackModelHelpers::InsertKey(keys, SR_ANIMATIONS_NS::AnimationVectorKey(time, value, SR_ANIMATIONS_NS::AnimationInterpolation::Linear));
            }
            case AnimationTrackType::Events: {
                SR_ANIMATIONS_NS::AnimationClipEvent event;
                event.time = time;
                event.name = "Event";
                return AnimationTrackModelHelpers::InsertKey(clip.GetEventsMutable(), event);
            }
            case AnimationTrackType::SyncMarkers: {
                SR_ANIMATIONS_NS::AnimationSyncMarker marker;
                marker.time = time;
                marker.name = "Left";
                return AnimationTrackModelHelpers::InsertKey(clip.GetSyncMarkersMutable(), marker);
            }
        }

        return SR_ID_INVALID;
    }

    SR_ANIMATIONS_NS::AnimationInterpolation* AnimationTrackModel::GetInterpolation(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, uint32_t key) {
        if (key >= GetKeyCount(clip, track)) {
            return nullptr;
        }

        switch (track.type) {
            case AnimationTrackType::Property: return &clip.GetPropertyCurvesMutable()[track.index].curve.keys[key].interpolation;
            case AnimationTrackType::BoneTranslation: return &clip.GetBoneTracksMutable()[track.index].translation.keys[key].interpolation;
            case AnimationTrackType::BoneRotation: return &clip.GetBoneTracksMutable()[track.index].rotation.keys[key].interpolation;
            case AnimationTrackType::BoneScale: return &clip.GetBoneTracksMutable()[track.index].scale.keys[key].interpolation;
            default: return nullptr;
        }
    }

    void AnimationTrackModel::RemoveTrack(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track) {
        if (!IsValid(clip, track)) {
            return;
        }

        switch (track.type) {
            case AnimationTrackType::Property: {
                auto&& curves = clip.GetPropertyCurvesMutable();
                curves.erase(curves.begin() + track.index);
                break;
            }
            case AnimationTrackType::BoneTranslation:
            case AnimationTrackType::BoneRotation:
            case AnimationTrackType::BoneScale: {
                auto&& tracks = clip.GetBoneTracksMutable();
                tracks.erase(tracks.begin() + track.index);
                break;
            }
            case AnimationTrackType::Events:
                clip.GetEventsMutable().clear();
                break;
            case AnimationTrackType::SyncMarkers:
                clip.GetSyncMarkersMutable().clear();
                break;
        }
    }

    void AnimationTrackModel::CollectAnimatableProperties(SR_UTILS_NS::SRClass& owner, SR_UTILS_NS::Vector<SR_UTILS_NS::String>& paths) {
        paths.clear();
        CollectAnimatableProperties(owner, SR_UTILS_NS::String(), 0, paths);
    }

    void AnimationTrackModel::CollectAnimatableProperties(SR_UTILS_NS::SRClass& owner, const SR_UTILS_NS::String& prefix, uint32_t depth, SR_UTILS_NS::Vector<SR_UTILS_NS::String>& paths) {
        auto&& pMeta = owner.GetMeta();
        if (!pMeta) {
            return;
        }

        pMeta->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
            if (property.IsReadOnly()) {
                return;
            }

            SR_UTILS_NS::Reflection::Value value;
            SR_UTILS_NS::Reflection::ValueRef reference = property.GetRef(&owner);
            if (!reference) {
                value = property.Get(&owner);
                reference = value.AsRef();
            }

            if (!reference) {
                return;
            }

            const SR_UTILS_NS::Reflection::TypeKind kind = reference.GetTypeInfo().kind;

            SR_UTILS_NS::String path = prefix;
            path += property.GetSerializeName().ToStringView();

            if (SR_UTILS_NS::Reflection::GetTypeKindScalarSize(kind) > 0) {
                /// скрытые свойства - служебные поля объекта, кроме флагов вроде включённости объекта
                if (!property.IsHidden(owner) || kind == SR_UTILS_NS::Reflection::TypeKind::Bool) {
                    paths.emplace_back(path);
                }
                return;
            }

            if (property.IsHidden(owner)) {
                return;
            }

            if (kind == SR_UTILS_NS::Reflection::TypeKind::Object || kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr) {
                if (auto&& pNested = reference.GetSRClass(); pNested && depth < 2) {
                    path += ".";
                    CollectAnimatableProperties(*pNested, path, depth + 1, paths);
                }
                return;
            }

            CollectAnimatableFields(reference, path, paths);
        });
    }

    void AnimationTrackModel::CollectAnimatableFields(const SR_UTILS_NS::Reflection::ValueRef& value, const SR_UTILS_NS::String& path, SR_UTILS_NS::Vector<SR_UTILS_NS::String>& paths) {
        const uint32_t fieldsCount = value.FieldCount();
        for (uint32_t i = 0; i < fieldsCount; ++i) {
            const SR_UTILS_NS::Reflection::ValueRef field = value.Field(i);
            if (!field || SR_UTILS_NS::Reflection::GetTypeKindScalarSize(field.GetTypeInfo().kind) == 0) {
                continue;
            }

            SR_UTILS_NS::String fieldPath = path;
            fieldPath += ".";
            fieldPath += value.FieldName(i).ToStringView();
            paths.emplace_back(fieldPath);
        }
    }
}
