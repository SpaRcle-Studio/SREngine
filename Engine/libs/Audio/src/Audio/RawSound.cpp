//
// Created by Monika on 06.07.2022.
//

#include <Audio/Decoders/IWaveDataProvider.h>
#include <Audio/RawSound.h>

#include <Utils/Resources/ResourceManager.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/Serialization/SRASerialization.h>
#include <Utils/TaskManager/TaskManager.h>
#include <Utils/Common/Features.h>

#include <Codegen/RawSound.generated.hpp>

namespace SR_AUDIO_NS {
    RawSound::RawSound() = default;

    RawSound::~RawSound() = default;

    bool RawSound::Unload() {
        if (m_loadTaskId) {
            /// задача пишет в m_dataProvider: выгружать можно только после нее
            SR_UTILS_NS::TaskManager::Instance().Wait(*m_loadTaskId);
            m_loadTaskId.Reset();
        }

        m_dataProvider = nullptr;
        m_isStreaming = false;
        m_dataState.store(DataState::Loading, std::memory_order_release);
        m_metaInfo = RawSoundMetaInfo();

        return Super::Unload();
    }

    bool RawSound::Load() {
        SR_TRACY_ZONE;
        SR_TRACY_ZONE_TEXT(GetResourcePath());

        const bool hasErrors = !Super::Load();

        LoadMetaInfo();

        SR_UTILS_NS::Path path = SR_UTILS_NS::Path(GetResourceId());
        if (!path.IsAbs()) {
            path = SR_UTILS_NS::ResourceManager::Instance().GetResPath().Concat(path);
        }

        if (!path.IsFile()) {
            SR_ERROR("RawSound::Load() : file not found!\n\tPath: {}", path.ToString());
            m_dataState.store(DataState::Failed, std::memory_order_release);
            return false;
        }

        const bool asyncLoadSupport = SR_UTILS_NS::Features::Instance().Enabled("SoundsAsyncLoad", true);

        if (asyncLoadSupport && m_metaInfo.loadMode == SR_UTILS_NS::ResourceLoadMode::Async) {
            m_loadTaskId = SR_UTILS_NS::TaskManager::Instance().ExecuteAsync([path, streamMode = m_metaInfo.streamMode, pWeak = GetWeakThis<RawSound>()](auto&&) {
                SR_TRACY_ZONE_N("RawSound::LoadAsync");
                SR_TRACY_ZONE_TEXT(path);
                bool streaming = false;
                auto&& pProvider = LoadDataProvider(path, streamMode, streaming);
                if (auto&& pStrong = pWeak.Lock()) {
                    pStrong->SetDataProvider(std::move(pProvider), streaming);
                }
            }, SR_UTILS_NS::TaskPriority::Normal);
            SR_UTILS_NS::TaskManager::Instance().SetDescription(*m_loadTaskId, GetResourceId());
            return !hasErrors;
        }

        bool streaming = false;
        auto&& pProvider = LoadDataProvider(path, m_metaInfo.streamMode, streaming);
        SetDataProvider(std::move(pProvider), streaming);

        return !hasErrors && IsDataReady();
    }

    void RawSound::LoadMetaInfo() {
        SR_TRACY_ZONE;

        m_metaInfo = RawSoundMetaInfo();

        auto&& metaPath = SR_UTILS_NS::ResourceManager::Instance().GetResPath().Concat(GetResourcePath()).ConcatExt(".meta");
        if (!metaPath.IsFile()) {
            return;
        }

        SR_UTILS_NS::SRADeserializer deserializer;
        if (!deserializer.LoadFromFile(metaPath) || !m_metaInfo.Load(deserializer)) {
            SR_WARN("RawSound::LoadMetaInfo() : failed to load meta info from file: {}", metaPath);
            m_metaInfo = RawSoundMetaInfo();
        }
    }

    void RawSound::SetDataProvider(IWaveDataProvider::Ptr&& pProvider, bool streaming) {
        m_dataProvider = std::move(pProvider);
        m_isStreaming = streaming && m_dataProvider;
        m_dataState.store(m_dataProvider ? DataState::Ready : DataState::Failed, std::memory_order_release);
    }

    IWaveDataProvider::Ptr RawSound::LoadDataProvider(const SR_UTILS_NS::Path& path, SoundStreamMode streamMode, bool& streaming) {
        SR_TRACY_ZONE;

        streaming = false;

        const RawSoundDataPtr dataBlob = new RawSoundBlob();
        if (!SR_UTILS_NS::FileSystem::ReadFile(path, *dataBlob) || dataBlob->empty()) {
            SR_ERROR("RawSound::LoadDataProvider() : cannot read file!\n\tPath: {}", path.ToString());
            return nullptr;
        }

        /// сначала только заголовок: длительность нужна до решения, декодировать ли звук целиком
        auto&& pProvider = CreateWaveDataProvider(path.CStr(), dataBlob, streamMode != SoundStreamMode::Disabled);
        if (!pProvider) {
            SR_ERROR("RawSound::LoadDataProvider() : cannot parse file!\n\tPath: {}", path.ToString());
            return nullptr;
        }

        streaming = pProvider->CanCreateStream() && (streamMode == SoundStreamMode::Enabled ||
            (streamMode == SoundStreamMode::Auto && pProvider->GetDuration() >= STREAM_AUTO_MIN_DURATION));

        if (streaming) {
            return pProvider;
        }

        if (!pProvider->IsValid()) {
            pProvider = CreateWaveDataProvider(path.CStr(), dataBlob, false);
        }

        if (!pProvider || !pProvider->IsValid()) {
            SR_ERROR("RawSound::LoadDataProvider() : data provider is invalid!\n\tPath: {}", path.ToString());
            return nullptr;
        }

        return pProvider;
    }

    double_t RawSound::GetDuration() const {
        return m_dataProvider ? m_dataProvider->GetDuration() : 0.0;
    }

    IWaveDataProvider::Ptr RawSound::CreateStream() const {
        return m_isStreaming && m_dataProvider ? m_dataProvider->CreateStream() : nullptr;
    }

    const uint8_t* RawSound::GetBufferData() const {
        if (m_dataProvider) {
            return m_dataProvider->GetWaveData();
        }

        return nullptr;
    }

    uint8_t RawSound::GetChannels() const {
        if (m_dataProvider) {
            return m_dataProvider->GetWaveDataFormat().m_numChannels;
        }

        return 0;
    }

    uint64_t RawSound::GetBufferSize() const {
        if (m_dataProvider) {
            return m_dataProvider->GetWaveDataSize();
        }

        return 0;
    }

    uint32_t RawSound::GetSampleRate() const {
        if (m_dataProvider) {
            return m_dataProvider->GetWaveDataFormat().m_samplesPerSecond;
        }

        return 0;
    }

    uint8_t RawSound::GetBitsPerSample() const {
        if (m_dataProvider) {
            return m_dataProvider->GetWaveDataFormat().m_bitsPerSample;
        }

        return 0;
    }
}