//
// Created by Monika on 02.12.2026.
//

#ifndef SR_ENGINE_AUDIO_RAW_SOUND_META_INFO_H
#define SR_ENGINE_AUDIO_RAW_SOUND_META_INFO_H

#include <Audio/stdInclude.h>

#include <Utils/Common/Enumerations.h>
#include <Utils/Serialization/Serializable.h>
#include <Utils/Resources/ResourceLoadMode.h>

namespace SR_AUDIO_NS {
    SR_ENUM_NS_CLASS_T(SoundStreamMode, uint8_t,
        Auto, Enabled, Disabled
    );

    /// @dontScript
    struct SR_AUDIO_DLL_API RawSoundMetaInfo : public SR_UTILS_NS::Serializable {
        SR_STRUCT()
    public:
        /// @property
        SR_UTILS_NS::ResourceLoadMode loadMode = SR_UTILS_NS::ResourceLoadMode::Async;
        /// @property @tooltip(Decode while playing instead of keeping the whole decoded sound in memory. Auto streams sounds longer than 10 seconds)
        SoundStreamMode streamMode = SoundStreamMode::Auto;

    };
}

#endif //SR_ENGINE_AUDIO_RAW_SOUND_META_INFO_H
