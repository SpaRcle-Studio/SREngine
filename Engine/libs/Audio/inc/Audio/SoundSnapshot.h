//
// Created by Monika on 11.12.2026.
//

#ifndef SR_ENGINE_AUDIO_SOUND_SNAPSHOT_H
#define SR_ENGINE_AUDIO_SOUND_SNAPSHOT_H

#include <Audio/ListenerData.h>
#include <Audio/PlayParams.h>

namespace SR_AUDIO_NS {
    /// Состояние воспроизведения на момент запроса (SoundManager::GetSnapshots)
    struct SR_AUDIO_DLL_API SoundSnapshot {
        SR_UTILS_NS::String path;
        void* pHandle = nullptr;

        /// false - звук еще загружается
        bool isStarted = false;
        bool isPaused = false;
        bool isLooped = false;
        bool isStreaming = false;
        /// громкость зависит от расстояния до слушателя
        bool isSpatial = false;

        float_t gain = 1.f;
        float_t pitch = 1.f;
        float_t playbackPosition = 0.f;
        double_t duration = 0.0;

        SR_MATH_NS::FVector3 position;
        /// до слушателя, у непространственных 0
        float_t distance = 0.f;
        /// gain с учетом расстояния, без общей громкости
        float_t audibleGain = 0.f;

        /// Затухание с расстоянием по формулам OpenAL
        SR_NODISCARD static float_t GetDistanceGain(ListenerDistanceModel model, float_t distance, float_t referenceDistance,
            float_t maxDistance, float_t rolloffFactor);
    };
}

#endif //SR_ENGINE_AUDIO_SOUND_SNAPSHOT_H
