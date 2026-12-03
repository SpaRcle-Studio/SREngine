//
// Created by Monika on 03.12.2026.
//

#ifndef SR_ENGINE_CORE_NETWORK_OBJECT_H
#define SR_ENGINE_CORE_NETWORK_OBJECT_H

#include <Engine/stdInclude.h>

#include <Utils/ECS/Component.h>
#include <Utils/Math/Quaternion.h>
#include <Utils/FileSystem/Path.h>

namespace SR_CORE_NS {
    class NetworkSession;
    class NetworkMessageWriter;
    class NetworkMessageReader;

    /// Положение объекта, понятное любому участнику: в системе отсчета небесного тела (frame - имя объекта тела,
    /// CelestialSystem::SceneToBody) или, без небесных тел, в абсолютных координатах (FloatingOrigin), frame пустой
    struct NetworkPose {
        SR_UTILS_NS::StringAtom frame;
        SR_MATH_NS::Vector3<double_t> position;
        SR_MATH_NS::Quaternion rotation;
    };

    /// Объект, который видят все участники сессии. Состояние (пока - положение корня) отправляет только владелец,
    /// у остальных объект создается из prefab и следует за полученными состояниями с задержкой interpolationDelay.
    /// Объект с prefab, созданный в этом процессе, объявляет остальным клиентская сессия сцены после подключения,
    /// владелец - игрок этого клиента. Пока объект не в сети, им управляет этот процесс (IsMine)
    /// @category(Network)
    class NetworkObject : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        SR_CLASS()
        friend class NetworkSession;
    public:
        void OnEnable() override;
        void OnDisable() override;
        void OnDestroy() override;
        void Update(float_t dt) override;

        /// Объектом управляет этот процесс: объект не в сети или принадлежит игроку этого процесса
        /// @method @evaluate
        SR_NODISCARD bool IsMine() const;
        /// @method @evaluate
        SR_NODISCARD bool IsNetworked() const noexcept { return m_networkId != 0; }
        /// Игрок-владелец (NetworkSession::GetLocalPlayer у его клиента), 0 - не в сети
        /// @method @evaluate
        SR_NODISCARD uint32_t GetOwner() const noexcept { return m_owner; }

        SR_NODISCARD uint64_t GetNetworkId() const noexcept { return m_networkId; }
        SR_NODISCARD const SR_UTILS_NS::Path& GetPrefab() const noexcept { return m_prefab; }

        /// Зарегистрированный объект сцены с этим сетевым ID
        SR_NODISCARD static NetworkObject* Find(const SR_WORLD_NS::Scene* pScene, uint64_t networkId);

        static void WritePose(NetworkMessageWriter& writer, const NetworkPose& pose);
        static bool ReadPose(NetworkMessageReader& reader, NetworkPose& pose);

    private:
        struct Snapshot {
            double_t time = 0.0;
            NetworkPose pose;
        };

    private:
        /// Сессия регистрирует созданный ею объект сразу: OnEnable придет позже, а сообщения об объекте - в этом же кадре.
        /// Компоненты из префаба получают родителя только при PostLoad, поэтому сцена передается явно
        void Register(SR_WORLD_NS::Scene* pScene);
        void Unregister();

        void Attach(uint64_t networkId, uint32_t owner);
        /// Объект снова не в сети
        void Detach();
        void SetPrefab(const SR_UTILS_NS::Path& prefab) { m_prefab = prefab; }

        /// false - компонент еще не присоединен к объекту
        SR_NODISCARD bool GetPose(NetworkPose& pose) const;
        void ApplyPose(const NetworkPose& pose);
        static void ApplyPose(SR_WORLD_NS::Scene* pScene, SR_UTILS_NS::Transform* pTransform, const NetworkPose& pose);
        /// Пора ли владельцу отправлять состояние
        bool UpdateSendTimer(float_t dt);
        SR_NODISCARD uint32_t NextSequence() noexcept { return ++m_sequence; }
        /// Старые и повторные состояния (у хоста одно состояние приходит и серверу, и клиенту) отбрасываются
        void AddSnapshot(uint32_t sequence, const NetworkPose& pose);
        void UpdateInterpolation(float_t dt);

    private:
        /// @property @tooltip(Prefab that other participants create for this object. Without it the object is not announced)
        /// @customArgs(pick: enabled, filter name: Prefab, relative: resources)
        /// @customArg(filter value: prefab)
        SR_UTILS_NS::Path m_prefab;
        /// @property @tooltip(How many times per second the owner sends the state)
        float_t m_sendRate = 20.f;
        /// @property @tooltip(Others show the object this many seconds in the past to interpolate between received states)
        float_t m_interpolationDelay = 0.1f;

        SR_WORLD_NS::Scene* m_pRegisteredScene = nullptr;

        uint64_t m_networkId = 0;
        uint32_t m_owner = 0;
        /// Свой объект - номер последнего отправленного состояния, чужой - последнего принятого
        uint32_t m_sequence = 0;
        float_t m_sendTimer = 0.f;

        double_t m_time = 0.0;
        SR_UTILS_NS::Vector<Snapshot> m_snapshots;

    };
}

#endif //SR_ENGINE_CORE_NETWORK_OBJECT_H
