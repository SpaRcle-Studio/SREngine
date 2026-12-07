//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationServer.h>

namespace SR_CORE_NS {
    static constexpr uint64_t AUTOMATION_MAX_HEADER_SIZE = 4096;
    static constexpr uint64_t AUTOMATION_MAX_BODY_SIZE = 16 * 1024 * 1024;
    static constexpr uint64_t AUTOMATION_MAX_OUTGOING_SIZE = 64 * 1024 * 1024;

    AutomationServer::~AutomationServer() {
        Stop();
    }

    bool AutomationServer::Start(uint16_t& port) {
        SR_TRACY_ZONE;

    #if !defined(SR_THREADS_ALLOWED)
        SR_WARN("AutomationServer::Start() : automation requires native threads!");
        return false;
    #else
        m_listener = SR_NETWORK_NS::LocalTCP::Listen(port);
        if (m_listener == SR_NETWORK_NS::LocalTCP::InvalidHandle) {
            SR_ERROR("AutomationServer::Start() : cannot listen on 127.0.0.1:{}!", port);
            return false;
        }

        m_stop = false;
        const bool result = SR_HTYPES_NS::Thread::Factory::Instance().Create(m_pThread, [this]() {
            Serve();
            return false;
        });

        if (!result || !m_pThread) {
            SR_ERROR("AutomationServer::Start() : failed to create the server thread!");
            Stop();
            return false;
        }

        m_pThread->SetName("Automation");
        return true;
    #endif
    }

    void AutomationServer::Stop() {
        m_stop = true;

        if (m_pThread) {
            m_pThread->Join();
            m_pThread->Free();
            m_pThread = nullptr;
        }

        if (m_listener != SR_NETWORK_NS::LocalTCP::InvalidHandle) {
            SR_NETWORK_NS::LocalTCP::CloseListener(m_listener);
            m_listener = SR_NETWORK_NS::LocalTCP::InvalidHandle;
        }
    }

    void AutomationServer::Send(uint64_t client, SR_UTILS_NS::StringView body) {
        std::lock_guard lock(m_mutex);

        for (auto&& connected : m_clients) {
            if (connected.id != client) {
                continue;
            }

            if (connected.outgoing.size() + body.size() > AUTOMATION_MAX_OUTGOING_SIZE) {
                connected.isOverflowed = true;
                return;
            }

            connected.outgoing += "Content-Length: {}\r\n\r\n"_format(body.size());
            connected.outgoing += body;
            return;
        }
    }

    void AutomationServer::TakeEvents(SR_UTILS_NS::Vector<AutomationPacket>& packets, SR_UTILS_NS::Vector<uint64_t>& disconnected) {
        std::lock_guard lock(m_mutex);
        packets.swap(m_incoming);
        m_incoming.clear();
        disconnected.swap(m_disconnected);
        m_disconnected.clear();
    }

    void AutomationServer::Serve() {
        m_pThread->Synchronize();

        while (!m_stop) {
            AcceptClients();

            for (uint64_t i = 0; i < m_clients.size(); ) {
                auto&& client = m_clients[i];
                if (FlushClient(client) && ReadClient(client)) {
                    ++i;
                    continue;
                }

                CloseClient(i);
            }

            /// Ожидание нового клиента заодно служит паузой цикла
            SR_MAYBE_UNUSED const auto readable = SR_NETWORK_NS::LocalTCP::WaitReadable(m_listener, 2);
        }

        while (!m_clients.empty()) {
            CloseClient(m_clients.size() - 1);
        }
    }

    void AutomationServer::AcceptClients() {
        while (!m_stop && SR_NETWORK_NS::LocalTCP::WaitReadable(m_listener, 0) > 0) {
            const auto socket = SR_NETWORK_NS::LocalTCP::Accept(m_listener);
            if (socket == SR_NETWORK_NS::LocalTCP::InvalidHandle) {
                return;
            }

            std::lock_guard lock(m_mutex);
            Client client;
            client.socket = socket;
            client.id = m_nextClientId++;
            m_clients.emplace_back(std::move(client));
        }
    }

    /// Отправка блокируется не дольше таймаута сокета (LocalTCP): клиент, который столько не читает, отключается
    bool AutomationServer::FlushClient(Client& client) {
        SR_UTILS_NS::String outgoing;
        {
            std::lock_guard lock(m_mutex);
            if (client.isOverflowed) {
                return false;
            }
            outgoing = std::move(client.outgoing);
            client.outgoing.clear();
        }

        uint64_t offset = 0;
        while (offset < outgoing.size() && !m_stop) {
            const auto count = SR_NETWORK_NS::LocalTCP::Send(client.socket, outgoing.data() + offset,
                static_cast<uint32_t>(SR_MIN(outgoing.size() - offset, 65536)));
            if (count <= 0) {
                return false;
            }
            offset += static_cast<uint64_t>(count);
        }

        return true;
    }

    bool AutomationServer::ReadClient(Client& client) {
        char buffer[16384];

        while (!m_stop) {
            const auto readable = SR_NETWORK_NS::LocalTCP::WaitReadable(client.socket, 0);
            if (readable < 0) {
                return false;
            }

            if (readable == 0) {
                return true;
            }

            const auto count = SR_NETWORK_NS::LocalTCP::Receive(client.socket, buffer, sizeof(buffer));
            if (count <= 0) {
                return false;
            }

            client.incoming.append(buffer, static_cast<uint64_t>(count));

            if (!ParsePackets(client)) {
                return false;
            }
        }

        return true;
    }

    bool AutomationServer::ParsePackets(Client& client) {
        auto&& incoming = client.incoming;

        while (!incoming.empty()) {
            const auto headerEnd = incoming.find("\r\n\r\n");
            if (headerEnd == SR_UTILS_NS::String::npos) {
                return incoming.size() <= AUTOMATION_MAX_HEADER_SIZE;
            }

            if (headerEnd > AUTOMATION_MAX_HEADER_SIZE) {
                return false;
            }

            uint64_t length = 0;
            bool hasLength = false;
            uint64_t line = 0;
            while (line < headerEnd) {
                auto next = incoming.find("\r\n", line);
                if (next == SR_UTILS_NS::String::npos || next > headerEnd) {
                    next = headerEnd;
                }

                const SR_UTILS_NS::StringView header(incoming.data() + line, next - line);
                static constexpr SR_UTILS_NS::StringView prefix = "Content-Length:";
                if (header.size() > prefix.size() && header.substr(0, prefix.size()) == prefix) {
                    if (hasLength) {
                        return false;
                    }

                    hasLength = true;
                    for (uint64_t i = prefix.size(); i < header.size(); ++i) {
                        const char symbol = header[i];
                        if (symbol == ' ') {
                            continue;
                        }

                        if (symbol < '0' || symbol > '9' || length > AUTOMATION_MAX_BODY_SIZE) {
                            return false;
                        }

                        length = length * 10 + static_cast<uint64_t>(symbol - '0');
                    }
                }

                line = next + 2;
            }

            if (!hasLength || length == 0 || length > AUTOMATION_MAX_BODY_SIZE) {
                return false;
            }

            if (incoming.size() < headerEnd + 4 + length) {
                return true;
            }

            AutomationPacket packet;
            packet.client = client.id;
            packet.body = incoming.substr(headerEnd + 4, length);
            incoming.erase(0, headerEnd + 4 + length);

            std::lock_guard lock(m_mutex);
            m_incoming.emplace_back(std::move(packet));
        }

        return true;
    }

    void AutomationServer::CloseClient(uint64_t index) {
        std::lock_guard lock(m_mutex);
        SR_NETWORK_NS::LocalTCP::Close(m_clients[index].socket);
        m_disconnected.emplace_back(m_clients[index].id);
        m_clients.erase(m_clients.begin() + static_cast<int64_t>(index));
    }
}
