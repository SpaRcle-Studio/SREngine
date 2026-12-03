//
// Created by Monika on 07.07.2022.
//

#ifndef SR_ENGINE_WAVDATAPROVIDER_H
#define SR_ENGINE_WAVDATAPROVIDER_H

#include <Audio/Decoders/IWaveDataProvider.h>

namespace SR_AUDIO_NS {
    /// a Microsoft WAVE decoder
    class WAVDataProvider : public IWaveDataProvider {
    public:
        explicit WAVDataProvider(const RawSoundDataPtr& data);
        /// поток по уже разобранным PCM-данным
        WAVDataProvider(const RawSoundDataPtr& data, size_t dataOffset, size_t dataSize, const WaveDataFormat& format);

        SR_NODISCARD const WaveDataFormat &GetWaveDataFormat() const override { return m_format; }

        SR_NODISCARD const uint8_t *GetWaveData() const override;
        SR_NODISCARD size_t GetWaveDataSize() const override;
        SR_NODISCARD size_t StreamWaveData(size_t Size) override;
        SR_NODISCARD bool IsEndOfStream() const override { return m_isStream && m_streamPosition >= m_dataSize; }
        SR_NODISCARD double_t GetDuration() const override;
        SR_NODISCARD bool CanCreateStream() const override;
        SR_NODISCARD Ptr CreateStream() const override;

        void Seek(float Seconds) override;

    private:
        SR_NODISCARD size_t GetFrameSize() const;

    private:
        RawSoundDataPtr m_data;
        size_t m_dataSize;
        size_t m_dataOffset = 0;
        WaveDataFormat m_format;

        bool m_isStream = false;
        size_t m_streamPosition = 0;
        size_t m_chunkOffset = 0;
        size_t m_chunkSize = 0;

    };

    RawSoundDataPtr TryMP3InsideWAV(const RawSoundDataPtr& data);
}

#endif //SR_ENGINE_WAVDATAPROVIDER_H
