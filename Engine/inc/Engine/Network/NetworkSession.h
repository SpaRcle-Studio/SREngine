//
// Created by Monika on 02.12.2026.
//

#ifndef SR_ENGINE_CORE_NETWORK_SESSION_H
#define SR_ENGINE_CORE_NETWORK_SESSION_H

#include <Engine/stdInclude.h>

#include <Utils/ECS/Component.h>
#include <Utils/Network/Transport.h>
#include <Utils/Serialization/SerializedValue.h>

namespace SR_NETWORK_NS {
    struct SocketTransportSettings;
    class LoopbackNetwork;
}

namespace SR_CORE_NS {
    class NetworkObject;
    class NetworkMessageReader;
    struct NetworkPose;

    SR_ENUM_NS_CLASS_T(NetworkRole, uint8_t,
        None,
        Client,
        ListenServer
    )

    /// Сетевая сессия: сервер или клиент. Модель клиент-сервер: сервер авторитетен, клиенты подключаются только
    /// к нему и общаются друг с другом через него. Сессий может быть несколько, каждая со своими соединениями.
    /// Работает, пока компонент включен.
    /// Сессия реплицирует объекты своей сцены (NetworkObject): клиент объявляет свои объекты и отправляет их состояние,
    /// сервер создает у себя и пересылает остальным, новому игроку - все существующие. У хоста сервер и его клиент
    /// в одной сцене: объект, который уже есть в сцене, второй раз не создается.
    /// Подключаются только стороны с одинаковыми версиями движка (формат сессии) и игры (ProjectSettings::networkVersion)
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
        /// Номер игрока этого клиента, выдает сервер после подключения. 0 - еще не выдан или это сервер
        /// @method @evaluate
        SR_NODISCARD uint32_t GetLocalPlayer() const { return m_localPlayer; }

        /// Клиент отправляет серверу, сервер - всем клиентам. Сервер сам ничего не пересылает: что и кому разослать
        /// дальше, решает тот, кто разбирает сообщения (SendToOthers)
        /// @method
        bool Send(const SR_UTILS_NS::SerializedValue& message);
        /// Только сервер
        /// @method
        bool SendTo(uint32_t connection, const SR_UTILS_NS::SerializedValue& message);
        /// Только сервер: всем клиентам, кроме одного
        /// @method
        bool SendToOthers(uint32_t exceptConnection, const SR_UTILS_NS::SerializedValue& message);
        /// Самое старое из полученных сообщений, false - сообщений нет
        /// @method
        bool Receive(SR_UTILS_NS::SerializedValue& message);
        /// Соединение, от которого пришло сообщение последнего Receive. У клиента это сервер
        /// @method @evaluate
        SR_NODISCARD uint32_t GetMessageSender() const { return m_messageSender; }

    private:
        struct ReceivedMessage {
            SR_NETWORK_NS::ConnectionId sender = SR_NETWORK_NS::INVALID_CONNECTION_ID;
            SR_UTILS_NS::Vector<uint8_t> data;
        };

        /// Объект сцены, а не компонент: компонент из префаба до PostLoad не знает свой объект
        struct SpawnedObject {
            uint64_t networkId = 0;
            SR_HTYPES_NS::Ref<SR_UTILS_NS::SceneObject> pSceneObject;
        };

    private:
        bool StartServer(uint16_t port, bool allowRemote);
        /// Забирает транспорт во владение, при ошибке удаляет
        bool StartClient(SR_NETWORK_NS::ITransport* pTransport, SR_UTILS_NS::StringView address, uint16_t port);
        SR_NODISCARD static SR_NETWORK_NS::SocketTransportSettings GetSocketSettings();
        SR_NODISCARD static uint32_t GetGameNetworkVersion();
        SR_NODISCARD static SR_NETWORK_NS::LoopbackNetwork& GetLocalNetwork();

        void RegisterSession();
        void UnregisterSession();

        void HandleEvent(SR_NETWORK_NS::TransportEvent& event);
        void HandleMessage(SR_NETWORK_NS::TransportEvent& event);
        void ReceiveData(SR_NETWORK_NS::TransportEvent& event);
        bool HandleWelcome(NetworkMessageReader& reader);
        bool HandleSpawn(SR_NETWORK_NS::TransportEvent& event, NetworkMessageReader& reader);
        bool HandleDespawn(NetworkMessageReader& reader);
        bool HandleState(SR_NETWORK_NS::TransportEvent& event, NetworkMessageReader& reader);
        /// Испорченное сообщение или нарушение протокола: сервер отключает клиента
        void RejectMessage(SR_NETWORK_NS::ConnectionId connection);

        void RemovePeer(SR_NETWORK_NS::ConnectionId connection);
        SR_NODISCARD bool HasPeer(SR_NETWORK_NS::ConnectionId connection) const;
        /// INVALID_CONNECTION_ID в target - всем, кроме except
        bool SendData(SR_NETWORK_NS::ConnectionId target, SR_NETWORK_NS::ConnectionId except, const SR_UTILS_NS::SerializedValue& message);
        bool SendRaw(SR_NETWORK_NS::ConnectionId target, SR_NETWORK_NS::ConnectionId except, const uint8_t* pData, SR_UTILS_NS::SizeType size);

        /// Клиент: объявляет новые свои объекты, отправляет состояние своих
        void UpdateOwnObjects(float_t dt);
        void SendWelcome(SR_NETWORK_NS::ConnectionId connection);
        void SendExistingObjects(SR_NETWORK_NS::ConnectionId connection);
        /// Сообщение Spawn в m_sendBuffer
        bool WriteSpawn(const NetworkObject* pObject);
        void SendState(NetworkObject* pObject);
        /// Сервер: объекты ушедшего игрока удаляются у всех
        void DespawnPlayerObjects(uint32_t player);

        NetworkObject* SpawnObject(uint64_t networkId, uint32_t owner, SR_UTILS_NS::StringView prefab, const NetworkPose& pose);
        /// Удаляет только объекты, созданные этой сессией
        void DestroyObject(uint64_t networkId);
        /// Конец сессии: созданные ею объекты удаляются, свои снова не в сети
        void ReleaseObjects();

    private:
        NetworkRole m_role = NetworkRole::None;
        SR_NETWORK_NS::ITransport* m_pTransport = nullptr;

        SR_NETWORK_NS::ConnectionId m_serverConnection = SR_NETWORK_NS::INVALID_CONNECTION_ID;
        SR_UTILS_NS::Vector<SR_NETWORK_NS::ConnectionId> m_peers;

        SR_UTILS_NS::Vector<SR_NETWORK_NS::TransportEvent> m_events;
        SR_UTILS_NS::Vector<ReceivedMessage> m_received;
        SR_UTILS_NS::Vector<uint8_t> m_sendBuffer;
        SR_NETWORK_NS::ConnectionId m_messageSender = SR_NETWORK_NS::INVALID_CONNECTION_ID;

        SR_UTILS_NS::StringAtom m_disconnectReason;

        SR_WORLD_NS::Scene* m_pRegisteredScene = nullptr;
        uint32_t m_localPlayer = 0;
        /// Младшая часть сетевых ID своих объектов, старшая - номер игрока
        uint32_t m_nextObjectIndex = 0;
        SR_UTILS_NS::Vector<SpawnedObject> m_spawnedObjects;

    };
}

#endif //SR_ENGINE_CORE_NETWORK_SESSION_H
