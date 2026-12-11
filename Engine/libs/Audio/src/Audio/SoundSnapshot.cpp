//
// Created by Monika on 11.12.2026.
//

#include <Audio/SoundSnapshot.h>

namespace SR_AUDIO_NS {
    float_t SoundSnapshot::GetDistanceGain(ListenerDistanceModel model, float_t distance, float_t referenceDistance,
        float_t maxDistance, float_t rolloffFactor)
    {
        const bool isClamped = model == ListenerDistanceModel::InverseClamped || model == ListenerDistanceModel::LinearClamped
            || model == ListenerDistanceModel::ExponentClamped;

        if (isClamped) {
            distance = std::max(referenceDistance, std::min(distance, maxDistance));
        }

        switch (model) {
            case ListenerDistanceModel::Inverse:
            case ListenerDistanceModel::InverseClamped: {
                const float_t divisor = referenceDistance + rolloffFactor * (distance - referenceDistance);
                return divisor > 0.f ? referenceDistance / divisor : 1.f;
            }
            case ListenerDistanceModel::Linear:
            case ListenerDistanceModel::LinearClamped: {
                const float_t range = maxDistance - referenceDistance;
                return range > 0.f ? std::clamp(1.f - rolloffFactor * (distance - referenceDistance) / range, 0.f, 1.f) : 1.f;
            }
            case ListenerDistanceModel::Exponent:
            case ListenerDistanceModel::ExponentClamped:
                return distance > 0.f && referenceDistance > 0.f ? std::pow(distance / referenceDistance, -rolloffFactor) : 1.f;
            default:
                return 1.f;
        }
    }
}
