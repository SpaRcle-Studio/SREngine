//
// Created by Monika on 08.07.2022.
//

#include <Audio/Impl/OpenALDevice.h>
#include <Audio/Impl/OpenALTools.h>

#include <AL/alext.h>

/// в AL/alext.h из Emscripten этих расширений нет
#if defined(ALC_EXT_disconnect) && defined(ALC_SOFT_reopen_device) && defined(ALC_SOFT_system_events)
    #define SR_OPENAL_DEVICE_SWITCHING
#endif

namespace SR_AUDIO_NS {
    std::atomic<uint32_t> OpenALDevice::DEFAULT_DEVICE_GENERATION = 0;

    OpenALDevice::OpenALDevice(AudioLibrary library, const SR_UTILS_NS::String& name)
        : SoundDevice(library, name)
        , m_followDefault(name.empty())
    { }

    OpenALDevice::~OpenALDevice() {
        if (m_openALDevice) {
            SR_LOG("OpenALDevice::~OpenALDevice() : close device \"{}\"", m_name);
            alcCloseDevice(m_openALDevice);
            m_openALDevice = nullptr;
        }
    }

    bool OpenALDevice::Init() {
        if (m_name.empty()) {
            const bool enumerateAll = alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT") != ALC_FALSE;
            const ALchar* pDefaultDevice = alcGetString(nullptr,
                enumerateAll ? ALC_DEFAULT_ALL_DEVICES_SPECIFIER : ALC_DEFAULT_DEVICE_SPECIFIER);
            m_openALDevice = alcOpenDevice(nullptr);
            if (!m_openALDevice) {
                SR_ERROR("OpenALDevice::Init() : failed to open the default audio device!");
                return false;
            }
            if (pDefaultDevice) {
                m_name = pDefaultDevice;
            }
            SR_LOG("OpenALDevice::Init() : opened default device \"{}\"", m_name);
            InitSwitching();
            return true;
        }
        const ALchar* pDeviceNames = nullptr;

        if (alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT")) {
            pDeviceNames = alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);
        }
        else {
            pDeviceNames = alcGetString(nullptr, ALC_DEVICE_SPECIFIER);
        }

        while (pDeviceNames && *pDeviceNames) {
            if (m_name.empty() || m_name == pDeviceNames) {
                break;
            }
            pDeviceNames += strlen(pDeviceNames) + 1;
        }

        if (!pDeviceNames) {
            SR_ERROR("OpenALDevice::Init() : no suitable audio device has been found!");
        }
        else if (m_name.empty()) {
            m_name = pDeviceNames;
        }

        m_openALDevice = alcOpenDevice(pDeviceNames);
        if (!m_openALDevice) {
            SR_ERROR("OpenALDevice::Init() : failed to open \"{}\" device!", m_name);
            return false;
        }

        SR_LOG("OpenALDevice::Init() : found device \"{}\"", m_name);
        InitSwitching();

        return true;
    }

    void OpenALDevice::InitSwitching() {
    #ifdef SR_OPENAL_DEVICE_SWITCHING
        if (!alcIsExtensionPresent(m_openALDevice, "ALC_EXT_disconnect") || !alcIsExtensionPresent(m_openALDevice, "ALC_SOFT_reopen_device")) {
            SR_WARN("OpenALDevice::InitSwitching() : switching of output devices is not supported!");
            return;
        }

        m_pReopenFunction = reinterpret_cast<void*>(alcGetProcAddress(m_openALDevice, "alcReopenDeviceSOFT"));
        m_defaultDeviceGeneration = DEFAULT_DEVICE_GENERATION.load();

        if (!alcIsExtensionPresent(m_openALDevice, "ALC_SOFT_system_events")) {
            return;
        }

        auto&& pEventControl = reinterpret_cast<LPALCEVENTCONTROLSOFT>(alcGetProcAddress(m_openALDevice, "alcEventControlSOFT"));
        auto&& pEventCallback = reinterpret_cast<LPALCEVENTCALLBACKSOFT>(alcGetProcAddress(m_openALDevice, "alcEventCallbackSOFT"));
        if (!pEventControl || !pEventCallback) {
            return;
        }

        /// вызывается из системного потока, функции OpenAL внутри запрещены
        pEventCallback([](ALCenum eventType, ALCenum deviceType, ALCdevice*, ALCsizei, const ALCchar*, void*) noexcept {
            if (eventType == ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT && deviceType == ALC_PLAYBACK_DEVICE_SOFT) {
                DEFAULT_DEVICE_GENERATION.fetch_add(1);
            }
        }, nullptr);

        const ALCenum eventType = ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT;
        pEventControl(1, &eventType, ALC_TRUE);
    #endif
    }

    void OpenALDevice::Update() {
        if (!m_pReopenFunction) {
            return;
        }

        const bool wasConnected = m_isConnected;
        m_isConnected = QueryConnected();
        if (wasConnected && !m_isConnected) {
            SR_WARN("OpenALDevice::Update() : device \"{}\" is disconnected!", m_name);
        }

        const uint32_t generation = DEFAULT_DEVICE_GENERATION.load();
        if (m_isConnected && (!m_followDefault || m_defaultDeviceGeneration == generation)) {
            return;
        }

        auto&& now = std::chrono::steady_clock::now();
        if (now < m_nextReopenTime) {
            return;
        }
        m_nextReopenTime = now + std::chrono::milliseconds(500);

        SR_TRACY_ZONE;

        if (m_isConnected && IsDefaultDeviceOpened()) {
            m_defaultDeviceGeneration = generation;
            return;
        }

        bool reopened = Reopen(m_followDefault ? nullptr : m_name.c_str());
        if (!reopened && !m_followDefault) {
            reopened = m_followDefault = Reopen(nullptr);
        }

        /// alcReopenDeviceSOFT возвращает успех, даже если новое устройство сразу отключилось
        m_isConnected = QueryConnected();

        if (reopened && m_isConnected) {
            m_defaultDeviceGeneration = generation;
            if (auto&& pName = alcGetString(m_openALDevice, ALC_ALL_DEVICES_SPECIFIER)) {
                m_name = pName;
            }
            SR_LOG("OpenALDevice::Update() : switched to device \"{}\"", m_name);
        }
    }

    bool OpenALDevice::QueryConnected() const {
    #ifdef SR_OPENAL_DEVICE_SWITCHING
        ALCint connected = ALC_TRUE;
        alcGetIntegerv(m_openALDevice, ALC_CONNECTED, 1, &connected);
        return connected != ALC_FALSE;
    #else
        return true;
    #endif
    }

    bool OpenALDevice::IsDefaultDeviceOpened() const {
        /// имя устройства по умолчанию берется из кеша, который обновляет только запрос полного списка
        alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);

        auto&& pDefaultName = alcGetString(nullptr, ALC_DEFAULT_ALL_DEVICES_SPECIFIER);
        auto&& pOpenedName = alcGetString(m_openALDevice, ALC_ALL_DEVICES_SPECIFIER);
        if (!pDefaultName || *pDefaultName == '\0') {
            return true;
        }

        return pOpenedName && strcmp(pDefaultName, pOpenedName) == 0;
    }

    bool OpenALDevice::Reopen(const char* pName) {
    #ifdef SR_OPENAL_DEVICE_SWITCHING
        const bool reopened = reinterpret_cast<LPALCREOPENDEVICESOFT>(m_pReopenFunction)(m_openALDevice, pName, nullptr) != ALC_FALSE;
        /// ошибка остается в устройстве и досталась бы следующему SR_ALC_CALL
        alcGetError(m_openALDevice);
        return reopened;
    #else
        return false;
    #endif
    }

    SROpenALDeviceHandle OpenALDevice::GetALDevice() const {
        return m_openALDevice;
    }
}
