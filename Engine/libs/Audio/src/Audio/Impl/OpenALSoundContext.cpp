//
// Created by Monika on 08.07.2022.
//

#include <Audio/PlayParams.h>
#include <Audio/Impl/OpenALSoundContext.h>
#include <Audio/Impl/OpenALTools.h>
#include <Audio/Impl/OpenALDevice.h>

#include <Utils/Debug.h>

#include <AL/alext.h>

namespace SR_AUDIO_NS {
    void OpenALSoundContext::Pause(SoundSource pSource) {
        SR_TRACY_ZONE;
        SR_AL_CALL(alSourcePause, *static_cast<ALuint*>(pSource));
    }

    void OpenALSoundContext::SetOutputGain(float_t gain) {
        SR_AL_CALL(alListenerf, AL_GAIN, gain);
    }

    float_t OpenALSoundContext::GetOutputGain() const {
        float_t gain = 0.f;
        SR_AL_CALL(alGetListenerf, AL_GAIN, &gain);
        return gain;
    }

    bool OpenALSoundContext::Seek(SoundSource pSource, float_t seconds) {
        SR_TRACY_ZONE;
        return SR_AL_CALL(alSourcef, *static_cast<ALuint*>(pSource), AL_SEC_OFFSET, seconds);
    }

    float_t OpenALSoundContext::GetPlaybackPosition(SoundSource pSource) const {
        SR_TRACY_ZONE;
        float_t seconds = 0.f;
        SR_AL_CALL(alGetSourcef, *static_cast<ALuint*>(pSource), AL_SEC_OFFSET, &seconds);
        return seconds;
    }

    OpenALSoundContext::OpenALSoundContext(SoundDevice *pDevice)
        : SoundContext(pDevice)
    { }

    OpenALSoundContext::~OpenALSoundContext() {
        auto&& openALDevice = dynamic_cast<OpenALDevice*>(GetDevice())->GetALDevice();

        if (m_openALContext && openALDevice) {
            ALCboolean contextMadeCurrent = ALC_TRUE;
            SR_ALC_CALL(alcMakeContextCurrent, contextMadeCurrent, openALDevice, nullptr);
            SR_ALC_CALL(alcDestroyContext, openALDevice, m_openALContext);
            m_openALContext = nullptr;
        }
    }

    bool OpenALSoundContext::Init() {
        SR_TRACY_ZONE;
        auto&& openALDevice = dynamic_cast<OpenALDevice*>(GetDevice())->GetALDevice();

        if (!openALDevice) {
            SR_ERROR("OpenALContext::Init() : invalid device!");
            return false;
        }

        if(!SR_ALC_CALL(alcCreateContext, m_openALContext, openALDevice, openALDevice, nullptr) || !m_openALContext) {
            SR_ERROR("OpenALContext::Init() : failed to create audio context!");
            return false;
        }

        if (!MakeContextCurrent()) {
            SR_ERROR("OpenALContext::Init() : failed to make context current!");
            return false;
        }

        /// без этого потеря устройства сбрасывает все играющие источники в AL_STOPPED
        if (alIsExtensionPresent("AL_SOFTX_hold_on_disconnect")) {
            SR_AL_CALL(alDisable, alGetEnumValue("AL_STOP_SOURCES_ON_DISCONNECT_SOFT"));
        }

        return true;
    }

    SoundSource OpenALSoundContext::AllocateSource(SoundBuffer buffer) {
        SR_TRACY_ZONE;
        ALuint* alSource = new ALuint();
        ALuint* alBuffer = reinterpret_cast<ALuint*>(buffer);

        SR_AL_CALL(alGenSources, 1, alSource);
        if (alBuffer) {
            SR_AL_CALL(alSourcei, *alSource, AL_BUFFER, *alBuffer);
        }

        return reinterpret_cast<void*>(alSource);
    }

    PlayParams OpenALSoundContext::GetSourceParams(SoundSource pSource) const {
        SR_TRACY_ZONE;

        PlayParams params;

        /// SR_AL_CALL(alGetSourcei, *(ALuint*)pSource, AL_LOOPING, &params.loop.value());

        SR_AL_CALL(alGetSourcef, *(ALuint*)pSource, AL_PITCH, &params.pitch.value());
        SR_AL_CALL(alGetSourcef, *(ALuint*)pSource, AL_GAIN, &params.gain.value());
        SR_AL_CALL(alGetSource3f, *(ALuint*)pSource, AL_POSITION, &params.position.value().x, &params.position.value().y, &params.position.value().z);
        SR_AL_CALL(alGetSource3f, *(ALuint*)pSource, AL_VELOCITY, &params.velocity.value().x, &params.velocity.value().y, &params.velocity.value().z);
        SR_AL_CALL(alGetSource3f, *(ALuint*)pSource, AL_DIRECTION, &params.direction.value().x, &params.direction.value().y, &params.direction.value().z);
        SR_AL_CALL(alGetSourcef, *(ALuint*)pSource, AL_CONE_INNER_ANGLE, &params.coneInnerAngle.value());
        SR_AL_CALL(alGetSourcef, *(ALuint*)pSource, AL_MAX_DISTANCE, &params.maxDistance.value());
        SR_AL_CALL(alGetSourcef, *(ALuint*)pSource, AL_MIN_GAIN, &params.minGain.value());
        SR_AL_CALL(alGetSourcef, *(ALuint*)pSource, AL_MAX_GAIN, &params.maxGain.value());
        SR_AL_CALL(alGetSourcefv, *(ALuint*)pSource, AL_ORIENTATION, &params.orientation.value().x);
        SR_AL_CALL(alGetSourcef, *(ALuint*)pSource, AL_REFERENCE_DISTANCE, &params.referenceDistance.value());
        SR_AL_CALL(alGetSourcef, *(ALuint*)pSource, AL_ROLLOFF_FACTOR, &params.rolloffFactor.value());

        ALint spatialize = AL_INVALID;
        SR_AL_CALL(alGetSourcei, *(ALuint*)pSource, AL_SOURCE_SPATIALIZE_SOFT, &spatialize);
        switch (spatialize) {
            case AL_FALSE: params.spatialize = SpatializeMode::Off; break;
            case AL_TRUE: params.spatialize = SpatializeMode::On; break;
            default: params.spatialize = SpatializeMode::Auto; break;
        }

        return params;
    }

    SoundBuffer OpenALSoundContext::AllocateBuffer(void *data, uint64_t dataSize, int32_t sampleRate, SoundFormat format) {
        SR_TRACY_ZONE;
        ALuint* alBuffer = new ALuint();

        SR_AL_CALL(alGenBuffers, 1, alBuffer);

        SoundBuffer buffer = reinterpret_cast<void*>(alBuffer);
        if (!SetBufferData(buffer, data, dataSize, sampleRate, format)) {
            FreeBuffer(&buffer);
            return nullptr;
        }

        return buffer;
    }

    bool OpenALSoundContext::SetBufferData(SoundBuffer buffer, const void* pData, uint64_t dataSize, int32_t sampleRate, SoundFormat format) {
        SR_TRACY_ZONE;

        ALenum alFormat;

        switch (format) {
            case SR_SOUND_FORMAT_MONO_8: alFormat = AL_FORMAT_MONO8; break;
            case SR_SOUND_FORMAT_MONO_16: alFormat = AL_FORMAT_MONO16; break;
            case SR_SOUND_FORMAT_STEREO_8: alFormat = AL_FORMAT_STEREO8; break;
            case SR_SOUND_FORMAT_STEREO_16: alFormat = AL_FORMAT_STEREO16; break;
            default:
                SR_ERROR("OpenALContext::SetBufferData() : unsupported audio format!");
                return false;
        }

        SR_AL_CALL(alBufferData, *reinterpret_cast<ALuint*>(buffer), alFormat, pData, static_cast<ALsizei>(dataSize), sampleRate);

        return true;
    }

    bool OpenALSoundContext::QueueBuffer(SoundSource pSource, SoundBuffer buffer) {
        SR_TRACY_ZONE;
        return SR_AL_CALL(alSourceQueueBuffers, *static_cast<ALuint*>(pSource), 1, reinterpret_cast<ALuint*>(buffer));
    }

    bool OpenALSoundContext::UnqueueBuffer(SoundSource pSource) {
        SR_TRACY_ZONE;
        ALuint alBuffer = 0;
        return SR_AL_CALL(alSourceUnqueueBuffers, *static_cast<ALuint*>(pSource), 1, &alBuffer);
    }

    uint32_t OpenALSoundContext::GetProcessedBuffersCount(SoundSource pSource) const {
        SR_TRACY_ZONE;
        ALint processed = 0;
        SR_AL_CALL(alGetSourcei, *static_cast<ALuint*>(pSource), AL_BUFFERS_PROCESSED, &processed);
        return processed > 0 ? static_cast<uint32_t>(processed) : 0;
    }

    void OpenALSoundContext::ClearQueue(SoundSource pSource) {
        SR_TRACY_ZONE;
        /// после Rewind все буферы считаются проигранными, а AL_BUFFER = 0 допустим только для неиграющего источника
        SR_AL_CALL(alSourceRewind, *static_cast<ALuint*>(pSource));
        SR_AL_CALL(alSourcei, *static_cast<ALuint*>(pSource), AL_BUFFER, 0);
    }

    bool OpenALSoundContext::FreeBuffer(SoundBuffer* buffer) {
        SR_TRACY_ZONE;
        ALuint* alBuffer = reinterpret_cast<ALuint*>(*buffer);

        SR_AL_CALL(alDeleteBuffers, 1, alBuffer);

        delete alBuffer;
        (*buffer) = nullptr;

        return true;
    }

    void OpenALSoundContext::Play(SoundSource source) {
        SR_TRACY_ZONE;
        ALuint* alSource = reinterpret_cast<ALuint*>(source);

        if (!SR_AL_CALL(alSourcePlay, *alSource)) {
            SR_ERROR("OpenALSoundContext::Play() : failed to start source {}", *alSource);
            return;
        }

        if (SR_UTILS_NS::Debug::Instance().GetLevel() >= SR_UTILS_NS::Debug::Level::Full) {
            ALint state = AL_INITIAL;
            ALint buffer = 0;
            ALint bytes = 0;
            ALfloat gain = 0.f;
            ALfloat listenerGain = 0.f;
            ALfloat pitch = 0.f;
            SR_AL_CALL(alGetSourcei, *alSource, AL_SOURCE_STATE, &state);
            SR_AL_CALL(alGetSourcei, *alSource, AL_BUFFER, &buffer);
            /// у источника с очередью AL_BUFFER может быть нулевым
            if (buffer != 0) {
                SR_AL_CALL(alGetBufferi, buffer, AL_SIZE, &bytes);
            }
            SR_AL_CALL(alGetSourcef, *alSource, AL_GAIN, &gain);
            SR_AL_CALL(alGetSourcef, *alSource, AL_PITCH, &pitch);
            SR_AL_CALL(alGetListenerf, AL_GAIN, &listenerGain);
            SR_DEBUG_LOG("OpenALSoundContext::Play() : source={}, playing={}, bytes={}, gain={}, listenerGain={}, pitch={}",
                *alSource, state == AL_PLAYING, bytes, gain, listenerGain, pitch);
        }
    }

    bool OpenALSoundContext::MakeContextCurrent() {
        SR_TRACY_ZONE;
        auto&& openALDevice = dynamic_cast<OpenALDevice*>(GetDevice())->GetALDevice();

        if (!openALDevice) {
            SR_ERROR("OpenALContext::Init() : invalid device!");
            return false;
        }

        ALCboolean contextMadeCurrent = ALC_FALSE;
        if(!SR_ALC_CALL(alcMakeContextCurrent, contextMadeCurrent, openALDevice, m_openALContext) || contextMadeCurrent != ALC_TRUE) {
            SR_ALC_CALL(alcMakeContextCurrent, contextMadeCurrent, openALDevice, nullptr);
            SR_ALC_CALL(alcDestroyContext, openALDevice, m_openALContext);
            m_openALContext = nullptr;
            SR_ERROR("OpenALSoundContext::MakeContextCurrent() : failed to make audio context current!");
            return false;
        }

        return true;
    }

    void OpenALSoundContext::ApplyParamImpl(SoundSource pSource, PlayParamType paramType, const void* pValue) {
        SR_TRACY_ZONE;
        if (!pSource || !pValue) {
            SR_ERROR("OpenALContext::ApplyParamImpl() : invalid source or value!");
            return;
        }

        ALuint* alSource = reinterpret_cast<ALuint*>(pSource);

        //alSourcei(*alSource, AL_DISTANCE_MODEL, AL_INVERSE_DISTANCE_CLAMPED);

        switch (paramType) {
            case PlayParamType::Relative:
                SR_AL_CALL(alSourcei, *alSource, AL_SOURCE_RELATIVE, *(const float_t*)pValue != 0.f ? AL_TRUE : AL_FALSE);
                break;
            case PlayParamType::Pitch:
                SR_AL_CALL(alSourcef, *alSource, AL_PITCH, *(float_t*)pValue);
                break;
            case PlayParamType::Gain:
                SR_AL_CALL(alSourcef, *alSource, AL_GAIN, *(float_t*)pValue);
                break;
            case PlayParamType::Loop:
                SR_AL_CALL(alSourcei, *alSource, AL_LOOPING, *(bool*)pValue ? AL_TRUE : AL_FALSE);
                break;
            case PlayParamType::Position:
                SR_AL_CALL(alSource3f, *alSource, AL_POSITION, ((SR_MATH_NS::FVector3*)pValue)->x, ((SR_MATH_NS::FVector3*)pValue)->y, ((SR_MATH_NS::FVector3*)pValue)->z);
                break;
            case PlayParamType::Velocity:
                SR_AL_CALL(alSource3f, *alSource, AL_VELOCITY, ((SR_MATH_NS::FVector3*)pValue)->x, ((SR_MATH_NS::FVector3*)pValue)->y, ((SR_MATH_NS::FVector3*)pValue)->z);
                break;
            case PlayParamType::Direction:
                SR_AL_CALL(alSource3f, *alSource, AL_DIRECTION, ((SR_MATH_NS::FVector3*)pValue)->x, ((SR_MATH_NS::FVector3*)pValue)->y, ((SR_MATH_NS::FVector3*)pValue)->z);
                break;
            case PlayParamType::ConeInnerAngle:
                SR_AL_CALL(alSourcef, *alSource, AL_CONE_INNER_ANGLE, *(float_t*)pValue);
                break;
            case PlayParamType::MaxDistance:
                SR_AL_CALL(alSourcef, *alSource, AL_MAX_DISTANCE, *(float_t*)pValue);
                break;
            //case PlayParamType::ConeOuterAngle:
            //    SR_AL_CALL(alSourcef, *alSource, AL_CONE_OUTER_ANGLE, *(float_t*)pValue);
            //    break;
            //case PlayParamType::ConeOuterGain:
            //    SR_AL_CALL(alSourcef, *alSource, AL_CONE_OUTER_GAIN, *(float_t*)pValue);
            //    break;
            case PlayParamType::MinGain:
                SR_AL_CALL(alSourcef, *alSource, AL_MIN_GAIN, *(float_t*)pValue);
                break;
            case PlayParamType::MaxGain:
                SR_AL_CALL(alSourcef, *alSource, AL_MAX_GAIN, *(float_t*)pValue);
                break;
            case PlayParamType::Orientation:
                // OpenAL sources use AL_DIRECTION; AL_ORIENTATION belongs to the listener.
                break;
            case PlayParamType::ReferenceDistance:
                SR_AL_CALL(alSourcef, *alSource, AL_REFERENCE_DISTANCE, *(float_t*)pValue);
                break;
            case PlayParamType::RolloffFactor:
                SR_AL_CALL(alSourcef, *alSource, AL_ROLLOFF_FACTOR, *(float_t*)pValue);
                break;
            case PlayParamType::Spatialize: {
                switch (*(SpatializeMode*)pValue) {
                    case SpatializeMode::Off:
                        SR_AL_CALL(alSourcei, *alSource, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
                        break;
                    case SpatializeMode::On:
                        SR_AL_CALL(alSourcei, *alSource, AL_SOURCE_SPATIALIZE_SOFT, AL_TRUE);
                        break;
                    case SpatializeMode::Auto:
                        SR_AL_CALL(alSourcei, *alSource, AL_SOURCE_SPATIALIZE_SOFT, AL_AUTO_SOFT);
                        break;
                    default:
                        SR_ERROR("OpenALContext::ApplyParamImpl() : unsupported spatialize mode \"{}\"!", SR_UTILS_NS::EnumReflector::ToStringAtom(*(SpatializeMode*)pValue).c_str());
                        break; // (кирпич)
                }
                break;
            }
            default:
                //SR_ERROR("OpenALContext::ApplyParamImpl() : unsupported param type \"{}\"!", SR_UTILS_NS::EnumReflector::ToStringAtom(paramType).c_str());
                break; // (кирпич)

        }

        //SR_AL_CALL(alSource3f, *alSource, AL_POSITION, 0, 0, 0);
        //SR_AL_CALL(alSource3f, *alSource, AL_VELOCITY, 0, 0, 0);
    }

    bool OpenALSoundContext::IsPlaying(SoundSource pSource) const {
        SR_TRACY_ZONE;
        ALint state = AL_INVALID;
        SR_AL_CALL(alGetSourcei, *(ALint*)pSource, AL_SOURCE_STATE, &state);
        return state == AL_PLAYING;
    }

    bool OpenALSoundContext::IsPaused(SoundSource pSource) const {
        SR_TRACY_ZONE;
        ALint state = AL_INVALID;
        SR_AL_CALL(alGetSourcei, *(ALint*)pSource, AL_SOURCE_STATE, &state);
        return state == AL_PAUSED;
    }

    bool OpenALSoundContext::IsStopped(SoundSource pSource) const {
        SR_TRACY_ZONE;
        ALint state = AL_INVALID;
        SR_AL_CALL(alGetSourcei, *(ALint*)pSource, AL_SOURCE_STATE, &state);
        return state == AL_STOPPED;
    }

    bool OpenALSoundContext::FreeSource(SoundSource* pSource) {
        SR_TRACY_ZONE;
        ALuint* alSource = reinterpret_cast<ALuint*>(*pSource);

        SR_AL_CALL(alDeleteSources, 1, alSource);

        delete alSource;
        (*pSource) = nullptr;

        return true;
    }
}
