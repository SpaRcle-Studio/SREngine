//
// Created by Monika on 02.12.2026.
//

#include <Engine/Network/NetworkSession.h>

#include <Utils/Network/CompositeTransport.h>
#include <Utils/Network/LoopbackTransport.h>
#include <Utils/Network/SocketTransport.h>

#include <Codegen/NetworkSession.generated.hpp>

namespace SR_CORE_NS {
    /// Первый байт сообщения сессии
    enum class SessionMessageType : uint8_t {
        Text = 1
    };

    static constexpr SR_UTILS_NS::SizeType MAX_TEXT_SIZE = 4096;

    void NetworkSession::Update(float_t dt) {
        SR_TRACY_ZONE;

        if (m_pTransport) {
            m_pTransport->Poll(m_events);

            for (auto&& event : m_events) {
                /// Предыдущее событие могло остановить сессию, остальные уже не нужны
                if (!m_pTransport) {
                    break;
                }

                HandleEvent(event);
            }

            m_events.clear();
        }

        Super::Update(dt);
    }

    void NetworkSession::OnDisable() {
        Stop();
        Super::OnDisable();
    }

    void NetworkSession::OnDestroy() {
        Stop();
        Super::OnDestroy();
    }

    bool NetworkSession::Host(uint16_t port) {
        return StartServer(port, true);
    }

    bool NetworkSession::HostLocal(uint16_t port) {
        return StartServer(port, false);
    }

    bool NetworkSession::Connect(const SR_UTILS_NS::String& address, uint16_t port) {
        if (m_role != NetworkRole::None) {
            SR_ERROR("NetworkSession::Connect() : the session is already running!");
            return false;
        }

        SR_LOG("NetworkSession::Connect() : connecting to {}:{}", address, port);

        return StartClient(new SR_NETWORK_NS::SocketTransport(GetSocketSettings()), address.ToStringView(), port);
    }

    bool NetworkSession::ConnectLocal(uint16_t port) {
        if (m_role != NetworkRole::None) {
            SR_ERROR("NetworkSession::ConnectLocal() : the session is already running!");
            return false;
        }

        SR_LOG("NetworkSession::ConnectLocal() : connecting to the local server on port {}", port);

        return StartClient(new SR_NETWORK_NS::LoopbackTransport(&GetLocalNetwork()), SR_UTILS_NS::StringView(), port);
    }

    bool NetworkSession::StartServer(uint16_t port, bool allowRemote) {
        if (m_role != NetworkRole::None) {
            SR_ERROR("NetworkSession::StartServer() : the session is already running!");
            return false;
        }

        auto&& pTransport = new SR_NETWORK_NS::CompositeTransport();
        pTransport->AddTransport(new SR_NETWORK_NS::LoopbackTransport(&GetLocalNetwork()));

        if (allowRemote) {
            pTransport->AddTransport(new SR_NETWORK_NS::SocketTransport(GetSocketSettings()));
        }

        if (!pTransport->Listen(port)) {
            delete pTransport;
            return false;
        }

        m_pTransport = pTransport;
        m_role = NetworkRole::ListenServer;
        m_disconnectReason = SR_UTILS_NS::StringAtom();

        SR_LOG("NetworkSession::StartServer() : hosting on port {}{}", port, allowRemote ? "" : " (local only)");

        return true;
    }

    bool NetworkSession::StartClient(SR_NETWORK_NS::ITransport* pTransport, SR_UTILS_NS::StringView address, uint16_t port) {
        const SR_NETWORK_NS::ConnectionId connection = pTransport->Connect(address, port);
        if (connection == SR_NETWORK_NS::INVALID_CONNECTION_ID) {
            delete pTransport;
            return false;
        }

        m_pTransport = pTransport;
        m_serverConnection = connection;
        m_role = NetworkRole::Client;
        m_disconnectReason = SR_UTILS_NS::StringAtom();

        return true;
    }

    SR_NETWORK_NS::SocketTransportSettings NetworkSession::GetSocketSettings() const {
        SR_NETWORK_NS::SocketTransportSettings settings;
        settings.applicationVersion = m_applicationVersion;
        return settings;
    }

    SR_NETWORK_NS::LoopbackNetwork& NetworkSession::GetLocalNetwork() {
        /// Одна на процесс: локальные клиенты находят сервер по номеру порта
        static SR_NETWORK_NS::LoopbackNetwork network;
        return network;
    }

    void NetworkSession::Stop() {
        if (m_role == NetworkRole::None) {
            return;
        }

        SR_LOG("NetworkSession::Stop() : the session is stopped");

        SR_SAFE_DELETE_PTR(m_pTransport);

        m_role = NetworkRole::None;
        m_serverConnection = SR_NETWORK_NS::INVALID_CONNECTION_ID;
        m_peers.clear();
        m_textMessages.clear();
    }

    bool NetworkSession::IsConnected() const {
        if (m_role == NetworkRole::ListenServer) {
            return true;
        }

        return m_role == NetworkRole::Client && !m_peers.empty();
    }

    float_t NetworkSession::GetRoundTripTime() const {
        if (m_role != NetworkRole::Client || !m_pTransport) {
            return 0.f;
        }

        return m_pTransport->GetRoundTripTime(m_serverConnection);
    }

    bool NetworkSession::SendText(const SR_UTILS_NS::String& text) {
        if (!IsConnected()) {
            return false;
        }

        if (text.size() > MAX_TEXT_SIZE) {
            SR_ERROR("NetworkSession::SendText() : the text is longer than {} bytes!", MAX_TEXT_SIZE);
            return false;
        }

        m_sendBuffer.resize(text.size() + 1);
        m_sendBuffer[0] = static_cast<uint8_t>(SessionMessageType::Text);

        if (!text.empty()) {
            memcpy(m_sendBuffer.data() + 1, text.data(), text.size());
        }

        SendToPeers(m_sendBuffer, SR_NETWORK_NS::INVALID_CONNECTION_ID);

        return true;
    }

    SR_UTILS_NS::String NetworkSession::PopTextMessage() {
        if (m_textMessages.empty()) {
            return SR_UTILS_NS::String();
        }

        SR_UTILS_NS::String text = std::move(m_textMessages[0]);
        m_textMessages.erase(m_textMessages.begin());

        return text;
    }

    void NetworkSession::HandleEvent(SR_NETWORK_NS::TransportEvent& event) {
        switch (event.type) {
            case SR_NETWORK_NS::TransportEventType::Connected:
                m_peers.emplace_back(event.connection);
                SR_LOG("NetworkSession::HandleEvent() : connection {} is established", event.connection);
                break;
            case SR_NETWORK_NS::TransportEventType::Disconnected: {
                const SR_UTILS_NS::StringAtom reason = SR_UTILS_NS::EnumReflector::ToStringAtom(event.reason);
                SR_LOG("NetworkSession::HandleEvent() : connection {} is closed: {}", event.connection, reason.c_str());

                RemovePeer(event.connection);

                /// Клиент без сервера - сессия закончилась
                if (m_role == NetworkRole::Client) {
                    Stop();
                    m_disconnectReason = reason;
                }
                break;
            }
            case SR_NETWORK_NS::TransportEventType::Message:
                HandleMessage(event);
                break;
            default:
                break;
        }
    }

    void NetworkSession::HandleMessage(SR_NETWORK_NS::TransportEvent& event) {
        auto&& data = event.data;

        const bool isText = !data.empty() && data[0] == static_cast<uint8_t>(SessionMessageType::Text) && data.size() - 1 <= MAX_TEXT_SIZE;

        /// От клиента принимается только известное, остальное считается порчей протокола
        if (!isText) {
            SR_WARN("NetworkSession::HandleMessage() : connection {} sent an invalid message", event.connection);

            if (m_role == NetworkRole::ListenServer) {
                m_pTransport->Disconnect(event.connection);
                RemovePeer(event.connection);
            }
            return;
        }

        /// Сервер только пересылает: его игрок - такой же клиент и получит сообщение через свое соединение
        if (m_role == NetworkRole::ListenServer) {
            SendToPeers(data, event.connection);
            return;
        }

        const auto pText = reinterpret_cast<const char*>(data.data() + 1);
        m_textMessages.emplace_back(SR_UTILS_NS::String(SR_UTILS_NS::StringView(pText, data.size() - 1)));
    }

    void NetworkSession::RemovePeer(SR_NETWORK_NS::ConnectionId connection) {
        for (auto&& pIt = m_peers.begin(); pIt != m_peers.end(); ++pIt) {
            if (*pIt == connection) {
                m_peers.erase(pIt);
                return;
            }
        }
    }

    void NetworkSession::SendToPeers(const SR_UTILS_NS::Vector<uint8_t>& message, SR_NETWORK_NS::ConnectionId except) {
        const auto size = static_cast<uint32_t>(message.size());

        for (auto&& connection : m_peers) {
            if (connection != except) {
                m_pTransport->Send(connection, SR_NETWORK_NS::NetworkChannel::Reliable, message.data(), size);
            }
        }
    }
}
