//
// Created by Monika on 03.12.2026.
//

#ifndef SR_ENGINE_CORE_NETWORK_MESSAGE_STREAM_H
#define SR_ENGINE_CORE_NETWORK_MESSAGE_STREAM_H

#include <Engine/stdInclude.h>

namespace SR_CORE_NS {
    /// Двоичные служебные сообщения сессии: числа little-endian, строка - uint16 длина и байты
    class NetworkMessageWriter {
    public:
        /// Сообщение пишется в буфер с начала
        explicit NetworkMessageWriter(SR_UTILS_NS::Vector<uint8_t>& buffer);

    public:
        void WriteUInt8(uint8_t value);
        void WriteUInt32(uint32_t value);
        void WriteUInt64(uint64_t value);
        void WriteFloat(float_t value);
        void WriteDouble(double_t value);
        /// Длиннее uint16 обрезается
        void WriteString(SR_UTILS_NS::StringView value);
        void WriteBytes(const uint8_t* pData, uint32_t size);

    private:
        void WriteLittleEndian(uint64_t value, uint32_t bytes);

    private:
        SR_UTILS_NS::Vector<uint8_t>& m_buffer;

    };

    /// Чтение с проверкой границ: данные приходят из сети. После первой ошибки все чтения возвращают false
    class NetworkMessageReader {
    public:
        NetworkMessageReader(const uint8_t* pData, SR_UTILS_NS::SizeType size);

    public:
        bool ReadUInt8(uint8_t& value);
        bool ReadUInt32(uint32_t& value);
        bool ReadUInt64(uint64_t& value);
        /// Не конечные числа - ошибка
        bool ReadFloat(float_t& value);
        bool ReadDouble(double_t& value);
        /// Строка указывает в данные сообщения
        bool ReadString(SR_UTILS_NS::StringView& value);
        bool ReadBytes(const uint8_t*& pData, uint32_t& size);

        SR_NODISCARD bool IsComplete() const noexcept { return !m_isFailed && m_offset == m_size; }
        /// Сколько байт прочитано
        SR_NODISCARD SR_UTILS_NS::SizeType GetOffset() const noexcept { return m_offset; }

    private:
        bool ReadLittleEndian(uint64_t& value, uint32_t bytes);

    private:
        const uint8_t* m_pData = nullptr;
        SR_UTILS_NS::SizeType m_size = 0;
        SR_UTILS_NS::SizeType m_offset = 0;
        bool m_isFailed = false;

    };
}

#endif //SR_ENGINE_CORE_NETWORK_MESSAGE_STREAM_H
