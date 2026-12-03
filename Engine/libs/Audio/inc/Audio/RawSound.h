//
// Created by Monika on 06.07.2022.
//

#ifndef SR_ENGINE_RAWSOUND_H
#define SR_ENGINE_RAWSOUND_H

#include <Audio/macros.h>
#include <Audio/RawSoundMetaInfo.h>
#include <Audio/Decoders/IWaveDataProvider.h>

#include <Utils/Resources/IResource.h>
#include <Utils/Types/Optional.h>

namespace SR_AUDIO_NS {
    class RawSound : public SR_UTILS_NS::IResource {
        SR_CLASS()
        using Super = SR_UTILS_NS::IResource;
        enum class DataState : uint8_t {
            Loading, Ready, Failed
        };
    public:
        using Ptr = SR_HTYPES_NS::Ref<RawSound>;

    public:
        RawSound();
        ~RawSound() override;

    public:
        SR_NODISCARD uint64_t GetBufferSize() const;
        SR_NODISCARD const uint8_t* GetBufferData() const;
        SR_NODISCARD uint8_t GetChannels() const;
        SR_NODISCARD uint8_t GetBitsPerSample() const;
        SR_NODISCARD uint32_t GetSampleRate() const;
        SR_NODISCARD bool IsAllowedToRevive() const override { return true; }
        SR_NODISCARD const RawSoundMetaInfo& GetMetaInfo() const noexcept { return m_metaInfo; }
        SR_NODISCARD double_t GetDuration() const;

        /// Данные не декодированы в память: каждое воспроизведение декодирует свой поток (CreateStream)
        SR_NODISCARD bool IsStreaming() const noexcept { return m_isStreaming; }
        SR_NODISCARD IWaveDataProvider::Ptr CreateStream() const;

        /// Данные декодированы. До этого (асинхронная загрузка) буфер пуст; безопасно из любого потока
        SR_NODISCARD bool IsDataReady() const noexcept { return m_dataState.load(std::memory_order_acquire) == DataState::Ready; }
        SR_NODISCARD bool IsDataFailed() const noexcept { return m_dataState.load(std::memory_order_acquire) == DataState::Failed; }

    protected:
        bool Unload() override;
        bool Load() override;

    private:
        void LoadMetaInfo();
        void SetDataProvider(IWaveDataProvider::Ptr&& pProvider, bool streaming);
        static IWaveDataProvider::Ptr LoadDataProvider(const SR_UTILS_NS::Path& path, SoundStreamMode streamMode, bool& streaming);

    private:
        static constexpr double_t STREAM_AUTO_MIN_DURATION = 10.0;

        IWaveDataProvider::Ptr m_dataProvider;
        bool m_isStreaming = false;
        std::atomic<DataState> m_dataState = DataState::Loading;
        SR_UTILS_NS::Optional<uint64_t> m_loadTaskId;
        RawSoundMetaInfo m_metaInfo;

    };
}

#endif //SR_ENGINE_RAWSOUND_H
