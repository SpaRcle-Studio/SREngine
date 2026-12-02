//
// Created by Monika on 02.12.2026.
//

#ifndef SR_ENGINE_CORE_NETWORK_SESSION_H
#define SR_ENGINE_CORE_NETWORK_SESSION_H

#include <Engine/stdInclude.h>

#include <Utils/ECS/Component.h>
#include <Utils/Network/Transport.h>

namespace SR_NETWORK_NS {
    struct SocketTransportSettings;
    class LoopbackNetwork;
}

namespace SR_CORE_NS {
    SR_ENUM_NS_CLASS_T(NetworkRole, uint8_t,
        None,
        Client,
        ListenServer
    )

    /// Сетевая сессия: сервер или клиент. Модель клиент-сервер: сервер авторитетен, клиенты подключаются только
    /// к нему и общаются друг с другом через него. Сессий может быть несколько, каждая со своими соединениями.
    /// Работает, пока компонент включен
    /// @category(Network)
    class NetworkSession : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        SR_CLASS()
    public:
        void Update(float_t dt) override;
        void OnDisable() override;
        void OnDestroy() override;

        /// Сервер для удаленных игроков (TCP) и локальных (ConnectLocal с тем же портом)
        /// @method
        bool Host(uint16_t port);
        /// Сервер только для ConnectLocal, без открытого порта: одиночная игра
        /// @method
        bool HostLocal(uint16_t port);
        /// Подключение асинхронное: результат видно по IsConnected или GetDisconnectReason
        /// @method
        bool Connect(const SR_UTILS_NS::String& address, uint16_t port);
        /// Подключение к серверу этого же процесса, запущенному Host или HostLocal
        /// @method
        bool ConnectLocal(uint16_t port);
        /// @method
        void Stop();

        /// @method @evaluate
        SR_NODISCARD NetworkRole GetRole() const { return m_role; }
        /// @method @evaluate
        SR_NODISCARD bool IsServer() const { return m_role == NetworkRole::ListenServer; }
        /// @method @evaluate
        SR_NODISCARD bool IsClient() const { return m_role == NetworkRole::Client; }
        /// Клиент подключен к серверу, сервер запущен
        /// @method @evaluate
        SR_NODISCARD bool IsConnected() const;
        /// Сервер - число клиентов, клиент - 1, если подключен
        /// @method @evaluate
        SR_NODISCARD uint32_t GetPeersCount() const { return static_cast<uint32_t>(m_peers.size()); }
        /// Время до сервера и обратно в секундах, у сервера 0
        /// @method @evaluate
        SR_NODISCARD float_t GetRoundTripTime() const;
        /// Почему закончилась последняя сессия клиента, пусто - не заканчивалась
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::StringAtom GetDisconnectReason() const { return m_disconnectReason; }

        /// Клиент отправляет серверу, сервер пересылает остальным клиентам. Сервер - всем клиентам
        /// @method
        bool SendText(const SR_UTILS_NS::String& text);
        /// Принимают только клиенты
        /// @method @evaluate
        SR_NODISCARD bool HasTextMessages() const { return !m_textMessages.empty(); }
        /// Самое старое из полученных, пусто - нет сообщений
        /// @method
        SR_UTILS_NS::String PopTextMessage();

    private:
        bool StartServer(uint16_t port, bool allowRemote);
        /// Забирает транспорт во владение, при ошибке удаляет
        bool StartClient(SR_NETWORK_NS::ITransport* pTransport, SR_UTILS_NS::StringView address, uint16_t port);
        SR_NODISCARD SR_NETWORK_NS::SocketTransportSettings GetSocketSettings() const;
        SR_NODISCARD static SR_NETWORK_NS::LoopbackNetwork& GetLocalNetwork();

        void HandleEvent(SR_NETWORK_NS::TransportEvent& event);
        void HandleMessage(SR_NETWORK_NS::TransportEvent& event);
        void RemovePeer(SR_NETWORK_NS::ConnectionId connection);
        void SendToPeers(const SR_UTILS_NS::Vector<uint8_t>& message, SR_NETWORK_NS::ConnectionId except);

    private:
        /// @property @tooltip(Стороны с разной версией не подключаются друг к другу. Применяется при следующем Host или Connect)
        uint32_t m_applicationVersion = 0;

        NetworkRole m_role = NetworkRole::None;
        SR_NETWORK_NS::ITransport* m_pTransport = nullptr;

        SR_NETWORK_NS::ConnectionId m_serverConnection = SR_NETWORK_NS::INVALID_CONNECTION_ID;
        SR_UTILS_NS::Vector<SR_NETWORK_NS::ConnectionId> m_peers;

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> m_events;
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> m_textMessages;
        SR_UTILS_NS::Vector<uint8_t> m_sendBuffer;

        SR_UTILS_NS::StringAtom m_disconnectReason;

    };
}

#endif //SR_ENGINE_CORE_NETWORK_SESSION_H
