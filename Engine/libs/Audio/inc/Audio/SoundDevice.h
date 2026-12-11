//
// Created by Monika on 08.07.2022.
//

#ifndef SR_ENGINE_SOUNDDEVICE_H
#define SR_ENGINE_SOUNDDEVICE_H

#include <Audio/macros.h>

#include <Utils/Common/NonCopyable.h>
#include <Utils/Types/String.h>
#include <Audio/AudioLibrary.h>

namespace SR_AUDIO_NS {
    class SoundDevice : public SR_UTILS_NS::NonCopyable {
    protected:
        explicit SoundDevice(AudioLibrary library, const SR_UTILS_NS::String& name);

    public:
        ~SoundDevice() override = default;

    public:
        static SoundDevice* Allocate(AudioLibrary audioLibrary, const SR_UTILS_NS::String& name);

    public:
        virtual bool Init() = 0;

        /// следит за потерей устройства и сменой устройства по умолчанию
        virtual void Update() { }

        SR_NODISCARD virtual bool IsConnected() const { return true; }

        SR_NODISCARD const SR_UTILS_NS::String& GetName() const;
        SR_NODISCARD AudioLibrary GetLibrary() const;

    protected:
        SR_UTILS_NS::String m_name;
        AudioLibrary m_library;

    };
}

#endif //SR_ENGINE_SOUNDDEVICE_H
