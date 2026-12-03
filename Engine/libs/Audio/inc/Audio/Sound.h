//
// Created by Igor on 05/07/2022.
//

#ifndef SR_ENGINE_SOUND_H
#define SR_ENGINE_SOUND_H

#include <Audio/PlayParams.h>
#include <Audio/Decoders/IWaveDataProvider.h>

#include <Utils/Resources/IResource.h>

namespace SR_AUDIO_NS {
    class RawSound;
    struct SoundData;

    /// @extension(ogg, wav, mp3)
    class SR_AUDIO_DLL_API Sound : public SR_UTILS_NS::IResource {
        SR_CLASS();
        using Handle = void*;
        using Super = SR_UTILS_NS::IResource;
    public:
        using Ptr = SR_HTYPES_NS::Ref<Sound>;

    public:
        Sound();
        ~Sound() override;

        SR_NODISCARD uint64_t GetFileHash() const override { return 0; };

    public:
        Handle Play(const PlayParams& params);
        Handle Play();

        SR_NODISCARD bool IsAllowedToRevive() const override;

        // данные звука загружены: при асинхронной загрузке - не сразу после Load
        /// @method @evaluate
        SR_NODISCARD bool CanBeUsed() const;
        /// @method @evaluate
        SR_NODISCARD bool IsLoadFailed() const;

        SR_NODISCARD const uint8_t* GetBufferData() const;
        SR_NODISCARD uint64_t GetBufferSize() const;
        SR_NODISCARD uint8_t GetChannels() const;
        SR_NODISCARD uint8_t GetBitsPerSample() const;
        SR_NODISCARD uint32_t GetSampleRate() const;
        SR_NODISCARD double_t GetDuration() const;
        SR_NODISCARD bool IsStreaming() const;
        SR_NODISCARD IWaveDataProvider::Ptr CreateStream() const;
        SR_NODISCARD SoundData* GetData() const;

    protected:
        bool Load() override;
        bool Unload() override;

    private:
        void SetRawSound(const SR_HTYPES_NS::Ref<RawSound>& pRawSound);

    private:
        SR_HTYPES_NS::Ref<RawSound> m_rawSound;
        SoundData* m_data = nullptr;

    };
}

#endif //SR_ENGINE_SOUND_H

