//
// Created by Monika on 03.12.2026.
//

#ifndef SR_ENGINE_CORE_NETWORK_OBJECT_H
#define SR_ENGINE_CORE_NETWORK_OBJECT_H

#include <Engine/stdInclude.h>

#include <Utils/ECS/Component.h>
#include <Utils/Math/Quaternion.h>
#include <Utils/FileSystem/Path.h>

namespace SR_PTYPES_NS {
    class Rigidbody3D;
}

namespace SR_CORE_NS {
    class NetworkSession;
    class NetworkMessageWriter;
    class NetworkMessageReader;

    /// Состояние объекта, понятное любому участнику: в системе отсчета небесного тела (frame - имя объекта тела,
    /// CelestialSystem::SceneToBody) или, без небесных тел, в абсолютных координатах (FloatingOrigin), frame пустой.
    /// Поворот и скорости - в осях этой системы
    struct NetworkPose {
        SR_UTILS_NS::StringAtom frame;
        SR_MATH_NS::Vector3<double_t> position;
        SR_MATH_NS::Quaternion rotation;
        SR_MATH_NS::FVector3 linearVelocity;
        SR_MATH_NS::FVector3 angularVelocity;
    };

    /// Объект, который видят все участники сессии. Состояние (положение корня и скорости физического тела) отправляет
    /// только владелец, у остальных объект следует за полученными состояниями с задержкой interpolationDelay,
    /// а его Rigidbody3D на это время кинематический: тело не симулируется дважды, а персонажи о него ударяются.
    /// Два вида объектов:
    /// - с prefab: созданный в этом процессе объявляет остальным клиентская сессия сцены после подключения, владелец -
    ///   игрок этого клиента, у остальных объект создается из prefab;
    /// - объект сцены (без prefab): есть у всех, кто загрузил файл сцены, и находится по sceneId - постоянному ID,
    ///   который назначается в редакторе. Владельца выбирает сервер по зонам: игрок рядом (isObserver) или никто.
    /// Пока объект не в сети, им управляет этот процесс (IsMine).
    /// Персонаж, упершийся в чужой объект, не двигает его сам: толчок (Rigidbody::TakeKinematicPush) уходит серверу.
    /// Объект сцены сервер отдает толкнувшему вместе с клеткой зоны, иначе толчок пересылается владельцу.
    /// Свойства компонентов объекта с тегом replicated (в C++ - "@replicated", у полей скриптов - "[replicated]")
    /// владелец отправляет при изменении, остальные получают их значения
    /// @category(Network)
    class NetworkObject : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        SR_CLASS()
        friend class NetworkSession;
        friend class NetworkZones;
    public:
        /// Объект никто не симулирует: у всех он стоит на месте (в зоне нет игроков)
        static constexpr uint32_t NO_OWNER = UINT32_MAX;

        /// Тег свойства, значение которого уходит по сети
        SR_NODISCARD static const SR_UTILS_NS::StringAtom& GetReplicatedTag();

    public:
        void OnEnable() override;
        void OnDisable() override;
        void OnDestroy() override;
        void Update(float_t dt) override;

        /// В редакторе - чтобы назначить sceneId
        SR_NODISCARD bool ExecuteInEditMode() const override { return true; }

        /// Объектом управляет этот процесс: объект не в сети, принадлежит игроку этого процесса или серверу
        /// этого процесса
        /// @method @evaluate
        SR_NODISCARD bool IsMine() const;
        /// @method @evaluate
        SR_NODISCARD bool IsNetworked() const noexcept { return m_networkId != 0; }
        /// Игрок-владелец (NetworkSession::GetLocalPlayer у его клиента), 0 - сервер или не в сети, NO_OWNER - никто
        /// @method @evaluate
        SR_NODISCARD uint32_t GetOwner() const noexcept { return m_owner; }
        /// false - объект никто не симулирует (NO_OWNER)
        /// @method @evaluate
        SR_NODISCARD bool HasOwner() const noexcept { return m_owner != NO_OWNER; }
        /// @method @evaluate
        SR_NODISCARD bool IsSceneObject() const noexcept { return m_sceneId != 0 && m_prefab.empty(); }
        /// @method @evaluate
        SR_NODISCARD bool IsObserver() const noexcept { return m_isObserver; }

        SR_NODISCARD uint64_t GetNetworkId() const noexcept { return m_networkId; }
        SR_NODISCARD uint64_t GetSceneId() const noexcept { return m_sceneId; }
        SR_NODISCARD const SR_UTILS_NS::Path& GetPrefab() const noexcept { return m_prefab; }

        /// Зарегистрированный объект сцены с этим сетевым ID
        SR_NODISCARD static NetworkObject* Find(const SR_WORLD_NS::Scene* pScene, uint64_t networkId);
        SR_NODISCARD static NetworkObject* FindSceneObject(const SR_WORLD_NS::Scene* pScene, uint64_t sceneId);

        static void WritePose(NetworkMessageWriter& writer, const NetworkPose& pose);
        static bool ReadPose(NetworkMessageReader& reader, NetworkPose& pose);

        /// Точка сцены в системе отсчета состояний (NetworkPose::frame и position), одинаковой у всех участников
        static void SceneToFrame(SR_WORLD_NS::Scene* pScene, const SR_MATH_NS::FVector3& position, SR_UTILS_NS::StringAtom& frame,
            SR_MATH_NS::Vector3<double_t>& point);
        /// Точка системы отсчета состояния в координатах сцены и поворот осей системы в оси сцены
        static bool FrameToScene(SR_WORLD_NS::Scene* pScene, SR_UTILS_NS::StringAtom frame, const SR_MATH_NS::Vector3<double_t>& point,
            SR_MATH_NS::FVector3& position, SR_MATH_NS::Quaternion& rotation);

    private:
        struct Snapshot {
            double_t time = 0.0;
            NetworkPose pose;
        };

        /// Значение реплицируемого свойства в байтах: свой объект - последнее отправленное, чужой - последнее примененное
        struct ReplicatedValue {
            uint32_t id = 0;
            SR_UTILS_NS::Vector<uint8_t> data;
        };

    private:
        /// Сессия регистрирует созданный ею объект сразу: OnEnable придет позже, а сообщения об объекте - в этом же кадре.
        /// Компоненты из префаба получают родителя только при PostLoad, поэтому сцена передается явно
        void Register(SR_WORLD_NS::Scene* pScene);
        void Unregister();

        /// Новый sceneId, если его нет или он такой же, как у другого объекта сцены (объект скопировали)
        void AssignSceneId(SR_WORLD_NS::Scene* pScene);

        void Attach(uint64_t networkId, uint32_t owner);
        /// Объект снова не в сети
        void Detach();
        /// Передача владения: состояния нового владельца нумеруются по-своему, первое из них принимается
        void SetOwner(uint32_t owner);
        void SetPrefab(const SR_UTILS_NS::Path& prefab) { m_prefab = prefab; }
        void SetObserver(bool isObserver);

        /// Система отсчета состояний этой сцены: имя опорного небесного тела или пусто
        SR_NODISCARD static SR_UTILS_NS::StringAtom GetSceneFrame(SR_WORLD_NS::Scene* pScene);
        /// Чужой объект: скорость, до которой персонажи этого процесса разгоняют тело (Rigidbody::TakeKinematicPush),
        /// не чаще sendRate. false - отправлять нечего
        bool TakePush(float_t dt, SR_MATH_NS::FVector3& velocity);
        /// Свой объект: толчок от другого участника, velocity - в осях системы отсчета frame
        void ApplyPush(SR_UTILS_NS::StringAtom frame, const SR_MATH_NS::FVector3& velocity);

        /// false - компонент еще не присоединен к объекту
        SR_NODISCARD bool GetPose(NetworkPose& pose) const;
        void ApplyPose(const NetworkPose& pose);
        static void ApplyPose(SR_WORLD_NS::Scene* pScene, SR_UTILS_NS::Transform* pTransform, const NetworkPose& pose);
        /// Поворот из осей системы отсчета состояния в оси сцены, false - такой системы в сцене нет
        static bool GetFrameRotation(SR_WORLD_NS::Scene* pScene, SR_UTILS_NS::StringAtom frame, SR_MATH_NS::Quaternion& rotation);

        /// Пора ли владельцу отправлять состояние
        bool UpdateSendTimer(float_t dt);
        SR_NODISCARD uint32_t NextSequence() noexcept { return ++m_sequence; }
        /// Старые и повторные состояния (у хоста одно состояние приходит и серверу, и клиенту) отбрасываются
        void AddSnapshot(uint32_t sequence, const NetworkPose& pose);
        void UpdateInterpolation(float_t dt);

        /// Записи "ID свойства, байты значения" реплицируемых свойств в сообщение Properties: все или только изменившиеся
        /// с прошлой записи без isFull. Полный набор (новому получателю) отправленными не считается: остальные
        /// получат изменение обычной записью. Возвращает число записей
        uint32_t WriteProperties(NetworkMessageWriter& writer, bool isFull);
        /// Записи до конца сообщения, false - испорченные данные. Незнакомое или не прочитавшееся значение пропускается
        bool ReadProperties(NetworkMessageReader& reader);
        /// callback(свойство, объект свойств, ID). ID одинаков у всех участников: хеш класса свойств (у скрипта - его
        /// класс), номера среди компонентов того же класса и имени свойства
        void ForEachReplicatedProperty(const SR_HTYPES_NS::Function<void(const SR_UTILS_NS::Reflection::Property&, SR_UTILS_NS::SRClass*, uint32_t)>& callback) const;
        ReplicatedValue& GetReplicatedValue(uint32_t id);
        static void SerializeProperty(const SR_UTILS_NS::Reflection::Value& value, SR_UTILS_NS::Vector<uint8_t>& bytes);
        static bool DeserializeProperty(SR_UTILS_NS::Reflection::Value& value, const uint8_t* pData, uint32_t size);

        SR_NODISCARD SR_PTYPES_NS::Rigidbody3D* GetBody() const;
        /// Чужой объект - тело кинематическое, свой - как было; ставший своим продолжает движение с последней скоростью
        void UpdateBody();

    private:
        /// @property @tooltip(Prefab that other participants create for this object. Without it the object is not announced)
        /// @customArgs(pick: enabled, filter name: Prefab, relative: resources)
        /// @customArg(filter value: prefab)
        SR_UTILS_NS::Path m_prefab;
        /// @property @tooltip(How many times per second the owner sends the state)
        float_t m_sendRate = 20.f;
        /// @property @tooltip(Others show the object this many seconds in the past to interpolate between received states)
        float_t m_interpolationDelay = 0.1f;
        /// @property @readOnly @tooltip(Network id of an object without a prefab, the same for everyone who loaded this scene. Assigned in the editor, save the scene after adding the component)
        uint64_t m_sceneId = 0;
        /// @property @tooltip(The owner is present near this object, the server gives simulation of nearby zones to them. Set on player characters)
        bool m_isObserver = false;

        SR_WORLD_NS::Scene* m_pRegisteredScene = nullptr;

        uint64_t m_networkId = 0;
        uint32_t m_owner = 0;
        /// Сервер: время сессии, до которого толчок не забирает объект у владельца (NetworkZones::TakeOver)
        double_t m_ownerHoldEnd = 0.0;
        /// Сервер: игроки, которым пересылаются состояния объекта (NetworkZones::Update)
        SR_UTILS_NS::Vector<uint32_t> m_interestedPlayers;
        /// Свой объект - номер последнего отправленного состояния, чужой - последнего принятого
        uint32_t m_sequence = 0;
        bool m_isSequenceReset = false;
        float_t m_sendTimer = 0.f;

        SR_MATH_NS::FVector3 m_pendingPush;
        float_t m_pushTimer = 0.f;

        double_t m_time = 0.0;
        SR_UTILS_NS::Vector<Snapshot> m_snapshots;

        SR_UTILS_NS::Vector<ReplicatedValue> m_replicatedValues;
        SR_UTILS_NS::Vector<uint8_t> m_propertyBytes;

        /// Тело сделано кинематическим, потому что объект чужой; m_isBodyKinematic - каким оно было до этого
        bool m_isBodyFollowing = false;
        bool m_isBodyKinematic = false;

    };
}

#endif //SR_ENGINE_CORE_NETWORK_OBJECT_H
