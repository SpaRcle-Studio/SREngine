//
// Created by Monika on 03.12.2026.
//

#include <Engine/Network/NetworkMessageStream.h>

namespace SR_CORE_NS {
    NetworkMessageWriter::NetworkMessageWriter(SR_UTILS_NS::Vector<uint8_t>& buffer)
        : m_buffer(buffer)
    {
        m_buffer.clear();
    }

    void NetworkMessageWriter::WriteUInt8(uint8_t value) {
        m_buffer.emplace_back(value);
    }

    void NetworkMessageWriter::WriteUInt32(uint32_t value) {
        WriteLittleEndian(value, 4);
    }

    void NetworkMessageWriter::WriteUInt64(uint64_t value) {
        WriteLittleEndian(value, 8);
    }

    void NetworkMessageWriter::WriteFloat(float_t value) {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        WriteLittleEndian(bits, 4);
    }

    void NetworkMessageWriter::WriteDouble(double_t value) {
        uint64_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        WriteLittleEndian(bits, 8);
    }

    void NetworkMessageWriter::WriteString(SR_UTILS_NS::StringView value) {
        const auto size = static_cast<uint16_t>(SR_MIN(value.size(), static_cast<SR_UTILS_NS::SizeType>(UINT16_MAX)));
        WriteLittleEndian(size, 2);

        const SR_UTILS_NS::SizeType offset = m_buffer.size();
        m_buffer.resize(offset + size);
        if (size > 0) {
            memcpy(m_buffer.data() + offset, value.data(), size);
        }
    }

    void NetworkMessageWriter::WriteBytes(const uint8_t* pData, uint32_t size) {
        WriteLittleEndian(size, 4);

        const SR_UTILS_NS::SizeType offset = m_buffer.size();
        m_buffer.resize(offset + size);
        if (size > 0) {
            memcpy(m_buffer.data() + offset, pData, size);
        }
    }

    void NetworkMessageWriter::WriteLittleEndian(uint64_t value, uint32_t bytes) {
        for (uint32_t i = 0; i < bytes; ++i) {
            m_buffer.emplace_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFF));
        }
    }

    NetworkMessageReader::NetworkMessageReader(const uint8_t* pData, SR_UTILS_NS::SizeType size)
        : m_pData(pData)
        , m_size(pData ? size : 0)
    { }

    bool NetworkMessageReader::ReadUInt8(uint8_t& value) {
        uint64_t raw = 0;
        if (!ReadLittleEndian(raw, 1)) {
            return false;
        }

        value = static_cast<uint8_t>(raw);
        return true;
    }

    bool NetworkMessageReader::ReadUInt32(uint32_t& value) {
        uint64_t raw = 0;
        if (!ReadLittleEndian(raw, 4)) {
            return false;
        }

        value = static_cast<uint32_t>(raw);
        return true;
    }

    bool NetworkMessageReader::ReadUInt64(uint64_t& value) {
        return ReadLittleEndian(value, 8);
    }

    bool NetworkMessageReader::ReadFloat(float_t& value) {
        uint64_t raw = 0;
        if (!ReadLittleEndian(raw, 4)) {
            return false;
        }

        const auto bits = static_cast<uint32_t>(raw);
        memcpy(&value, &bits, sizeof(bits));

        if (!std::isfinite(value)) {
            m_isFailed = true;
            return false;
        }

        return true;
    }

    bool NetworkMessageReader::ReadDouble(double_t& value) {
        uint64_t bits = 0;
        if (!ReadLittleEndian(bits, 8)) {
            return false;
        }

        memcpy(&value, &bits, sizeof(bits));

        if (!std::isfinite(value)) {
            m_isFailed = true;
            return false;
        }

        return true;
    }

    bool NetworkMessageReader::ReadString(SR_UTILS_NS::StringView& value) {
        uint64_t size = 0;
        if (!ReadLittleEndian(size, 2)) {
            return false;
        }

        if (size > m_size - m_offset) {
            m_isFailed = true;
            return false;
        }

        value = SR_UTILS_NS::StringView(reinterpret_cast<const char*>(m_pData + m_offset), static_cast<SR_UTILS_NS::SizeType>(size));
        m_offset += static_cast<SR_UTILS_NS::SizeType>(size);

        return true;
    }

    bool NetworkMessageReader::ReadBytes(const uint8_t*& pData, uint32_t& size) {
        uint64_t rawSize = 0;
        if (!ReadLittleEndian(rawSize, 4)) {
            return false;
        }

        if (rawSize > m_size - m_offset) {
            m_isFailed = true;
            return false;
        }

        pData = m_pData + m_offset;
        size = static_cast<uint32_t>(rawSize);
        m_offset += static_cast<SR_UTILS_NS::SizeType>(rawSize);

        return true;
    }

    bool NetworkMessageReader::ReadLittleEndian(uint64_t& value, uint32_t bytes) {
        if (m_isFailed || bytes > m_size - m_offset) {
            m_isFailed = true;
            return false;
        }

        value = 0;
        for (uint32_t i = 0; i < bytes; ++i) {
            value |= static_cast<uint64_t>(m_pData[m_offset + i]) << (i * 8);
        }

        m_offset += bytes;

        return true;
    }
}
