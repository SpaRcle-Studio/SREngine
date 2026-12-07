//
// Created by Monika on 07.12.2026.
//

#ifndef SR_ENGINE_AUTOMATION_AUTOMATION_SERVER_H
#define SR_ENGINE_AUTOMATION_AUTOMATION_SERVER_H

#include <Engine/stdInclude.h>

#include <Utils/Network/LocalTCP.h>
#include <Utils/Types/Thread.h>

namespace SR_CORE_NS {
    struct AutomationPacket {
        uint64_t client = 0;
        SR_UTILS_NS::String body;
    };

    /// TCP на 127.0.0.1, сообщения - JSON с заголовком "Content-Length: N\r\n\r\n". Свой поток принимает
    /// клиентов и обменивается с ними, разбирает и выполняет сообщения поток движка (Automation::Update)
    class AutomationServer : public SR_UTILS_NS::NonCopyable {
    public:
        ~AutomationServer() override;

        /// port 0 - любой свободный, в port возвращается занятый
        bool Start(uint16_t& port);
        void Stop();

        void Send(uint64_t client, SR_UTILS_NS::StringView body);
        /// Пакеты клиента всегда приходят раньше его отключения: обрабатывать пакеты, затем отключения
        void TakeEvents(SR_UTILS_NS::Vector<AutomationPacket>& packets, SR_UTILS_NS::Vector<uint64_t>& disconnected);

    private:
        struct Client {
            SR_NETWORK_NS::LocalTCP::Handle socket = SR_NETWORK_NS::LocalTCP::InvalidHandle;
            uint64_t id = 0;
            SR_UTILS_NS::String incoming;
            SR_UTILS_NS::String outgoing;
            /// клиент не читает ответы: отключается в потоке сервера
            bool isOverflowed = false;
        };

        void Serve();
        void AcceptClients();
        bool FlushClient(Client& client);
        bool ReadClient(Client& client);
        /// false - нарушен формат, клиент отключается
        bool ParsePackets(Client& client);
        void CloseClient(uint64_t index);

    private:
        SR_NETWORK_NS::LocalTCP::Handle m_listener = SR_NETWORK_NS::LocalTCP::InvalidHandle;
        SR_HTYPES_NS::Thread* m_pThread = nullptr;
        std::atomic<bool> m_stop = false;

        std::mutex m_mutex;
        SR_UTILS_NS::Vector<Client> m_clients;
        SR_UTILS_NS::Vector<AutomationPacket> m_incoming;
        SR_UTILS_NS::Vector<uint64_t> m_disconnected;
        uint64_t m_nextClientId = 1;

    };
}

#endif //SR_ENGINE_AUTOMATION_AUTOMATION_SERVER_H
