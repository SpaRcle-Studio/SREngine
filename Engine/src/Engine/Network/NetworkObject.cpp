//
// Created by Monika on 03.12.2026.
//

#include <Engine/Network/NetworkObject.h>
#include <Engine/Network/NetworkMessageStream.h>
#include <Engine/Network/NetworkSession.h>
#include <Engine/Engine.h>

#include <Physics/3D/Rigidbody3D.h>

#include <Utils/Common/Numeric.h>
#include <Utils/Common/StoreUtils.h>
#include <Utils/ECS/GameObject.h>
#include <Utils/ECS/Transform.h>
#include <Utils/World/CelestialSystem.h>
#include <Utils/World/FloatingOrigin.h>
#include <Utils/World/Scene.h>
#include <Utils/FileSystem/PathDataAccessor.h>

#include <Codegen/NetworkObject.generated.hpp>

namespace SR_CORE_NS {
    /// С запасом больше задержки интерполяции при любой разумной частоте отправки
    static constexpr SR_UTILS_NS::SizeType MAX_SNAPSHOTS = 32;

    /// Старший бит sceneId: ID созданных в игре объектов (номер игрока << 32 | счетчик) с ним не совпадают
    static constexpr uint64_t SCENE_ID_FLAG = 1ull << 63;

    void NetworkObject::OnEnable() {
        auto&& pScene = TryGetScene();

        /// Только при редактировании: в игре новый ID не совпал бы с ID у других участников
        auto&& pEngine = static_cast<Engine*>(SR_UTILS_NS::StoreUtils::Temp::GetPointer("Engine", nullptr));
        if (pEngine && pEngine->GetEditor() && !pEngine->IsActive()) {
            AssignSceneId(pScene);
        }

        Register(pScene);
        Super::OnEnable();
    }

    void NetworkObject::OnDisable() {
        Unregister();
        Super::OnDisable();
    }

    void NetworkObject::OnDestroy() {
        Unregister();
        Super::OnDestroy();
    }

    void NetworkObject::Update(float_t dt) {
        UpdateBody();

        if (IsNetworked() && !IsMine()) {
            UpdateInterpolation(dt);
        }

        Super::Update(dt);
    }

    bool NetworkObject::IsMine() const {
        if (!IsNetworked()) {
            return true;
        }

        auto&& pScene = TryGetScene();
        if (!pScene) {
            return false;
        }

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkSession>()) {
            auto&& pSession = static_cast<const NetworkSession*>(pComponent);
            if (m_owner == 0 && pSession->IsServer()) {
                return true;
            }

            if (m_owner != 0 && pSession->IsClient() && pSession->GetLocalPlayer() == m_owner) {
                return true;
            }
        }

        return false;
    }

    NetworkObject* NetworkObject::FindSceneObject(const SR_WORLD_NS::Scene* pScene, uint64_t sceneId) {
        if (!pScene || sceneId == 0) {
            return nullptr;
        }

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);
            if (pObject->IsSceneObject() && pObject->m_sceneId == sceneId) {
                return pObject;
            }
        }

        return nullptr;
    }

    void NetworkObject::AssignSceneId(SR_WORLD_NS::Scene* pScene) {
        if (!m_prefab.empty()) {
            m_sceneId = 0;
            return;
        }

        if (!pScene) {
            return;
        }

        if (m_sceneId != 0 && !FindSceneObject(pScene, m_sceneId)) {
            return;
        }

        do {
            m_sceneId = SR_UTILS_NS::Random::Instance().UInt64() | SCENE_ID_FLAG;
        }
        while (FindSceneObject(pScene, m_sceneId));
    }

    NetworkObject* NetworkObject::Find(const SR_WORLD_NS::Scene* pScene, uint64_t networkId) {
        if (!pScene || networkId == 0) {
            return nullptr;
        }

        for (auto&& pComponent : pScene->GetActiveComponents<NetworkObject>()) {
            auto&& pObject = static_cast<NetworkObject*>(pComponent);
            if (pObject->m_networkId == networkId) {
                return pObject;
            }
        }

        return nullptr;
    }

    void NetworkObject::WritePose(NetworkMessageWriter& writer, const NetworkPose& pose) {
        writer.WriteString(pose.frame.ToStringView());
        writer.WriteDouble(pose.position.x);
        writer.WriteDouble(pose.position.y);
        writer.WriteDouble(pose.position.z);
        writer.WriteFloat(pose.rotation.x);
        writer.WriteFloat(pose.rotation.y);
        writer.WriteFloat(pose.rotation.z);
        writer.WriteFloat(pose.rotation.w);
        writer.WriteFloat(pose.linearVelocity.x);
        writer.WriteFloat(pose.linearVelocity.y);
        writer.WriteFloat(pose.linearVelocity.z);
        writer.WriteFloat(pose.angularVelocity.x);
        writer.WriteFloat(pose.angularVelocity.y);
        writer.WriteFloat(pose.angularVelocity.z);
    }

    bool NetworkObject::ReadPose(NetworkMessageReader& reader, NetworkPose& pose) {
        SR_UTILS_NS::StringView frame;
        if (!reader.ReadString(frame)) {
            return false;
        }

        float_t x = 0.f;
        float_t y = 0.f;
        float_t z = 0.f;
        float_t w = 1.f;

        const bool isRead = reader.ReadDouble(pose.position.x)
            && reader.ReadDouble(pose.position.y)
            && reader.ReadDouble(pose.position.z)
            && reader.ReadFloat(x)
            && reader.ReadFloat(y)
            && reader.ReadFloat(z)
            && reader.ReadFloat(w)
            && reader.ReadFloat(pose.linearVelocity.x)
            && reader.ReadFloat(pose.linearVelocity.y)
            && reader.ReadFloat(pose.linearVelocity.z)
            && reader.ReadFloat(pose.angularVelocity.x)
            && reader.ReadFloat(pose.angularVelocity.y)
            && reader.ReadFloat(pose.angularVelocity.z);

        if (!isRead) {
            return false;
        }

        pose.frame = frame.empty() ? SR_UTILS_NS::StringAtom() : SR_UTILS_NS::StringAtom(frame);
        pose.rotation = SR_MATH_NS::Quaternion(x, y, z, w).NormalizeSafe();

        return true;
    }

    void NetworkObject::Register(SR_WORLD_NS::Scene* pScene) {
        if (m_pRegisteredScene || !pScene) {
            return;
        }

        pScene->RegisterActiveComponent(this);
        m_pRegisteredScene = pScene;
    }

    void NetworkObject::Unregister() {
        if (!m_pRegisteredScene) {
            return;
        }

        m_pRegisteredScene->UnregisterActiveComponent(this);
        m_pRegisteredScene = nullptr;
    }

    void NetworkObject::Attach(uint64_t networkId, uint32_t owner) {
        m_networkId = networkId;
        m_owner = owner;
        m_ownerHoldEnd = 0.0;
        m_interestedPlayers.clear();
        m_sequence = 0;
        m_isSequenceReset = false;
        m_sendTimer = 0.f;
        m_time = 0.0;
        m_snapshots.clear();
        m_pendingPush = SR_MATH_NS::FVector3();
        m_pushTimer = 0.f;
    }

    void NetworkObject::SetOwner(uint32_t owner) {
        if (m_owner == owner) {
            return;
        }

        m_owner = owner;
        m_isSequenceReset = true;
        m_sendTimer = 0.f;
        m_pendingPush = SR_MATH_NS::FVector3();
    }

    void NetworkObject::SetObserver(bool isObserver) {
        m_isObserver = isObserver;
    }

    SR_UTILS_NS::StringAtom NetworkObject::GetSceneFrame(SR_WORLD_NS::Scene* pScene) {
        auto&& pSystem = SR_UTILS_NS::CelestialSystem::Find(pScene);
        if (auto&& pReference = pSystem ? pSystem->GetReferenceBody() : nullptr) {
            if (auto&& pReferenceObject = pReference->GetGameObject()) {
                return pReferenceObject->GetName();
            }
        }

        return SR_UTILS_NS::StringAtom();
    }

    bool NetworkObject::TakePush(float_t dt, SR_MATH_NS::FVector3& velocity) {
        if (auto&& pBody = GetBody()) {
            const SR_MATH_NS::FVector3 push = pBody->TakeKinematicPush();
            if (push.SqrMagnitude() > m_pendingPush.SqrMagnitude()) {
                m_pendingPush = push;
            }
        }

        m_pushTimer -= dt;
        if (m_pushTimer > 0.f || m_pendingPush.SqrMagnitude() < 1e-8f) {
            return false;
        }

        m_pushTimer = 1.f / SR_MAX(m_sendRate, 1.f);
        velocity = m_pendingPush;
        m_pendingPush = SR_MATH_NS::FVector3();

        return true;
    }

    void NetworkObject::ApplyPush(SR_UTILS_NS::StringAtom frame, const SR_MATH_NS::FVector3& velocity) {
        auto&& pBody = GetBody();
        if (!pBody || pBody->IsKinematic()) {
            return;
        }

        SR_MATH_NS::Quaternion frameRotation;
        if (!GetFrameRotation(TryGetScene(), frame, frameRotation)) {
            return;
        }

        const SR_MATH_NS::FVector3 target = frameRotation * velocity;
        const float_t targetSpeed = std::sqrt(target.SqrMagnitude());
        if (targetSpeed < 1e-4f) {
            return;
        }

        /// Как локальный толчок персонажа: разгон до скорости, уже движущееся быстрее тело не ускоряется.
        /// Повторные запросы за время пинга поэтому не складываются
        const SR_MATH_NS::FVector3 direction = target / targetSpeed;
        const float_t currentSpeed = SR_MATH_NS::FVector3::Dot(pBody->GetLinearVelocity(), direction);
        if (currentSpeed < targetSpeed) {
            pBody->AddLinearVelocity(direction * (targetSpeed - currentSpeed));
        }
    }

    void NetworkObject::Detach() {
        Attach(0, 0);
    }

    bool NetworkObject::GetPose(NetworkPose& pose) const {
        if (!IsAttached()) {
            return false;
        }

        auto&& pTransform = GetTransform();
        auto&& pScene = TryGetScene();
        if (!pTransform || !pScene) {
            return false;
        }

        const SR_MATH_NS::FVector3 position = pTransform->GetGlobalTranslation();
        pose.rotation = pTransform->GetGlobalRotation();

        /// Оси системы отсчета ниже совпадают с осями сцены: скорости передаются как есть
        auto&& pBody = GetBody();
        if (pBody && !pBody->IsKinematic()) {
            pose.linearVelocity = pBody->GetLinearVelocity();
            pose.angularVelocity = pBody->GetAngularVelocity();
        }
        else {
            pose.linearVelocity = SR_MATH_NS::FVector3();
            pose.angularVelocity = SR_MATH_NS::FVector3();
        }

        auto&& pSystem = SR_UTILS_NS::CelestialSystem::Find(pScene);
        if (auto&& pReference = pSystem ? pSystem->GetReferenceBody() : nullptr) {
            if (auto&& pReferenceObject = pReference->GetGameObject()) {
                /// У опорного тела оси сцены - оси тела: поворот передается как есть
                pose.frame = pReferenceObject->GetName();
                pose.position = pSystem->SceneToBody(pReference, position);
                return true;
            }
        }

        pose.frame = SR_UTILS_NS::StringAtom();
        pose.position = SR_UTILS_NS::FloatingOrigin::FindAbsolute(pScene, position);

        return true;
    }

    void NetworkObject::ApplyPose(const NetworkPose& pose) {
        if (IsAttached()) {
            ApplyPose(TryGetScene(), GetTransform(), pose);
        }
    }

    void NetworkObject::ApplyPose(SR_WORLD_NS::Scene* pScene, SR_UTILS_NS::Transform* pTransform, const NetworkPose& pose) {
        if (!pTransform || !pScene) {
            return;
        }

        if (pose.frame.empty()) {
            pTransform->SetGlobalTranslation(SR_UTILS_NS::FloatingOrigin::FindLocal(pScene, pose.position));
            pTransform->SetGlobalRotation(pose.rotation);
            return;
        }

        auto&& pSystem = SR_UTILS_NS::CelestialSystem::Find(pScene);
        auto&& pBody = pSystem ? pSystem->FindBody(pose.frame) : nullptr;
        if (!pBody) {
            return;
        }

        pTransform->SetGlobalTranslation(pSystem->BodyToScene(pBody, pose.position));
        pTransform->SetGlobalRotation(pSystem->BodyToSceneRotation(pBody, pose.rotation));
    }

    bool NetworkObject::GetFrameRotation(SR_WORLD_NS::Scene* pScene, SR_UTILS_NS::StringAtom frame, SR_MATH_NS::Quaternion& rotation) {
        if (frame.empty()) {
            rotation = SR_MATH_NS::Quaternion::Identity();
            return true;
        }

        auto&& pSystem = SR_UTILS_NS::CelestialSystem::Find(pScene);
        auto&& pBody = pSystem ? pSystem->FindBody(frame) : nullptr;
        if (!pBody) {
            return false;
        }

        rotation = pSystem->BodyToSceneRotation(pBody, SR_MATH_NS::Quaternion::Identity());
        return true;
    }

    bool NetworkObject::FrameToScene(SR_WORLD_NS::Scene* pScene, SR_UTILS_NS::StringAtom frame, const SR_MATH_NS::Vector3<double_t>& point,
        SR_MATH_NS::FVector3& position, SR_MATH_NS::Quaternion& rotation
    ) {
        if (!pScene) {
            return false;
        }

        if (frame.empty()) {
            position = SR_UTILS_NS::FloatingOrigin::FindLocal(pScene, point);
            rotation = SR_MATH_NS::Quaternion::Identity();
            return true;
        }

        auto&& pSystem = SR_UTILS_NS::CelestialSystem::Find(pScene);
        auto&& pBody = pSystem ? pSystem->FindBody(frame) : nullptr;
        if (!pBody) {
            return false;
        }

        position = pSystem->BodyToScene(pBody, point);
        rotation = pSystem->BodyToSceneRotation(pBody, SR_MATH_NS::Quaternion::Identity());

        return true;
    }

    SR_PTYPES_NS::Rigidbody3D* NetworkObject::GetBody() const {
        if (!IsAttached()) {
            return nullptr;
        }

        auto&& pGameObject = GetGameObject();
        if (!pGameObject) {
            return nullptr;
        }

        return pGameObject->GetComponent<SR_PTYPES_NS::Rigidbody3D>().Get();
    }

    void NetworkObject::UpdateBody() {
        const bool isFollowing = IsNetworked() && !IsMine();
        if (isFollowing == m_isBodyFollowing) {
            return;
        }

        auto&& pBody = GetBody();
        if (!pBody) {
            return;
        }

        m_isBodyFollowing = isFollowing;
        pBody->SetCollectKinematicPush(isFollowing);

        if (isFollowing) {
            m_isBodyKinematic = pBody->IsKinematic();
            pBody->SetIsKinematic(true);
            /// Состояния, полученные до того, как объект стал своим, вернули бы его туда, где он был тогда
            m_snapshots.clear();
            return;
        }

        pBody->SetIsKinematic(m_isBodyKinematic);

        if (m_isBodyKinematic || m_snapshots.empty()) {
            return;
        }

        /// Объект стал своим (передача владения): симуляция продолжается с последнего полученного движения
        auto&& last = m_snapshots.back().pose;
        SR_MATH_NS::Quaternion frameRotation;
        if (GetFrameRotation(TryGetScene(), last.frame, frameRotation)) {
            pBody->SetLinearVelocity(frameRotation * last.linearVelocity);
            pBody->SetAngularVelocity(frameRotation * last.angularVelocity);
        }
    }

    bool NetworkObject::UpdateSendTimer(float_t dt) {
        m_sendTimer -= dt;
        if (m_sendTimer > 0.f) {
            return false;
        }

        /// Долг после длинного кадра не копится: одна отправка, а не пачка
        m_sendTimer = SR_MAX(m_sendTimer + 1.f / SR_MAX(m_sendRate, 1.f), 0.f);

        return true;
    }

    void NetworkObject::AddSnapshot(uint32_t sequence, const NetworkPose& pose) {
        /// Разность со знаком - сравнение с учетом переполнения номера
        if (!m_isSequenceReset && !m_snapshots.empty() && static_cast<int32_t>(sequence - m_sequence) <= 0) {
            return;
        }

        m_sequence = sequence;
        m_isSequenceReset = false;

        if (m_snapshots.size() >= MAX_SNAPSHOTS) {
            m_snapshots.erase(m_snapshots.begin());
        }

        auto&& snapshot = m_snapshots.emplace_back();
        snapshot.time = m_time;
        snapshot.pose = pose;
    }

    void NetworkObject::UpdateInterpolation(float_t dt) {
        m_time += static_cast<double_t>(dt);

        if (m_snapshots.empty()) {
            return;
        }

        const double_t renderTime = m_time - static_cast<double_t>(m_interpolationDelay);

        while (m_snapshots.size() > 1 && m_snapshots[1].time <= renderTime) {
            m_snapshots.erase(m_snapshots.begin());
        }

        auto&& from = m_snapshots[0];
        if (m_snapshots.size() == 1 || renderTime <= from.time) {
            ApplyPose(from.pose);
            return;
        }

        auto&& to = m_snapshots[1];

        /// Владелец сменил опорное тело: между разными системами отсчета не интерполируется
        if (!(from.pose.frame == to.pose.frame)) {
            ApplyPose(from.pose);
            return;
        }

        const double_t factor = SR_CLAMP((renderTime - from.time) / (to.time - from.time), 0.0, 1.0);

        NetworkPose pose;
        pose.frame = to.pose.frame;
        /// Vector3::Lerp считает во float: абсолютные координаты потеряли бы точность
        pose.position = from.pose.position + (to.pose.position - from.pose.position) * factor;
        pose.rotation = SR_MATH_NS::Quaternion::Slerp(from.pose.rotation, to.pose.rotation, static_cast<float_t>(factor));

        ApplyPose(pose);
    }
}
