//
// Created by Monika on 17.12.2026.
//

#ifndef SR_ENGINE_TESTS_LIFETIME_PROBE_H
#define SR_ENGINE_TESTS_LIFETIME_PROBE_H

#include <Engine/stdInclude.h>

namespace SR_CORE_NS::Tests {
    /// Counts its living instances, so a container that loses or doubles a destructor call leaves the counter non-zero.
    class LifetimeProbe {
    public:
        explicit LifetimeProbe(int32_t* pCounter, int32_t value = 0)
            : m_pCounter(pCounter)
            , m_value(value)
        {
            ++(*m_pCounter);
        }

        LifetimeProbe(const LifetimeProbe& other)
            : m_pCounter(other.m_pCounter)
            , m_value(other.m_value)
        {
            ++(*m_pCounter);
        }

        LifetimeProbe(LifetimeProbe&& other) noexcept
            : m_pCounter(other.m_pCounter)
            , m_value(other.m_value)
        {
            other.m_value = MOVED_VALUE;
            ++(*m_pCounter);
        }

        ~LifetimeProbe() {
            --(*m_pCounter);
        }

        LifetimeProbe& operator=(const LifetimeProbe& other) = default;

        LifetimeProbe& operator=(LifetimeProbe&& other) noexcept {
            if (this != &other) {
                m_value = other.m_value;
                other.m_value = MOVED_VALUE;
            }
            return *this;
        }

        SR_NODISCARD int32_t GetValue() const noexcept { return m_value; }

    private:
        static constexpr int32_t MOVED_VALUE = -1;

        int32_t* m_pCounter = nullptr;
        int32_t m_value = 0;

    };

    class DerivedLifetimeProbe final : public LifetimeProbe {
    public:
        DerivedLifetimeProbe(int32_t* pCounter, int32_t value, SR_UTILS_NS::String name)
            : LifetimeProbe(pCounter, value)
            , m_name(std::move(name))
        { }

        SR_NODISCARD const SR_UTILS_NS::String& GetName() const noexcept { return m_name; }

    private:
        SR_UTILS_NS::String m_name;

    };
}

#endif //SR_ENGINE_TESTS_LIFETIME_PROBE_H
