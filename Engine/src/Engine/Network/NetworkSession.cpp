//
// Created by Monika on 02.12.2026.
//

#include <Engine/Network/NetworkSession.h>
#include <Engine/Network/NetworkObject.h>
#include <Engine/Network/NetworkMessageStream.h>
#include <Engine/Settings/ProjectSettings.h>

#include <Utils/ECS/GameObject.h>
#include <Utils/ECS/Transform.h>
#include <Utils/FileSystem/VFS.h>
#include <Utils/Network/CompositeTransport.h>
#include <Utils/Network/LoopbackTransport.h>
#include <Utils/Network/SocketTransport.h>
#include <Utils/Types/GameClock.h>
#include <Utils/World/Scene.h>

#include <Codegen/NetworkSession.generated.hpp>

namespace SR_CORE_NS {
    /// Формат сообщений сессии и репликации. Входит в версию рукопожатия вместе с версией игры
    static constexpr uint32_t SESSION_PROTOCOL_VERSION = 5;

    /// Первый байт сообщения сессии
    enum class SessionMessageType : uint8_t {
        Data = 1,
        /// Сервер клиенту: номер игрока
        Welcome = 2,
        /// Сетевой ID, владелец, префаб, флаги (SpawnFlags), положение
        Spawn = 3,
        /// Сервер клиентам: объект удален
        Despawn = 4,
        /// Владелец остальным через сервер: номер состояния, положение
        State = 5,
        /// Сервер клиентам: игровое время, его скорость и пауза
        Clock = 6,
        /// Сервер новому клиенту: sceneId и владельцы объектов сцены - проверка, что сцены совпадают
        SceneObjects = 7,
        /// Сервер клиентам: сетевой ID, новый владелец
        Owner = 8,
        /// Толчок чужого объекта: сетевой ID, система отсчета, скорость, до которой разогнать. Клиент серверу, сервер владельцу
        Push = 9
    };

    enum SpawnFlags : uint8_t {
        SPAWN_FLAG_OBSERVER = 1 << 0
    };

    /// Зоны пересчитываются реже кадра: владение меняется только при переходах между клетками
    static constexpr float_t ZONE_UPDATE_INTERVAL = 0.25f;

    /// Сообщения копятся, пока их никто не забирает Receive; старые сверх предела выбрасываются
    static constexpr SR_UTILS_NS::SizeType MAX_RECEIVED_MESSAGES = 4096;

    /// Часы рассылаются при изменении скорости или паузы и с этим периодом (секунды) - против накопления расхождения
    static constexpr float_t CLOCK_SYNC_INTERVAL = 2.f;
    /// Расхождение часов клиента меньше этого (секунды реального времени) не исправляется: скачок времени заметен
    static constexpr double_t CLOCK_TOLERANCE = 0.1;

    void NetworkSession::Update(float_t dt) {
        SR_TRACY_ZONE;

        /// До разбора сообщений: состояния объектов сцены находят их по сетевому ID
        if (m_role != NetworkRole::None) {
            AttachSceneObjects();
        }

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

        if (m_role == NetworkRole::Client && m_localPlayer != 0) {
            UpdateOwnObjects(dt);
        }

        if (m_role == NetworkRole::ListenServer) {
            UpdateZones(dt);
            UpdateServerObjects(dt);
            UpdateClockSync(dt);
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
        RegisterSession();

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
        RegisterSession();

        return true;
    }

    SR_NETWORK_NS::SocketTransportSettings NetworkSession::GetSocketSettings() {
        SR_NETWORK_NS::SocketTransportSettings settings;
        settings.applicationVersion = (static_cast<uint64_t>(SESSION_PROTOCOL_VERSION) << 32) | GetGameNetworkVersion();
        return settings;
    }

    uint32_t NetworkSession::GetGameNetworkVersion() {
        if (!SR_UTILS_NS::VFS::Instance().IsExists(".srproject")) {
            return 0;
        }

        auto&& pSettings = CoreResLoader::Load<ProjectSettings>(".srproject");
        return pSettings ? pSettings->networkVersion : 0;
    }

    SR_NETWORK_NS::LoopbackNetwork& NetworkSession::GetLocalNetwork() {
        /// Одна на процесс: локальные клиенты находят сервер по номеру порта
        static SR_NETWORK_NS::LoopbackNetwork network;
        return network;
    }

    void NetworkSession::RegisterSession() {
        if (m_pRegisteredScene) {
            return;
        }

        auto&& pScene = TryGetScene();
        if (!pScene) {
            return;
        }

        pScene->RegisterActiveComponent(this);
        m_pRegisteredScene = pScene;
    }

    void NetworkSession::UnregisterSession() {
        if (!m_pRegisteredScene) {
            return;
        }

        m_pRegisteredScene->UnregisterActiveComponent(this);
        m_pRegisteredScene = nullptr;
    }

    void NetworkSession::Stop() {
        if (m_role == NetworkRole::None) {
            return;
        }

        SR_LOG("NetworkSession::Stop() : the session is stopped");

        ReleaseObjects();
        UnregisterSession();

        SR_SAFE_DELETE_PTR(m_pTransport);

        m_role = NetworkRole::None;
        m_serverConnection = SR_NETWORK_NS::INVALID_CONNECTION_ID;
        m_peers.clear();
        m_received.clear();
        m_messageSender = SR_NETWORK_NS::INVALID_CONNECTION_ID;
        m_localPlayer = 0;
        m_nextObjectIndex = 0;
        m_clockSyncTimer = 0.f;
        m_sentTimeScale = -1.f;
        m_sentPaused = false;
        m_zoneTimer = 0.f;
        m_zoneObjects.clear();
        m_zoneObservers.clear();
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

    bool NetworkSession::Send(const SR_UTILS_NS::SerializedValue& message) {
        if (m_role == NetworkRole::Client) {
            return SendData(m_serverConnection, SR_NETWORK_NS::INVALID_CONNECTION_ID, message);
        }

        return SendData(SR_NETWORK_NS::INVALID_CONNECTION_ID, SR_NETWORK_NS::INVALID_CONNECTION_ID, message);
    }

    bool NetworkSession::SendTo(uint32_t connection, const SR_UTILS_NS::SerializedValue& message) {
        if (m_role != NetworkRole::ListenServer) {
            SR_ERROR("NetworkSession::SendTo() : only the server sends to a chosen connection!");
            return false;
        }

        if (!HasPeer(connection)) {
            return false;
        }

        return SendData(connection, SR_NETWORK_NS::INVALID_CONNECTION_ID, message);
    }

    bool NetworkSession::SendToOthers(uint32_t exceptConnection, const SR_UTILS_NS::SerializedValue& message) {
        if (m_role != NetworkRole::ListenServer) {
            SR_ERROR("NetworkSession::SendToOthers() : only the server sends to other connections!");
            return false;
        }

        return SendData(SR_NETWORK_NS::INVALID_CONNECTION_ID, exceptConnection, message);
    }

    bool NetworkSession::Receive(SR_UTILS_NS::SerializedValue& message) {
        if (m_received.empty()) {
            return false;
        }

        auto&& received = m_received[0];
        message.GetData() = std::move(received.data);
        m_messageSender = received.sender;
        m_received.erase(m_received.begin());

        return true;
    }

    bool NetworkSession::SendData(SR_NETWORK_NS::ConnectionId target, SR_NETWORK_NS::ConnectionId except, const SR_UTILS_NS::SerializedValue& message) {
        if (!IsConnected() || message.IsEmpty()) {
            return false;
        }

        auto&& data = message.GetData();
        m_sendBuffer.resize(data.size() + 1);
        m_sendBuffer[0] = static_cast<uint8_t>(SessionMessageType::Data);
        memcpy(m_sendBuffer.data() + 1, data.data(), data.size());

        return SendRaw(target, except, m_sendBuffer.data(), m_sendBuffer.size());
    }

    bool NetworkSession::SendRaw(SR_NETWORK_NS::ConnectionId target, SR_NETWORK_NS::ConnectionId except, const uint8_t* pData, SR_UTILS_NS::SizeType size) {
        if (!m_pTransport) {
            return false;
        }

        const auto messageSize = static_cast<uint32_t>(size);

        if (target != SR_NETWORK_NS::INVALID_CONNECTION_ID) {
            return m_pTransport->Send(target, SR_NETWORK_NS::NetworkChannel::Reliable, pData, messageSize);
        }

        for (auto&& connection : m_peers) {
            if (connection != except) {
                m_pTransport->Send(connection, SR_NETWORK_NS::NetworkChannel::Reliable, pData, messageSize);
            }
        }

        return true;
    }

    void NetworkSession::HandleEvent(SR_NETWORK_NS::TransportEvent& event) {
        switch (event.type) {
            case SR_NETWORK_NS::TransportEventType::Connected:
                m_peers.emplace_back(event.connection);
                SR_LOG("NetworkSession::HandleEvent() : connection {} is established", event.connection);

                if (m_role == NetworkRole::ListenServer) {
                    SendWelcome(event.connection);
                    SendClock(event.connection);
                    SendSceneObjects(event.connection);
                    SendExistingObjects(event.connection);
                }
                break;
            case SR_NETWORK_NS::TransportEventType::Disconnected: {
                const SR_UTILS_NS::StringAtom reason = SR_UTILS_NS::EnumReflector::ToStringAtom(event.reason);
                SR_LOG("NetworkSession::HandleEvent() : connection {} is closed: {}", event.connection, reason.c_str());

                RemovePeer(event.connection);

                if (m_role == NetworkRole::ListenServer) {
                    DespawnPlayerObjects(event.connection);
                }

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
        if (data.empty()) {
            RejectMessage(event.connection);
            return;
        }

        NetworkMessageReader reader(data.data() + 1, data.size() - 1);
        bool isValid = false;

        switch (static_cast<SessionMessageType>(data[0])) {
            case SessionMessageType::Data:
                isValid = data.size() > 1;
                if (isValid) {
                    ReceiveData(event);
                }
                break;
            case SessionMessageType::Welcome:
                isValid = m_role == NetworkRole::Client && HandleWelcome(reader);
                break;
            case SessionMessageType::Spawn:
                isValid = HandleSpawn(event, reader);
                break;
            case SessionMessageType::Despawn:
                isValid = m_role == NetworkRole::Client && HandleDespawn(reader);
                break;
            case SessionMessageType::State:
                isValid = HandleState(event, reader);
                break;
            case SessionMessageType::Clock:
                isValid = m_role == NetworkRole::Client && HandleClock(reader);
                break;
            case SessionMessageType::SceneObjects:
                isValid = m_role == NetworkRole::Client && HandleSceneObjects(reader);
                break;
            case SessionMessageType::Owner:
                isValid = m_role == NetworkRole::Client && HandleOwner(reader);
                break;
            case SessionMessageType::Push:
                isValid = HandlePush(event, reader);
                break;
            default:
                break;
        }

        if (!isValid) {
            RejectMessage(event.connection);
        }
    }

    void NetworkSession::RejectMessage(SR_NETWORK_NS::ConnectionId connection) {
        /// Порча протокола или другая версия: соединение с таким клиентом не продолжаем
        SR_WARN("NetworkSession::RejectMessage() : connection {} sent an invalid message", connection);

        if (m_role != NetworkRole::ListenServer) {
            return;
        }

        m_pTransport->Disconnect(connection);
        RemovePeer(connection);
        DespawnPlayerObjects(connection);
    }

    void NetworkSession::ReceiveData(SR_NETWORK_NS::TransportEvent& event) {
        auto&& data = event.data;

        if (m_received.size() >= MAX_RECEIVED_MESSAGES) {
            SR_WARN("NetworkSession::ReceiveData() : {} messages are not received, the oldest is dropped", m_received.size());
            m_received.erase(m_received.begin());
        }

        auto&& received = m_received.emplace_back();
        received.sender = event.connection;
        received.data.resize(data.size() - 1);
        memcpy(received.data.data(), data.data() + 1, data.size() - 1);
    }

    bool NetworkSession::HandleWelcome(NetworkMessageReader& reader) {
        uint32_t player = 0;
        if (!reader.ReadUInt32(player) || !reader.IsComplete() || player == 0) {
            return false;
        }

        m_localPlayer = player;
        SR_LOG("NetworkSession::HandleWelcome() : joined as player {}", player);

        return true;
    }

    bool NetworkSession::HandleSpawn(SR_NETWORK_NS::TransportEvent& event, NetworkMessageReader& reader) {
        uint64_t networkId = 0;
        uint32_t owner = 0;
        SR_UTILS_NS::StringView prefab;
        uint8_t flags = 0;
        NetworkPose pose;

        const bool isRead = reader.ReadUInt64(networkId)
            && reader.ReadUInt32(owner)
            && reader.ReadString(prefab)
            && reader.ReadUInt8(flags)
            && NetworkObject::ReadPose(reader, pose)
            && reader.IsComplete();

        if (!isRead || networkId == 0 || owner == 0 || prefab.empty()) {
            return false;
        }

        /// Клиент объявляет только свои объекты: владелец - он сам, ID - из его номера игрока
        if (m_role == NetworkRole::ListenServer && (owner != event.connection || (networkId >> 32) != owner)) {
            return false;
        }

        if (!NetworkObject::Find(TryGetScene(), networkId)) {
            if (auto&& pObject = SpawnObject(networkId, owner, prefab, pose)) {
                pObject->SetObserver((flags & SPAWN_FLAG_OBSERVER) != 0);
            }
        }

        if (m_role == NetworkRole::ListenServer) {
            SendRaw(SR_NETWORK_NS::INVALID_CONNECTION_ID, event.connection, event.data.data(), event.data.size());
        }

        return true;
    }

    bool NetworkSession::HandleDespawn(NetworkMessageReader& reader) {
        uint64_t networkId = 0;
        if (!reader.ReadUInt64(networkId) || !reader.IsComplete()) {
            return false;
        }

        DestroyObject(networkId);

        return true;
    }

    bool NetworkSession::HandleState(SR_NETWORK_NS::TransportEvent& event, NetworkMessageReader& reader) {
        uint64_t networkId = 0;
        uint32_t sequence = 0;
        NetworkPose pose;

        const bool isRead = reader.ReadUInt64(networkId)
            && reader.ReadUInt32(sequence)
            && NetworkObject::ReadPose(reader, pose)
            && reader.IsComplete();

        if (!isRead) {
            return false;
        }

        /// Объект еще не создан или уже удален - состояние не нужно
        auto&& pObject = NetworkObject::Find(TryGetScene(), networkId);
        if (!pObject) {
            return true;
        }

        /// Не ошибка: состояния прежнего владельца, отправленные до смены владельца, еще в пути
        if (m_role == NetworkRole::ListenServer && pObject->GetOwner() != event.connection) {
            return true;
        }

        if (!pObject->IsMine()) {
            pObject->AddSnapshot(sequence, pose);
        }

        if (m_role == NetworkRole::ListenServer) {
            SendRaw(SR_NETWORK_NS::INVALID_CONNECTION_ID, event.connection, event.data.data(), event.data.size());
        }

        return true;
    }

    bool NetworkSession::HandleClock(NetworkMessageReader& reader) {
        double_t time = 0.0;
        float_t timeScale = 1.f;
        uint8_t isPaused = 0;

        const bool isRead = reader.ReadDouble(time)
            && reader.ReadFloat(timeScale)
            && reader.ReadUInt8(isPaused)
            && reader.IsComplete();

        if (!isRead || time < 0.0 || timeScale < 0.f) {
            return false;
        }

        auto&& clock = SR_HTYPES_NS::GameClock::Instance();
        clock.SetTimeScale(timeScale);
        clock.SetPaused(isPaused != 0);

        /// Сервер отправил время полпути назад
        const double_t speed = isPaused != 0 ? 0.0 : static_cast<double_t>(timeScale);
        const double_t target = time + static_cast<double_t>(GetRoundTripTime()) * 0.5 * speed;

        /// У хоста часы общие с сервером - расхождения нет, время не трогается
        if (std::abs(clock.GetTime() - target) > CLOCK_TOLERANCE * SR_MAX(speed, 1.0)) {
            clock.SetTime(target);
        }

        return true;
    }

    void NetworkSession::UpdateClockSync(float_t dt) {
        auto&& clock = SR_HTYPES_NS::GameClock::Instance();

        m_clockSyncTimer -= dt;

        const bool isChanged = !SR_EQUALS(clock.GetTimeScale(), m_sentTimeScale) || clock.IsPaused() != m_sentPaused;
        if (!isChanged && m_clockSyncTimer > 0.f) {
            return;
        }

        SendClock(SR_NETWORK_NS::INVALID_CONNECTION_ID);
    }

    void NetworkSession::SendClock(SR_NETWORK_NS::ConnectionId connection) {
        auto&& clock = SR_HTYPES_NS::GameClock::Instance();

        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::Clock));
        writer.WriteDouble(clock.GetTime());
        writer.WriteFloat(clock.GetTimeScale());
        writer.WriteUInt8(clock.IsPaused() ? 1 : 0);

        SendRaw(connection, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());

        if (connection == SR_NETWORK_NS::INVALID_CONNECTION_ID) {
            m_sentTimeScale = clock.GetTimeScale();
            m_sentPaused = clock.IsPaused();
            m_clockSyncTimer = CLOCK_SYNC_INTERVAL;
        }
    }

    void NetworkSession::UpdateOwnObjects(float_t dt) {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return;
        }

        SR_TRACY_ZONE;

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);

            if (!pObject->IsNetworked()) {
                if (pObject->GetPrefab().empty()) {
                    continue;
                }

                pObject->Attach((static_cast<uint64_t>(m_localPlayer) << 32) | ++m_nextObjectIndex, m_localPlayer);

                if (WriteSpawn(pObject)) {
                    SendRaw(m_serverConnection, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
                }
                continue;
            }

            if (pObject->GetOwner() == m_localPlayer) {
                if (pObject->UpdateSendTimer(dt)) {
                    SendState(pObject);
                }
                continue;
            }

            SR_MATH_NS::FVector3 velocity;
            if (!pObject->IsMine() && pObject->TakePush(dt, velocity)) {
                SendPush(pObject, velocity);
            }
        }
    }

    void NetworkSession::SendWelcome(SR_NETWORK_NS::ConnectionId connection) {
        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::Welcome));
        /// Номер игрока - номер его соединения на сервере
        writer.WriteUInt32(connection);

        SendRaw(connection, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
    }

    void NetworkSession::SendExistingObjects(SR_NETWORK_NS::ConnectionId connection) {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return;
        }

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<const NetworkObject*>(pComponent);
            /// Объекты сцены у клиента уже есть, их состояние придет обычной рассылкой
            if (!pObject->IsNetworked() || pObject->IsSceneObject() || pObject->GetOwner() == connection) {
                continue;
            }

            if (WriteSpawn(pObject)) {
                SendRaw(connection, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
            }
        }
    }

    bool NetworkSession::WriteSpawn(const NetworkObject* pObject) {
        NetworkPose pose;
        if (!pObject->GetPose(pose)) {
            return false;
        }

        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::Spawn));
        writer.WriteUInt64(pObject->GetNetworkId());
        writer.WriteUInt32(pObject->GetOwner());
        writer.WriteString(pObject->GetPrefab().ToStringRef().ToStringView());
        writer.WriteUInt8(pObject->IsObserver() ? SPAWN_FLAG_OBSERVER : 0);
        NetworkObject::WritePose(writer, pose);

        return true;
    }

    void NetworkSession::SendState(NetworkObject* pObject) {
        NetworkPose pose;
        if (!pObject->GetPose(pose)) {
            return;
        }

        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::State));
        writer.WriteUInt64(pObject->GetNetworkId());
        writer.WriteUInt32(pObject->NextSequence());
        NetworkObject::WritePose(writer, pose);

        /// Сервер рассылает состояния своих объектов всем, клиент отправляет серверу
        const SR_NETWORK_NS::ConnectionId target = m_role == NetworkRole::Client ? m_serverConnection : SR_NETWORK_NS::INVALID_CONNECTION_ID;
        SendRaw(target, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
    }

    void NetworkSession::AttachSceneObjects() {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return;
        }

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);
            if (!pObject->IsNetworked() && pObject->IsSceneObject()) {
                pObject->Attach(pObject->GetSceneId(), 0);
            }
        }
    }

    void NetworkSession::UpdateServerObjects(float_t dt) {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return;
        }

        SR_TRACY_ZONE;

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);
            if (pObject->IsNetworked() && pObject->GetOwner() == 0 && pObject->UpdateSendTimer(dt)) {
                SendState(pObject);
            }
        }
    }

    void NetworkSession::SendSceneObjects(SR_NETWORK_NS::ConnectionId connection) {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return;
        }

        uint32_t count = 0;
        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            if (static_cast<const NetworkObject*>(pComponent)->IsSceneObject()) {
                ++count;
            }
        }

        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::SceneObjects));
        writer.WriteUInt32(count);

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<const NetworkObject*>(pComponent);
            if (pObject->IsSceneObject()) {
                writer.WriteUInt64(pObject->GetSceneId());
                writer.WriteUInt32(pObject->GetOwner());
            }
        }

        SendRaw(connection, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
    }

    bool NetworkSession::HandleSceneObjects(NetworkMessageReader& reader) {
        uint32_t count = 0;
        if (!reader.ReadUInt32(count)) {
            return false;
        }

        auto&& pScene = TryGetScene();

        uint32_t missing = 0;
        for (uint32_t i = 0; i < count; ++i) {
            uint64_t sceneId = 0;
            uint32_t owner = 0;
            if (!reader.ReadUInt64(sceneId) || !reader.ReadUInt32(owner)) {
                return false;
            }

            if (auto&& pObject = NetworkObject::FindSceneObject(pScene, sceneId)) {
                pObject->SetOwner(owner);
            }
            else {
                ++missing;
            }
        }

        if (!reader.IsComplete()) {
            return false;
        }

        if (!pScene) {
            return true;
        }

        uint32_t local = 0;
        uint32_t withoutId = 0;
        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<const NetworkObject*>(pComponent);
            if (pObject->IsSceneObject()) {
                ++local;
            }
            else if (pObject->GetPrefab().empty()) {
                ++withoutId;
            }
        }

        /// Несовпавшие объекты не связаны между участниками: каждый симулирует свою копию
        const uint32_t matched = count - missing;
        const uint32_t unknown = local > matched ? local - matched : 0;
        if (missing > 0 || unknown > 0) {
            SR_WARN("NetworkSession::HandleSceneObjects() : the scene differs from the server's one: {} shared objects of the server are missing here, {} are unknown to the server",
                missing, unknown
            );
        }

        if (withoutId > 0) {
            SR_WARN("NetworkSession::HandleSceneObjects() : {} network objects without a prefab have no scene id, save the scene in the editor", withoutId);
        }

        return true;
    }

    void NetworkSession::UpdateZones(float_t dt) {
        m_zoneTimer -= dt;
        if (m_zoneTimer > 0.f) {
            return;
        }

        m_zoneTimer = ZONE_UPDATE_INTERVAL;

        auto&& pScene = TryGetScene();
        if (!pScene) {
            return;
        }

        SR_TRACY_ZONE;

        m_zoneObjects.clear();
        m_zoneObservers.clear();

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);
            if (!pObject->IsNetworked()) {
                continue;
            }

            const uint32_t owner = pObject->GetOwner();
            const bool isObserver = pObject->IsObserver() && owner != 0 && owner != NetworkObject::NO_OWNER && HasPeer(owner);
            if (!isObserver && !pObject->IsSceneObject()) {
                continue;
            }

            /// У сервера своя копия объекта: у чужих - последнее полученное положение
            NetworkPose pose;
            if (!pObject->GetPose(pose)) {
                continue;
            }

            if (isObserver) {
                auto&& observer = m_zoneObservers.emplace_back();
                observer.cell = GetZoneCell(pose);
                observer.position = pose.position;
                observer.player = owner;
            }

            if (pObject->IsSceneObject()) {
                auto&& zoneObject = m_zoneObjects.emplace_back();
                zoneObject.cell = GetZoneCell(pose);
                zoneObject.pObject = pObject;
            }
        }

        if (m_zoneObjects.empty()) {
            return;
        }

        std::sort(m_zoneObjects.begin(), m_zoneObjects.end(), [](const ZoneObject& left, const ZoneObject& right) {
            return left.cell < right.cell;
        });

        SR_UTILS_NS::SizeType begin = 0;
        for (SR_UTILS_NS::SizeType i = 1; i < m_zoneObjects.size(); ++i) {
            if (!(m_zoneObjects[i].cell == m_zoneObjects[begin].cell)) {
                AssignZoneOwner(begin, i);
                begin = i;
            }
        }

        AssignZoneOwner(begin, m_zoneObjects.size());
    }

    void NetworkSession::AssignZoneOwner(SR_UTILS_NS::SizeType begin, SR_UTILS_NS::SizeType end) {
        const ZoneCell cell = m_zoneObjects[begin].cell;

        /// Прежний владелец клетки остается, пока он рядом: владение не прыгает между соседями на границе
        uint32_t owner = NetworkObject::NO_OWNER;
        for (SR_UTILS_NS::SizeType i = begin; i < end && owner == NetworkObject::NO_OWNER; ++i) {
            const uint32_t current = m_zoneObjects[i].pObject->GetOwner();
            if (current == 0 || current == NetworkObject::NO_OWNER) {
                continue;
            }

            for (auto&& observer : m_zoneObservers) {
                if (observer.player == current && IsNearCell(observer, cell)) {
                    owner = current;
                    break;
                }
            }
        }

        if (owner == NetworkObject::NO_OWNER) {
            const double_t size = static_cast<double_t>(SR_MAX(m_zoneSize, 1.f));
            const SR_MATH_NS::Vector3<double_t> center(
                (static_cast<double_t>(cell.x) + 0.5) * size,
                (static_cast<double_t>(cell.y) + 0.5) * size,
                (static_cast<double_t>(cell.z) + 0.5) * size
            );

            double_t bestDistance = 0.0;
            for (auto&& observer : m_zoneObservers) {
                if (!IsNearCell(observer, cell)) {
                    continue;
                }

                const double_t distance = (observer.position - center).SqrMagnitude();
                if (owner == NetworkObject::NO_OWNER || distance < bestDistance) {
                    owner = observer.player;
                    bestDistance = distance;
                }
            }
        }

        for (SR_UTILS_NS::SizeType i = begin; i < end; ++i) {
            ChangeOwner(m_zoneObjects[i].pObject, owner);
        }
    }

    bool NetworkSession::IsNearCell(const ZoneObserver& observer, const ZoneCell& cell) const {
        if (!(observer.cell.frame == cell.frame)) {
            return false;
        }

        const auto radius = static_cast<int64_t>(m_zoneRadius);
        const int64_t dx = observer.cell.x - cell.x;
        const int64_t dy = observer.cell.y - cell.y;
        const int64_t dz = observer.cell.z - cell.z;

        return dx >= -radius && dx <= radius && dy >= -radius && dy <= radius && dz >= -radius && dz <= radius;
    }

    NetworkSession::ZoneCell NetworkSession::GetZoneCell(const NetworkPose& pose) const {
        const double_t size = static_cast<double_t>(SR_MAX(m_zoneSize, 1.f));

        ZoneCell cell;
        cell.frame = pose.frame;
        cell.x = static_cast<int64_t>(std::floor(pose.position.x / size));
        cell.y = static_cast<int64_t>(std::floor(pose.position.y / size));
        cell.z = static_cast<int64_t>(std::floor(pose.position.z / size));

        return cell;
    }

    void NetworkSession::ChangeOwner(NetworkObject* pObject, uint32_t owner) {
        if (pObject->GetOwner() == owner) {
            return;
        }

        pObject->SetOwner(owner);

        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::Owner));
        writer.WriteUInt64(pObject->GetNetworkId());
        writer.WriteUInt32(owner);

        SendRaw(SR_NETWORK_NS::INVALID_CONNECTION_ID, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
    }

    bool NetworkSession::HandleOwner(NetworkMessageReader& reader) {
        uint64_t networkId = 0;
        uint32_t owner = 0;
        if (!reader.ReadUInt64(networkId) || !reader.ReadUInt32(owner) || !reader.IsComplete()) {
            return false;
        }

        if (auto&& pObject = NetworkObject::Find(TryGetScene(), networkId)) {
            pObject->SetOwner(owner);
        }

        return true;
    }

    void NetworkSession::SendPush(const NetworkObject* pObject, const SR_MATH_NS::FVector3& velocity) {
        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::Push));
        writer.WriteUInt64(pObject->GetNetworkId());
        /// Скорость в осях сцены, а они совпадают с осями ее системы отсчета
        writer.WriteString(NetworkObject::GetSceneFrame(TryGetScene()).ToStringView());
        writer.WriteFloat(velocity.x);
        writer.WriteFloat(velocity.y);
        writer.WriteFloat(velocity.z);

        SendRaw(m_serverConnection, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
    }

    bool NetworkSession::HandlePush(SR_NETWORK_NS::TransportEvent& event, NetworkMessageReader& reader) {
        uint64_t networkId = 0;
        SR_UTILS_NS::StringView frame;
        SR_MATH_NS::FVector3 velocity;

        const bool isRead = reader.ReadUInt64(networkId)
            && reader.ReadString(frame)
            && reader.ReadFloat(velocity.x)
            && reader.ReadFloat(velocity.y)
            && reader.ReadFloat(velocity.z)
            && reader.IsComplete();

        if (!isRead) {
            return false;
        }

        auto&& pObject = NetworkObject::Find(TryGetScene(), networkId);
        if (!pObject) {
            return true;
        }

        /// У хоста объект его игрока симулируется в этом же процессе
        if (pObject->IsMine()) {
            pObject->ApplyPush(frame.empty() ? SR_UTILS_NS::StringAtom() : SR_UTILS_NS::StringAtom(frame), velocity);
            return true;
        }

        const uint32_t owner = pObject->GetOwner();
        if (m_role == NetworkRole::ListenServer && owner != 0 && owner != NetworkObject::NO_OWNER && owner != event.connection && HasPeer(owner)) {
            SendRaw(owner, SR_NETWORK_NS::INVALID_CONNECTION_ID, event.data.data(), event.data.size());
        }

        return true;
    }

    void NetworkSession::DespawnPlayerObjects(uint32_t player) {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return;
        }

        /// Удаление меняет реестр объектов сцены - сначала собираются ID. Объекты сцены не удаляются:
        /// они стоят, пока зоны не отдадут их другому игроку
        SR_UTILS_NS::Vector<uint64_t> objects;
        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);
            if (!pObject->IsNetworked() || pObject->GetOwner() != player) {
                continue;
            }

            if (pObject->IsSceneObject()) {
                ChangeOwner(pObject, NetworkObject::NO_OWNER);
            }
            else {
                objects.emplace_back(pObject->GetNetworkId());
            }
        }

        for (auto&& networkId : objects) {
            DestroyObject(networkId);

            NetworkMessageWriter writer(m_sendBuffer);
            writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::Despawn));
            writer.WriteUInt64(networkId);

            SendRaw(SR_NETWORK_NS::INVALID_CONNECTION_ID, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
        }
    }

    NetworkObject* NetworkSession::SpawnObject(uint64_t networkId, uint32_t owner, SR_UTILS_NS::StringView prefab, const NetworkPose& pose) {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return nullptr;
        }

        const SR_UTILS_NS::Path prefabPath(prefab);

        auto&& pSceneObject = pScene->InstanceFromFile(prefabPath);
        if (!pSceneObject) {
            SR_WARN("NetworkSession::SpawnObject() : failed to instance \"{}\"", prefabPath.ToStringRef());
            return nullptr;
        }

        auto&& pObject = pSceneObject->GetComponent<NetworkObject>();
        if (!pObject) {
            pObject = pSceneObject->AddComponent<NetworkObject>();
        }

        if (!pObject) {
            pSceneObject->Destroy();
            return nullptr;
        }

        pObject->SetPrefab(prefabPath);
        pObject->Attach(networkId, owner);
        pObject->Register(pScene);
        pObject->AddSnapshot(0, pose);

        if (auto&& pGameObject = pSceneObject.DynamicCast<SR_UTILS_NS::GameObject>()) {
            SR_HTYPES_NS::Ref<SR_UTILS_NS::Transform> pTransform = pGameObject->GetTransform();
            NetworkObject::ApplyPose(pScene, pTransform.Get(), pose);
        }

        auto&& spawned = m_spawnedObjects.emplace_back();
        spawned.networkId = networkId;
        spawned.pSceneObject = pSceneObject;

        return pObject.Get();
    }

    void NetworkSession::DestroyObject(uint64_t networkId) {
        auto&& pIt = std::find_if(m_spawnedObjects.begin(), m_spawnedObjects.end(), [networkId](const SpawnedObject& spawned) {
            return spawned.networkId == networkId;
        });

        if (pIt == m_spawnedObjects.end()) {
            return;
        }

        SR_HTYPES_NS::Ref<SR_UTILS_NS::SceneObject> pSceneObject = pIt->pSceneObject;
        m_spawnedObjects.erase(pIt);

        if (auto&& pObject = NetworkObject::Find(TryGetScene(), networkId)) {
            pObject->Unregister();
        }

        /// При уничтожении сцены объекты уже уничтожены к моменту остановки сессии
        if (pSceneObject && !pSceneObject->IsDestroyed()) {
            pSceneObject->Destroy();
        }
    }

    void NetworkSession::ReleaseObjects() {
        if (auto&& pScene = TryGetScene()) {
            /// У хоста в сцене две сессии: объекты сцены остаются в сети, пока работает другая
            bool hasOtherSession = false;
            for (auto&& pComponent : pScene->GetActiveComponents<NetworkSession>()) {
                if (pComponent != this && static_cast<const NetworkSession*>(pComponent)->GetRole() != NetworkRole::None) {
                    hasOtherSession = true;
                }
            }

            for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
                auto&& pObject = static_cast<NetworkObject*>(pComponent);
                if (!pObject->IsNetworked()) {
                    continue;
                }

                if (pObject->IsSceneObject()) {
                    if (!hasOtherSession) {
                        pObject->Detach();
                    }
                    continue;
                }

                if (m_role == NetworkRole::Client && m_localPlayer != 0 && pObject->GetOwner() == m_localPlayer) {
                    pObject->Detach();
                }
            }
        }

        while (!m_spawnedObjects.empty()) {
            DestroyObject(m_spawnedObjects.back().networkId);
        }
    }

    bool NetworkSession::HasPeer(SR_NETWORK_NS::ConnectionId connection) const {
        for (auto&& peer : m_peers) {
            if (peer == connection) {
                return true;
            }
        }

        return false;
    }

    void NetworkSession::RemovePeer(SR_NETWORK_NS::ConnectionId connection) {
        for (auto&& pIt = m_peers.begin(); pIt != m_peers.end(); ++pIt) {
            if (*pIt == connection) {
                m_peers.erase(pIt);
                return;
            }
        }
    }

}
