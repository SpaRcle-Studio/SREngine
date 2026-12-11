//
// Created by Monika on 12.12.2026.
//

#ifndef SR_ENGINE_GUI_ANIMATION_TRACK_MODEL_H
#define SR_ENGINE_GUI_ANIMATION_TRACK_MODEL_H

#include <Engine/stdInclude.h>

#include <Graphics/Animations/AnimationClip.h>

namespace SR_CORE_GUI_NS {
    enum class AnimationTrackType : uint8_t {
        Property,
        BoneTranslation,
        BoneRotation,
        BoneScale,
        Events,
        SyncMarkers
    };

    /// Дорожка клипа: кривая свойства, компонент трека кости, события или метки синхронизации
    struct AnimationTrackRef {
        SR_NODISCARD bool operator==(const AnimationTrackRef& other) const noexcept { return type == other.type && index == other.index; }
        SR_NODISCARD bool IsBone() const noexcept;

        AnimationTrackType type = AnimationTrackType::Property;
        /// индекс кривой свойства или трека кости
        uint32_t index = 0;
    };

    /// Ключи всех видов дорожек одним интерфейсом. Ключи остаются отсортированными по времени
    class AnimationTrackModel final {
    public:
        AnimationTrackModel() = delete;

    public:
        static void CollectTracks(const SR_ANIMATIONS_NS::AnimationClipData& clip, SR_UTILS_NS::Vector<AnimationTrackRef>& tracks);
        SR_NODISCARD static bool IsValid(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track);
        static void GetLabel(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, SR_UTILS_NS::String& label);

        SR_NODISCARD static uint32_t GetKeyCount(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track);
        SR_NODISCARD static float_t GetKeyTime(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, uint32_t key);
        /// Ключ переставляется к соседям по новому времени; возвращает его новый индекс
        SR_NODISCARD static uint32_t SetKeyTime(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, uint32_t key, float_t time);
        static void RemoveKey(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, uint32_t key);
        /// Ключ во время time со значением дорожки в этот момент; событие и метка получают имя по умолчанию. Возвращает индекс ключа
        SR_NODISCARD static uint32_t AddKey(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, float_t time);
        /// nullptr - у ключей дорожки нет интерполяции (события, метки)
        SR_NODISCARD static SR_ANIMATIONS_NS::AnimationInterpolation* GetInterpolation(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, uint32_t key);
        /// Кривая свойства или трек кости целиком; у событий и меток удаляются все ключи
        static void RemoveTrack(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track);

        /// Пути числовых свойств объекта, которые может анимировать кривая свойства: свойства, поля векторов и цвета, вложенные объекты
        static void CollectAnimatableProperties(SR_UTILS_NS::SRClass& owner, SR_UTILS_NS::Vector<SR_UTILS_NS::String>& paths);

    private:
        static void CollectAnimatableProperties(SR_UTILS_NS::SRClass& owner, const SR_UTILS_NS::String& prefix, uint32_t depth, SR_UTILS_NS::Vector<SR_UTILS_NS::String>& paths);
        static void CollectAnimatableFields(const SR_UTILS_NS::Reflection::ValueRef& value, const SR_UTILS_NS::String& path, SR_UTILS_NS::Vector<SR_UTILS_NS::String>& paths);

    };
}

#endif //SR_ENGINE_GUI_ANIMATION_TRACK_MODEL_H
