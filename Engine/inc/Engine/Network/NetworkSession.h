//
// Created by Monika on 02.12.2026.
//

#ifndef SR_ENGINE_CORE_NETWORK_SESSION_H
#define SR_ENGINE_CORE_NETWORK_SESSION_H

#include <Engine/stdInclude.h>

#include <Utils/ECS/Component.h>
#include <Utils/Math/Vector4.h>
#include <Utils/Network/SimulatedTransport.h>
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
    /// сервер создает у себя и пересылает остальным, новому игроку - все существующие. Состояния объектов сервер
    /// пересылает только игрокам, чьи персонажи (NetworkObject::IsObserver) не дальше interestRadius клеток зон.
    /// У хоста сервер и его клиент в одной сцене: объект, который уже есть в сцене, второй раз не создается.
    /// Игровое время (GameClock) ведет сервер: клиенты получают его время, скорость и паузу. Изменить их клиент
    /// может только попросив сервер (сообщением игры)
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

        /// Сетевые объекты сцены сессии, в том числе еще не в сети. Порядок меняется при включении и выключении объектов
        /// @method @evaluate
        SR_NODISCARD uint32_t GetNetworkObjectsCount() const;
        /// @method
        SR_NODISCARD SR_HTYPES_NS::Ref<NetworkObject> GetNetworkObject(uint32_t index) const;

        /// Плохая сеть для проверки (SimulatedTransport): задержка в каждую сторону и ее разброс в секундах, доля
        /// потерянных ненадежных сообщений в каждую сторону. Действует на соединения этой сессии, в том числе
        /// будущие: сохраняется при перезапуске сессии
        /// @method
        void SetSimulatedNetwork(float_t latency, float_t jitter, float_t lossRate);
        /// @method @evaluate
        SR_NODISCARD float_t GetSimulatedLatency() const { return m_simulatedNetwork.latency; }
        /// @method @evaluate
        SR_NODISCARD float_t GetSimulatedJitter() const { return m_simulatedNetwork.jitter; }
        /// @method @evaluate
        SR_NODISCARD float_t GetSimulatedLossRate() const { return m_simulatedNetwork.lossRate; }

        /// Сообщения сессии за последнюю секунду, без заголовков транспорта
        /// @method @evaluate
        SR_NODISCARD uint32_t GetSentBytesPerSecond() const { return m_sentTrafficPerSecond.bytes; }
        /// @method @evaluate
        SR_NODISCARD uint32_t GetReceivedBytesPerSecond() const { return m_receivedTrafficPerSecond.bytes; }
        /// @method @evaluate
        SR_NODISCARD uint32_t GetSentMessagesPerSecond() const { return m_sentTrafficPerSecond.messages; }
        /// @method @evaluate
        SR_NODISCARD uint32_t GetReceivedMessagesPerSecond() const { return m_receivedTrafficPerSecond.messages; }
        /// Клиент: ненадежные сообщения идут датаграммами (UDP), а не вместе с надежными
        /// @method @evaluate
        SR_NODISCARD bool IsUnreliableOverDatagrams() const;

        /// Отладка у клиента: клетки зон с объектами сцены цветом владельца и зона интереса своего персонажа.
        /// Рисуется с размерами зон этой сессии
        /// @method
        void SetDrawZones(bool isDrawZones) { m_isDrawZones = isDrawZones; }
        /// @method @evaluate
        SR_NODISCARD bool IsDrawZones() const { return m_isDrawZones; }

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

        /// Клетка зоны: система отсчета состояний и номер клетки сетки zoneSize
        struct ZoneCell {
            SR_UTILS_NS::StringAtom frame;
            int64_t x = 0;
            int64_t y = 0;
            int64_t z = 0;

            SR_NODISCARD bool operator==(const ZoneCell& other) const noexcept {
                return frame == other.frame && x == other.x && y == other.y && z == other.z;
            }

            SR_NODISCARD bool operator<(const ZoneCell& other) const noexcept {
                if (!(frame == other.frame)) {
                    return frame < other.frame;
                }
                if (x != other.x) {
                    return x < other.x;
                }
                if (y != other.y) {
                    return y < other.y;
                }
                return z < other.z;
            }
        };

        struct ZoneObject {
            ZoneCell cell;
            NetworkObject* pObject = nullptr;
        };

        struct ZoneObserver {
            ZoneCell cell;
            SR_MATH_NS::Vector3<double_t> position;
            uint32_t player = 0;
        };

        /// Сообщение State с записями для одного соединения
        struct StateBatch {
            SR_NETWORK_NS::ConnectionId connection = SR_NETWORK_NS::INVALID_CONNECTION_ID;
            SR_UTILS_NS::Vector<uint8_t> data;
        };

        struct TrafficCounter {
            uint32_t bytes = 0;
            uint32_t messages = 0;
        };

    private:
        bool StartServer(uint16_t port, bool allowRemote);
        /// Забирает транспорт во владение, при ошибке удаляет
        bool StartClient(SR_NETWORK_NS::ITransport* pTransport, SR_UTILS_NS::StringView address, uint16_t port);
        /// Транспорт сессии - всегда обертка, которая умеет изображать плохую сеть
        SR_NETWORK_NS::SimulatedTransport* WrapTransport(SR_NETWORK_NS::ITransport* pTransport) const;
        void UpdateTraffic(float_t dt);
        void DrawZones(float_t dt);
        /// center - в системе отсчета frame (NetworkPose), index - номер фигуры, чтобы обновлять ее, а не плодить новые
        void DrawZoneBox(SR_UTILS_NS::SizeType index, SR_UTILS_NS::StringAtom frame, const SR_MATH_NS::Vector3<double_t>& center,
            float_t halfSize, const SR_MATH_NS::FColor& color);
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
        /// Игровое время (GameClock) общее: его ведет сервер, клиент подстраивается
        bool HandleClock(NetworkMessageReader& reader);
        void UpdateClockSync(float_t dt);
        /// INVALID_CONNECTION_ID - всем
        void SendClock(SR_NETWORK_NS::ConnectionId connection);

        /// Объекты сцены (NetworkObject::IsSceneObject) в сети, пока сессия работает; владелец - сервер
        void AttachSceneObjects();
        /// Сервер: рассылает состояния своих объектов
        void UpdateServerObjects(float_t dt);
        void SendSceneObjects(SR_NETWORK_NS::ConnectionId connection);
        /// Клиент: расхождение объектов сцены с сервером - только предупреждение. Заодно - текущие владельцы
        bool HandleSceneObjects(NetworkMessageReader& reader);

        /// Сервер: владелец объектов сцены в клетке - игрок, наблюдатель (NetworkObject::IsObserver) которого не дальше
        /// zoneRadius клеток; прежний владелец сохраняется, пока он рядом (из нескольких - последний получивший объект).
        /// Без игроков рядом - никто (объекты стоят)
        void UpdateZones(float_t dt);
        void AssignZoneOwner(SR_UTILS_NS::SizeType begin, SR_UTILS_NS::SizeType end);
        SR_NODISCARD static bool IsNearCell(const ZoneObserver& observer, const ZoneCell& cell, uint32_t cellsRadius);
        /// Сервер: кому пересылать состояния каждого объекта. Тому, кто только что стал получателем, - сразу
        /// последнее состояние: объект без владельца стоит, и новых состояний не будет
        void UpdateInterest();
        /// Игрок без персонажа получает состояния всех объектов
        SR_NODISCARD bool IsInterested(uint32_t player, const ZoneCell& cell) const;
        SR_NODISCARD ZoneCell GetZoneCell(const NetworkPose& pose) const;
        /// Сервер: новый владелец у себя и у всех
        void ChangeOwner(NetworkObject* pObject, uint32_t owner);
        bool HandleOwner(NetworkMessageReader& reader);

        /// Толчок чужого объекта: клиент отправляет серверу, сервер отдает клетку толкнувшему (TakeOverZone),
        /// а если нельзя - применяет у себя или пересылает владельцу
        void SendPush(const NetworkObject* pObject, const SR_MATH_NS::FVector3& velocity);
        bool HandlePush(SR_NETWORK_NS::TransportEvent& event, NetworkMessageReader& reader);
        /// Сервер: объекты сцены в клетке объекта переходят к игроку, который его толкает, - дальше он симулирует их
        /// сам, без задержки на пересылку толчков. Недавно переданный объект не забирается: два игрока, толкающие
        /// одно и то же, не перебрасывают владение каждый толчок. false - владелец не сменился
        bool TakeOverZone(NetworkObject* pObject, uint32_t player);
        /// Испорченное сообщение или нарушение протокола: сервер отключает клиента
        void RejectMessage(SR_NETWORK_NS::ConnectionId connection);

        void RemovePeer(SR_NETWORK_NS::ConnectionId connection);
        SR_NODISCARD bool HasPeer(SR_NETWORK_NS::ConnectionId connection) const;
        /// INVALID_CONNECTION_ID в target - всем, кроме except
        bool SendData(SR_NETWORK_NS::ConnectionId target, SR_NETWORK_NS::ConnectionId except, const SR_UTILS_NS::SerializedValue& message);
        bool SendRaw(SR_NETWORK_NS::ConnectionId target, SR_NETWORK_NS::ConnectionId except, const uint8_t* pData, SR_UTILS_NS::SizeType size,
            SR_NETWORK_NS::NetworkChannel channel = SR_NETWORK_NS::NetworkChannel::Reliable);

        /// Клиент: объявляет новые свои объекты, отправляет состояние своих
        void UpdateOwnObjects(float_t dt);
        void SendWelcome(SR_NETWORK_NS::ConnectionId connection);
        void SendExistingObjects(SR_NETWORK_NS::ConnectionId connection);
        /// Сообщение Spawn в m_sendBuffer
        bool WriteSpawn(const NetworkObject* pObject);
        /// Свой объект: новое состояние серверу (клиент) или получателям объекта (сервер)
        void SendState(NetworkObject* pObject);
        /// Сервер: текущее состояние своей копии объекта одному игроку
        void SendLastState(NetworkObject* pObject, uint32_t player);
        /// Запись сообщения State в m_stateEntry
        void WriteStateEntry(const NetworkObject* pObject, const NetworkPose& pose, uint32_t sequence);
        /// Сервер: запись State получателям объекта (NetworkObject::m_interestedPlayers), кроме except
        void ForwardState(const NetworkObject* pObject, const uint8_t* pEntry, SR_UTILS_NS::SizeType size, SR_NETWORK_NS::ConnectionId except);
        /// Записи State одному соединению копятся до конца кадра (FlushStates) и уходят одним сообщением,
        /// которое помещается в датаграмму
        void QueueState(SR_NETWORK_NS::ConnectionId connection, const uint8_t* pEntry, SR_UTILS_NS::SizeType size);
        void FlushStates();
        /// Сервер: объекты ушедшего игрока удаляются у всех
        void DespawnPlayerObjects(uint32_t player);

        NetworkObject* SpawnObject(uint64_t networkId, uint32_t owner, SR_UTILS_NS::StringView prefab, const NetworkPose& pose);
        /// Удаляет только объекты, созданные этой сессией
        void DestroyObject(uint64_t networkId);
        /// Конец сессии: созданные ею объекты удаляются, свои снова не в сети
        void ReleaseObjects();

    private:
        /// @property @tooltip(Size of a zone cell, meters. Objects of one cell are simulated by one player)
        float_t m_zoneSize = 32.f;
        /// @property @tooltip(A player gets zones within this many cells around their characters)
        uint32_t m_zoneRadius = 1;
        /// @property @tooltip(A player receives states of objects within this many zone cells around their characters. Not less than zoneRadius)
        uint32_t m_interestRadius = 4;

        NetworkRole m_role = NetworkRole::None;
        SR_NETWORK_NS::SimulatedTransport* m_pTransport = nullptr;
        SR_NETWORK_NS::SimulatedConditions m_simulatedNetwork;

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

        float_t m_clockSyncTimer = 0.f;
        float_t m_sentTimeScale = -1.f;
        bool m_sentPaused = false;

        /// Секунды с начала сессии, реальное время
        double_t m_sessionTime = 0.0;

        float_t m_zoneTimer = 0.f;
        SR_UTILS_NS::Vector<ZoneObject> m_zoneObjects;
        SR_UTILS_NS::Vector<ZoneObserver> m_zoneObservers;
        SR_UTILS_NS::Vector<uint32_t> m_interestedPlayers;

        SR_UTILS_NS::Vector<StateBatch> m_stateBatches;
        SR_UTILS_NS::Vector<uint8_t> m_stateEntry;

        TrafficCounter m_sentTraffic;
        TrafficCounter m_receivedTraffic;
        TrafficCounter m_sentTrafficPerSecond;
        TrafficCounter m_receivedTrafficPerSecond;
        float_t m_trafficTimer = 0.f;

        bool m_isDrawZones = false;
        float_t m_drawZonesTimer = 0.f;
        SR_UTILS_NS::Vector<uint64_t> m_zoneDebugIds;

    };
}

#endif //SR_ENGINE_CORE_NETWORK_SESSION_H
