//
// Created by Monika on 03.12.2026.
//

#include <Engine/Network/NetworkObject.h>
#include <Engine/Network/NetworkMessageStream.h>
#include <Engine/Network/NetworkSession.h>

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

    void NetworkObject::OnEnable() {
        Register(TryGetScene());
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
            if (pSession->IsClient() && pSession->GetLocalPlayer() == m_owner) {
                return true;
            }
        }

        return false;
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
            && reader.ReadFloat(w);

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
        m_sequence = 0;
        m_sendTimer = 0.f;
        m_time = 0.0;
        m_snapshots.clear();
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

        auto&& pSystem = SR_UTILS_NS::CelestialSystem::Find(pScene);
        if (auto&& pBody = pSystem ? pSystem->GetReferenceBody() : nullptr) {
            if (auto&& pBodyObject = pBody->GetGameObject()) {
                /// У опорного тела оси сцены - оси тела: поворот передается как есть
                pose.frame = pBodyObject->GetName();
                pose.position = pSystem->SceneToBody(pBody, position);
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
        if (!m_snapshots.empty() && static_cast<int32_t>(sequence - m_sequence) <= 0) {
            return;
        }

        m_sequence = sequence;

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
