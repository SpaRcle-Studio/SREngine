//
// Created by Monika on 07.07.2022.
//

#ifndef SR_ENGINE_SOUNDMANAGER_H
#define SR_ENGINE_SOUNDMANAGER_H

#include <Audio/ListenerData.h>
#include <Audio/PlayParams.h>
#include <Audio/SoundSnapshot.h>
#include <Audio/Decoders/IWaveDataProvider.h>

#include <Utils/Common/Singleton.h>
#include <Utils/Types/Thread.h>
#include <Utils/Types/Optional.h>

namespace SR_AUDIO_NS {
    class Sound;
    class SoundDevice;
    class SoundData;
    class SoundContext;
    class SoundListener;


    struct PlayData : public SR_UTILS_NS::NonCopyable {
        Sound* pSound = nullptr;
        SoundData* pData = nullptr;
        SoundSource pSource = nullptr;
        PlayParams params;
        float_t offset = 0.f;
        bool isPlaying = false;
        bool isFailed = false;
        bool isPaused = false;
        void* pHandle = nullptr;

        /// потоковое воспроизведение: свой декодер и кольцо буферов в очереди источника
        IWaveDataProvider::Ptr pStream;
        std::array<SoundBuffer, 4> streamBuffers = { };
        std::array<uint32_t, 4> streamBufferSizes = { };
        uint32_t streamHead = 0;
        uint32_t streamQueued = 0;
        uint32_t streamChunkSize = 0;
        /// длительность уже снятых из очереди буферов: позиция источника считается от начала очереди
        double_t streamPosition = 0.0;
        bool streamFinished = false;
    };

    class SR_AUDIO_DLL_API SoundManager : public SR_UTILS_NS::Singleton<SoundManager> {
        SR_REGISTER_SINGLETON(SoundManager)
    public:
        enum class State : uint8_t {
            Stopped, Active
        };
        using Handle = void*;
    private:
        SoundManager() = default;
        ~SoundManager() override = default;

    public:
        void StopAll();

        SR_NODISCARD SR_UTILS_NS::Optional<PlayParams> GetSourceParams(const PlayData* pPlayData) const;
        SR_NODISCARD SR_UTILS_NS::Optional<ListenerData> GetListenerParams(const SoundListener* pListener) const;

        Handle Play(SR_UTILS_NS::StringView path);
        Handle Play(SR_UTILS_NS::StringView path, const PlayParams& params);
        Handle Play(Sound* pSound, const PlayParams& params);

        bool IsExists(Handle pHandle) const;
        bool IsPlaying(Handle pHandle) const;
        /// воспроизведение запрошено, но еще не началось (звук загружается)
        bool IsPending(Handle pHandle) const;
        bool IsInitialized(Handle pHandle) const;
        bool IsFailed(Handle pHandle) const;

        void ApplyParams(Handle pHandle, const PlayParams& params);
        void Stop(Handle pHandle);
        bool SetPaused(Handle pHandle, bool paused);
        bool Seek(Handle pHandle, float_t seconds);
        float_t GetPlaybackPosition(Handle pHandle) const;
        bool IsPaused(Handle pHandle) const;

        SoundData* Register(Sound* pSound);
        bool Unregister(SoundData** pSoundData);

        void SetListenerDistanceModel(SoundListener* pListenerContext, ListenerDistanceModel distanceModel);
        void SetListenerGain(SoundListener* pListenerContext, float_t gain);
        void SetListenerVelocity(SoundListener* pListenerContext, SR_MATH_NS::FVector3 velocity);
        void SetListenerTransform(SoundListener* pListenerContext, const SR_MATH_NS::FVector3& position, const SR_MATH_NS::Quaternion& quaternion);

        void SetGlobalGain(float_t gain) noexcept;
        void SetApplicationFocused(bool focused) noexcept { m_applicationFocused.store(focused); }
        void SetPlayInBackground(bool enabled) noexcept { m_playInBackground.store(enabled); }
        SR_NODISCARD bool IsPlayInBackground() const noexcept { return m_playInBackground.load(); }
        /// Звуки играют как обычно, но вывод беззвучный при любых громкости и фокусе
        void SetMuted(bool muted) noexcept { m_isMuted.store(muted); }
        SR_NODISCARD bool IsMuted() const noexcept { return m_isMuted.load(); }
        /// Громкость, с которой звук на самом деле идет на устройство: с учетом фокуса, SetMuted и слушателя; 0 - устройство не открыто
        SR_NODISCARD float_t GetOutputGain() const;

        /// Все звуки, которые играют, стоят на паузе или загружаются
        SR_NODISCARD SR_UTILS_NS::Vector<SoundSnapshot> GetSnapshots() const;

        SR_NODISCARD const SR_UTILS_NS::Set<SoundListener*>& GetListeners() const noexcept { return m_listeners; }
        SR_NODISCARD const SR_UTILS_NS::Vector<PlayData*>& GetPlayStack() const noexcept { return m_playStack; }
        SR_NODISCARD bool IsEnabled() const noexcept { return m_isEnabled; }

        SR_NODISCARD float_t GetGlobalGain() const noexcept { return m_globalGain.load(); }
        SR_NODISCARD SR_HTYPES_NS::Thread::ThreadId GetThreadId() const noexcept { return m_threadId; }
        SR_NODISCARD SoundListener* CreateListener();
        SR_NODISCARD SoundListener* CreateListener(AudioLibrary library);
        void DestroyListener(SoundListener* pListener);

    protected:
        SR_NODISCARD SoundContext* GetSoundContext(const PlayParams& params) noexcept;
        SR_NODISCARD AudioLibrary GetRelevantLibrary() const noexcept;

        static void DestroyPlayData(PlayData* pPlayData);

        /// true при pPlayData->isPlaying == false - звук ждет подключения устройства
        bool PlayInternal(PlayData* pPlayData);
        bool PrepareData(PlayData* pPlayData);
        void ApplySourceParams(PlayData* pPlayData, const PlayParams& params);

        bool StartStream(PlayData* pPlayData);
        void SeekStream(PlayData* pPlayData, float_t seconds);
        void FillStream(PlayData* pPlayData);
        bool QueueStreamChunk(PlayData* pPlayData);
        /// false - поток доигран
        bool UpdateStreamPlayback(PlayData* pPlayData);
        SR_NODISCARD float_t GetStreamPosition(const PlayData* pPlayData) const;
        SR_NODISCARD static bool IsLooped(const PlayData* pPlayData);

        void InitSingleton() override;
        void OnSingletonDestroy() override;

        void Update();
        void Destroy();

    private:
        void Sleep();
        SR_NODISCARD SoundSnapshot MakeSnapshot(const PlayData* pPlayData) const;
        SR_NODISCARD float_t GetEffectiveGlobalGain() const noexcept;
        void UpdateGlobalGain();
        void UpdateDevices();

    private:
        bool m_isEnabled = false;
        std::atomic<float_t> m_globalGain = 1.f;
        std::atomic<bool> m_applicationFocused = false;
        std::atomic<bool> m_playInBackground = false;
        std::atomic<bool> m_isMuted = false;
        float_t m_appliedGlobalGain = -1.f;
        std::atomic<SR_HTYPES_NS::Thread::ThreadId> m_threadId = SR_HTYPES_NS::Thread::EmptyThreadId();
        SR_UTILS_NS::Set<SoundListener*> m_listeners;
        SR_HTYPES_NS::Thread::Ptr m_thread = nullptr;
        std::atomic<State> m_state = State::Stopped;
        SR_UTILS_NS::Vector<PlayData*> m_playStack;
        uintptr_t m_nextHandleId = 0;
        SR_UTILS_NS::Set<PlayData*> m_playing;
        SR_UTILS_NS::Map<AudioLibrary, SR_UTILS_NS::Map<SR_UTILS_NS::String, SoundContext*>> m_contexts;

    };
}

#endif //SR_ENGINE_SOUNDMANAGER_H
