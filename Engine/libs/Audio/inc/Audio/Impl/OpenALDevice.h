//
// Created by Monika on 08.07.2022.
//

#ifndef SR_ENGINE_OPENALDEVICE_H
#define SR_ENGINE_OPENALDEVICE_H

#include <Audio/SoundDevice.h>

#ifdef SR_EMSCRIPTEN
    struct ALCdevice_struct;
    using SROpenALDeviceHandle = ALCdevice_struct*;
#else
    struct ALCdevice;
    using SROpenALDeviceHandle = ALCdevice*;
#endif

namespace SR_AUDIO_NS {
    class OpenALDevice : public SoundDevice {
    public:
        explicit OpenALDevice(AudioLibrary library, const SR_UTILS_NS::String& name);
        ~OpenALDevice() override;

    public:
        bool Init() override;
        void Update() override;

        SR_NODISCARD bool IsConnected() const override { return m_isConnected; }
        SR_NODISCARD SROpenALDeviceHandle GetALDevice() const;

    private:
        void InitSwitching();
        SR_NODISCARD bool QueryConnected() const;
        SR_NODISCARD bool IsDefaultDeviceOpened() const;
        /// pName == nullptr: устройство по умолчанию
        bool Reopen(const char* pName);

    private:
        static std::atomic<uint32_t> DEFAULT_DEVICE_GENERATION;

        SROpenALDeviceHandle m_openALDevice = nullptr;
        void* m_pReopenFunction = nullptr;
        bool m_isConnected = true;
        bool m_followDefault = false;
        uint32_t m_defaultDeviceGeneration = 0;
        std::chrono::steady_clock::time_point m_nextReopenTime;

    };
}

#endif //SR_ENGINE_OPENALDEVICE_H
