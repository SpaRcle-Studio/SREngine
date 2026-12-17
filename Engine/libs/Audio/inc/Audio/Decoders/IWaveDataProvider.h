//
// Created by Monika on 07.07.2022.
//

#ifndef SR_ENGINE_IWAVEDATAPROVIDER_H
#define SR_ENGINE_IWAVEDATAPROVIDER_H

#include <Audio/stdInclude.h>

#include <Utils/Common/NonCopyable.h>

namespace SR_UTILS_NS {
    class Path;
}

namespace SR_AUDIO_NS {
    class WaveDataFormat : public SR_UTILS_NS::NonCopyable
    {
    public:
        WaveDataFormat()
            : m_numChannels(0)
            , m_samplesPerSecond(0)
            , m_bitsPerSample(0)
        { }

        ~WaveDataFormat() override = default;

    public:
        int32_t m_numChannels;
        int32_t m_samplesPerSecond;
        int32_t m_bitsPerSample;
    };

    class IWaveDataProvider : public SR_HTYPES_NS::RefObject<IWaveDataProvider>, public SR_UTILS_NS::NonCopyable
    {
    public:
        using Ptr = SR_HTYPES_NS::Ref<IWaveDataProvider>;

    public:
        ~IWaveDataProvider() override = default;

        SR_NODISCARD virtual const WaveDataFormat& GetWaveDataFormat() const = 0;

        SR_NODISCARD virtual const uint8_t* GetWaveData() const = 0;
        SR_NODISCARD virtual size_t GetWaveDataSize() const = 0;

        SR_NODISCARD virtual bool IsStreaming() const { return false; }
        SR_NODISCARD virtual bool IsEndOfStream() const { return false; }
        virtual void Seek(float_t /* seconds */) { }
        virtual size_t StreamWaveData(size_t /* size */) { return 0; }

        SR_NODISCARD virtual double_t GetDuration() const;

        /// Поток - отдельный декодер тех же данных на одно воспроизведение: StreamWaveData кладет очередной кусок в GetWaveData
        SR_NODISCARD virtual bool CanCreateStream() const { return false; }
        SR_NODISCARD virtual Ptr CreateStream() const { return nullptr; }

        SR_NODISCARD bool IsValid() const { return GetWaveData() && GetWaveDataSize(); }

    };

    /// streaming: форматы с потоковым декодированием только разбирают заголовок, данные не декодируются целиком
    IWaveDataProvider::Ptr CreateWaveDataProvider(const SR_UTILS_NS::Path& path, const RawSoundDataPtr& data, bool streaming = false);
}

#endif //SR_ENGINE_IWAVEDATAPROVIDER_H
