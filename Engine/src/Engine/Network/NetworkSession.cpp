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
#include <Utils/Mods/ModManager.h>
#include <Utils/Network/CompositeTransport.h>
#include <Utils/Network/LoopbackTransport.h>
#include <Utils/Network/SocketTransport.h>
#include <Utils/Types/GameClock.h>
#include <Utils/World/Scene.h>

#include <Codegen/NetworkSession.generated.hpp>

namespace SR_CORE_NS {
    /// Формат сообщений сессии и репликации. Входит в версию рукопожатия вместе с версией игры
    static constexpr uint32_t SESSION_PROTOCOL_VERSION = 9;

    /// Первый байт сообщения сессии
    enum class SessionMessageType : uint8_t {
        Data = 1,
        /// Сервер клиенту: номер игрока
        Welcome = 2,
        /// Сетевой ID, владелец, префаб, флаги (SpawnFlags), положение
        Spawn = 3,
        /// Сервер клиентам: объект удален
        Despawn = 4,
        /// Владелец остальным через сервер по ненадежному каналу, записи подряд: сетевой ID, владелец, номер состояния,
        /// положение. Владелец в записи - потому что смена владельца идет по надежному каналу и может прийти раньше или позже
        State = 5,
        /// Сервер клиентам: игровое время, его скорость и пауза
        Clock = 6,
        /// Сервер новому клиенту: sceneId и владельцы объектов сцены - проверка, что сцены совпадают
        SceneObjects = 7,
        /// Сервер клиентам: сетевой ID, новый владелец
        Owner = 8,
        /// Толчок чужого объекта: сетевой ID, система отсчета, скорость, до которой разогнать. Клиент серверу, сервер владельцу
        Push = 9,
        /// Реплицируемые свойства по надежному каналу: сетевой ID, владелец, записи "ID свойства, байты" до конца
        /// (NetworkObject::WriteProperties). Владелец через сервер получателям объекта; сервер новому получателю - все
        Properties = 10
    };

    enum SpawnFlags : uint8_t {
        SPAWN_FLAG_OBSERVER = 1 << 0
    };

    /// Сколько секунд после смены владельца толчок другого игрока не забирает объект
    static constexpr double_t OWNER_HOLD_TIME = 1.0;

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
            m_sessionTime += static_cast<double_t>(dt);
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

            if (m_pTransport) {
                for (auto&& event : m_events) {
                    m_pTransport->RecycleBuffer(event.data);
                }
            }
            m_events.clear();
        }

        if (m_role == NetworkRole::Client && m_localPlayer != 0) {
            UpdateOwnObjects(dt);
        }

        if (m_role == NetworkRole::ListenServer) {
            m_zones.Update(dt, TryGetScene(), GetZoneSettings(), m_peers,
                [this](NetworkObject* pObject, uint32_t owner) {
                    ChangeOwner(pObject, owner);
                },
                [this](NetworkObject* pObject, uint32_t player) {
                    AddReceiver(pObject, player);
                },
                [this](NetworkObject* pObject, uint32_t player) {
                    RemoveReceiver(pObject, player);
                }
            );
            UpdateServerObjects(dt);
            UpdateClockSync(dt);
        }

        FlushStates();
        UpdateTraffic(dt);

        if (m_isDrawZones && m_role == NetworkRole::Client) {
            m_zones.Draw(dt, TryGetScene(), GetZoneSettings(), m_localPlayer);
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

        m_isLocalClient = false;
        return StartClient(new SR_NETWORK_NS::SocketTransport(GetSocketSettings()), address.ToStringView(), port);
    }

    bool NetworkSession::ConnectLocal(uint16_t port) {
        if (m_role != NetworkRole::None) {
            SR_ERROR("NetworkSession::ConnectLocal() : the session is already running!");
            return false;
        }

        SR_LOG("NetworkSession::ConnectLocal() : connecting to the local server on port {}", port);

        m_isLocalClient = true;
        return StartClient(new SR_NETWORK_NS::LoopbackTransport(&GetLocalNetwork()), SR_UTILS_NS::StringView(), port);
    }

    bool NetworkSession::StartServer(uint16_t port, bool allowRemote) {
        if (m_role != NetworkRole::None) {
            SR_ERROR("NetworkSession::StartServer() : the session is already running!");
            return false;
        }

        auto&& pComposite = new SR_NETWORK_NS::CompositeTransport();
        pComposite->AddTransport(new SR_NETWORK_NS::LoopbackTransport(&GetLocalNetwork()));

        if (allowRemote) {
            pComposite->AddTransport(new SR_NETWORK_NS::SocketTransport(GetSocketSettings()));
        }

        auto&& pTransport = WrapTransport(pComposite);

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

    bool NetworkSession::StartClient(SR_NETWORK_NS::ITransport* pClientTransport, SR_UTILS_NS::StringView address, uint16_t port) {
        auto&& pTransport = WrapTransport(pClientTransport);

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

    SR_NETWORK_NS::SimulatedTransport* NetworkSession::WrapTransport(SR_NETWORK_NS::ITransport* pTransport) const {
        auto&& pSimulated = new SR_NETWORK_NS::SimulatedTransport(pTransport);
        pSimulated->SetConditions(m_simulatedNetwork);
        return pSimulated;
    }

    void NetworkSession::SetSimulatedNetwork(float_t latency, float_t jitter, float_t lossRate) {
        m_simulatedNetwork.latency = SR_MAX(latency, 0.f);
        m_simulatedNetwork.jitter = SR_MAX(jitter, 0.f);
        m_simulatedNetwork.lossRate = SR_CLAMP(lossRate, 0.f, 1.f);

        if (m_pTransport) {
            m_pTransport->SetConditions(m_simulatedNetwork);
        }
    }

    bool NetworkSession::IsUnreliableOverDatagrams() const {
        return m_role == NetworkRole::Client && m_pTransport && m_pTransport->IsDatagramActive(m_serverConnection);
    }

    void NetworkSession::UpdateTraffic(float_t dt) {
        m_trafficTimer += dt;
        if (m_trafficTimer < 1.f) {
            return;
        }

        /// На прошедшее время, а не на секунду: кадр мог быть длиннее
        m_sentTrafficPerSecond = m_sentTraffic.PerSecond(m_trafficTimer);
        m_receivedTrafficPerSecond = m_receivedTraffic.PerSecond(m_trafficTimer);

        m_sentTraffic = TrafficCounter();
        m_receivedTraffic = TrafficCounter();
        m_trafficTimer = 0.f;
    }

    NetworkZoneSettings NetworkSession::GetZoneSettings() const {
        NetworkZoneSettings settings;
        settings.cellSize = static_cast<double_t>(SR_MAX(m_zoneSize, 1.f));
        settings.ownershipRadius = m_zoneRadius;
        settings.interestRadius = m_interestRadius;
        return settings;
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
        return (pSettings ? pSettings->networkVersion : 0) ^ SR_UTILS_NS::ModManager::Instance().GetSignatureHash();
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
        m_sessionTime = 0.0;
        m_zones.Clear();
        m_stateBatches.clear();
        m_sentTraffic = TrafficCounter();
        m_receivedTraffic = TrafficCounter();
        m_sentTrafficPerSecond = TrafficCounter();
        m_receivedTrafficPerSecond = TrafficCounter();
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

    uint32_t NetworkSession::GetNetworkObjectsCount() const {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return 0;
        }

        return static_cast<uint32_t>(pScene->GetActiveComponents<NetworkObject>().size());
    }

    SR_HTYPES_NS::Ref<NetworkObject> NetworkSession::GetNetworkObject(uint32_t index) const {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return nullptr;
        }

        auto&& objects = pScene->GetActiveComponents<NetworkObject>();
        if (index >= objects.size()) {
            return nullptr;
        }

        return static_cast<NetworkObject*>(objects[index]);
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

    bool NetworkSession::SendRaw(SR_NETWORK_NS::ConnectionId target, SR_NETWORK_NS::ConnectionId except, const uint8_t* pData, SR_UTILS_NS::SizeType size,
        SR_NETWORK_NS::NetworkChannel channel
    ) {
        if (!m_pTransport) {
            return false;
        }

        const auto messageSize = static_cast<uint32_t>(size);

        if (target != SR_NETWORK_NS::INVALID_CONNECTION_ID) {
            m_sentTraffic.bytes += messageSize;
            ++m_sentTraffic.messages;
            return m_pTransport->Send(target, channel, pData, messageSize);
        }

        for (auto&& connection : m_peers) {
            if (connection != except) {
                m_sentTraffic.bytes += messageSize;
                ++m_sentTraffic.messages;
                m_pTransport->Send(connection, channel, pData, messageSize);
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
                m_receivedTraffic.bytes += static_cast<uint32_t>(event.data.size());
                ++m_receivedTraffic.messages;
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
            case SessionMessageType::Properties:
                isValid = HandleProperties(event, reader);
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

        /// Остальным сервер объявит объект сам, когда он попадет в их зону интереса (NetworkZones)
        if (!NetworkObject::Find(TryGetScene(), networkId)) {
            if (auto&& pObject = SpawnObject(networkId, owner, prefab, pose)) {
                pObject->SetObserver((flags & SPAWN_FLAG_OBSERVER) != 0);
            }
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
        /// Записи пересылаются как есть: тело сообщения идет после байта типа
        const uint8_t* pBody = event.data.data() + 1;

        do {
            const SR_UTILS_NS::SizeType begin = reader.GetOffset();

            uint64_t networkId = 0;
            uint32_t owner = 0;
            uint32_t sequence = 0;
            NetworkPose pose;

            const bool isRead = reader.ReadUInt64(networkId)
                && reader.ReadUInt32(owner)
                && reader.ReadUInt32(sequence)
                && NetworkObject::ReadPose(reader, pose);

            /// Клиент отправляет только состояния своих объектов
            if (!isRead || (m_role == NetworkRole::ListenServer && owner != event.connection)) {
                return false;
            }

            /// Объект еще не создан или уже удален - состояние не нужно.
            /// Не ошибка и другой владелец: состояния прежнего владельца, отправленные до смены владельца, еще в пути,
            /// а состояния нового могут обогнать сообщение о смене
            auto&& pObject = NetworkObject::Find(TryGetScene(), networkId);
            if (!pObject || pObject->GetOwner() != owner) {
                continue;
            }

            if (!pObject->IsMine()) {
                pObject->AddSnapshot(sequence, pose);
            }

            if (m_role == NetworkRole::ListenServer) {
                ForwardState(pObject, pBody + begin, reader.GetOffset() - begin, event.connection);
            }
        }
        while (!reader.IsComplete());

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

        /// Часы общие с сервером, а сообщение, отправленное до перемотки, пришло бы после нее и вернуло время назад
        if (m_isLocalClient) {
            return true;
        }

        auto&& clock = SR_HTYPES_NS::GameClock::Instance();
        clock.SetTimeScale(timeScale);
        clock.SetPaused(isPaused != 0);

        /// Сервер отправил время полпути назад
        const double_t speed = isPaused != 0 ? 0.0 : static_cast<double_t>(timeScale);
        const double_t target = time + static_cast<double_t>(GetRoundTripTime()) * 0.5 * speed;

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
                    SendProperties(pObject, false, SR_NETWORK_NS::INVALID_CONNECTION_ID);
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

    void NetworkSession::AddReceiver(NetworkObject* pObject, uint32_t player) {
        if (!HasPeer(player)) {
            return;
        }

        /// Объекты сцены у клиента уже есть - из файла сцены
        if (!pObject->IsSceneObject() && WriteSpawn(pObject)) {
            SendRaw(player, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
        }

        SendLastState(pObject, player);
    }

    void NetworkSession::RemoveReceiver(const NetworkObject* pObject, uint32_t player) {
        if (pObject->IsSceneObject() || !HasPeer(player)) {
            return;
        }

        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::Despawn));
        writer.WriteUInt64(pObject->GetNetworkId());

        SendRaw(player, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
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

        WriteStateEntry(pObject, pose, pObject->NextSequence());

        if (m_role == NetworkRole::Client) {
            QueueState(m_serverConnection, m_stateEntry.data(), m_stateEntry.size());
            return;
        }

        ForwardState(pObject, m_stateEntry.data(), m_stateEntry.size(), SR_NETWORK_NS::INVALID_CONNECTION_ID);
    }

    void NetworkSession::SendLastState(NetworkObject* pObject, uint32_t player) {
        NetworkPose pose;
        if (!pObject->GetPose(pose)) {
            return;
        }

        /// Копия чужого объекта не новее последнего принятого состояния: номер тот же, и следующее от владельца примется
        const uint32_t sequence = pObject->IsMine() ? pObject->NextSequence() : pObject->m_sequence;

        WriteStateEntry(pObject, pose, sequence);
        QueueState(player, m_stateEntry.data(), m_stateEntry.size());

        SendProperties(pObject, true, player);
    }

    void NetworkSession::SendProperties(NetworkObject* pObject, bool isFull, SR_NETWORK_NS::ConnectionId player) {
        NetworkMessageWriter writer(m_sendBuffer);
        writer.WriteUInt8(static_cast<uint8_t>(SessionMessageType::Properties));
        writer.WriteUInt64(pObject->GetNetworkId());
        writer.WriteUInt32(pObject->GetOwner());

        if (pObject->WriteProperties(writer, isFull) == 0) {
            return;
        }

        if (player != SR_NETWORK_NS::INVALID_CONNECTION_ID) {
            SendRaw(player, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
            return;
        }

        if (m_role == NetworkRole::Client) {
            SendRaw(m_serverConnection, SR_NETWORK_NS::INVALID_CONNECTION_ID, m_sendBuffer.data(), m_sendBuffer.size());
            return;
        }

        SendToInterested(pObject, m_sendBuffer.data(), m_sendBuffer.size(), SR_NETWORK_NS::INVALID_CONNECTION_ID);
    }

    void NetworkSession::SendToInterested(const NetworkObject* pObject, const uint8_t* pData, SR_UTILS_NS::SizeType size, SR_NETWORK_NS::ConnectionId except) {
        for (auto&& player : pObject->m_interestedPlayers) {
            if (player != except && HasPeer(player)) {
                SendRaw(player, SR_NETWORK_NS::INVALID_CONNECTION_ID, pData, size);
            }
        }
    }

    bool NetworkSession::HandleProperties(SR_NETWORK_NS::TransportEvent& event, NetworkMessageReader& reader) {
        uint64_t networkId = 0;
        uint32_t owner = 0;
        if (!reader.ReadUInt64(networkId) || !reader.ReadUInt32(owner)) {
            return false;
        }

        /// Клиент отправляет только свойства своих объектов
        if (m_role == NetworkRole::ListenServer && owner != event.connection) {
            return false;
        }

        /// Как у State: свойства прежнего владельца, отправленные до смены владельца, не нужны
        auto&& pObject = NetworkObject::Find(TryGetScene(), networkId);
        if (!pObject || pObject->GetOwner() != owner) {
            return true;
        }

        /// У хоста свой объект уже с этими значениями
        if (!pObject->IsMine() && !pObject->ReadProperties(reader)) {
            return false;
        }

        if (m_role == NetworkRole::ListenServer) {
            SendToInterested(pObject, event.data.data(), event.data.size(), event.connection);
        }

        return true;
    }

    void NetworkSession::WriteStateEntry(const NetworkObject* pObject, const NetworkPose& pose, uint32_t sequence) {
        NetworkMessageWriter writer(m_stateEntry);
        writer.WriteUInt64(pObject->GetNetworkId());
        writer.WriteUInt32(pObject->GetOwner());
        writer.WriteUInt32(sequence);
        NetworkObject::WritePose(writer, pose);
    }

    void NetworkSession::ForwardState(const NetworkObject* pObject, const uint8_t* pEntry, SR_UTILS_NS::SizeType size, SR_NETWORK_NS::ConnectionId except) {
        for (auto&& player : pObject->m_interestedPlayers) {
            if (player != except && HasPeer(player)) {
                QueueState(player, pEntry, size);
            }
        }
    }

    void NetworkSession::QueueState(SR_NETWORK_NS::ConnectionId connection, const uint8_t* pEntry, SR_UTILS_NS::SizeType size) {
        StateBatch* pBatch = nullptr;
        for (auto&& batch : m_stateBatches) {
            if (batch.connection == connection) {
                pBatch = &batch;
                break;
            }
        }

        if (!pBatch) {
            pBatch = &m_stateBatches.emplace_back();
            pBatch->connection = connection;
        }

        auto&& data = pBatch->data;
        const SR_UTILS_NS::SizeType maxSize = m_pTransport->GetMaxDatagramMessageSize(connection);

        /// Не помещается в датаграмму - то, что уже накоплено, уходит отдельным сообщением
        if (maxSize > 0 && !data.empty() && data.size() + size > maxSize) {
            SendRaw(connection, SR_NETWORK_NS::INVALID_CONNECTION_ID, data.data(), data.size(), SR_NETWORK_NS::NetworkChannel::Unreliable);
            data.clear();
        }

        if (data.empty()) {
            data.emplace_back(static_cast<uint8_t>(SessionMessageType::State));
        }

        const SR_UTILS_NS::SizeType offset = data.size();
        data.resize(offset + size);
        memcpy(data.data() + offset, pEntry, size);
    }

    void NetworkSession::FlushStates() {
        /// Потерянное состояние не нужно: следующее новее
        for (auto&& batch : m_stateBatches) {
            if (batch.data.empty()) {
                continue;
            }

            if (HasPeer(batch.connection)) {
                SendRaw(batch.connection, SR_NETWORK_NS::INVALID_CONNECTION_ID, batch.data.data(), batch.data.size(), SR_NETWORK_NS::NetworkChannel::Unreliable);
            }

            batch.data.clear();
        }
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
                SendProperties(pObject, false, SR_NETWORK_NS::INVALID_CONNECTION_ID);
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

    void NetworkSession::ChangeOwner(NetworkObject* pObject, uint32_t owner) {
        if (pObject->GetOwner() == owner) {
            return;
        }

        pObject->SetOwner(owner);
        pObject->m_ownerHoldEnd = m_sessionTime + OWNER_HOLD_TIME;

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

        auto&& changeOwner = [this](NetworkObject* pCellObject, uint32_t owner) {
            ChangeOwner(pCellObject, owner);
        };

        if (m_role == NetworkRole::ListenServer && m_zones.TakeOver(TryGetScene(), GetZoneSettings(), pObject, event.connection, m_sessionTime, changeOwner)) {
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
        for (auto&& pIt = m_stateBatches.begin(); pIt != m_stateBatches.end(); ++pIt) {
            if (pIt->connection == connection) {
                m_stateBatches.erase(pIt);
                break;
            }
        }

        for (auto&& pIt = m_peers.begin(); pIt != m_peers.end(); ++pIt) {
            if (*pIt == connection) {
                m_peers.erase(pIt);
                return;
            }
        }
    }

}
