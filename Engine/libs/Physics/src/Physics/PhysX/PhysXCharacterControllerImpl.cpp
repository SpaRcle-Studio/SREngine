//
// Created by Monika on 26.03.2026.
//

#include <Physics/PhysX/PhysXCharacterControllerImpl.h>
#include <Physics/PhysX/PhysXUtils.h>
#include <Physics/Rigidbody.h>

#include <Enum/CharacterControllerCollisionFlags.hpp>

namespace SR_PHYSICS_NS {
    class GroundQueryFilter final : public physx::PxQueryFilterCallback {
    public:
        explicit GroundQueryFilter(const physx::PxActor* ignoreActor)
            : m_ignoreActor(ignoreActor)
        {}

        physx::PxQueryHitType::Enum preFilter(
            const physx::PxFilterData& filterData,
            const physx::PxShape* shape,
            const physx::PxRigidActor* actor,
            physx::PxHitFlags& queryFlags
        ) override {
            if (actor == m_ignoreActor) {
                return physx::PxQueryHitType::eNONE;
            }
            return physx::PxQueryHitType::eBLOCK;
        }

        physx::PxQueryHitType::Enum postFilter(const physx::PxFilterData& filterData, const physx::PxQueryHit& hit) override {
            return physx::PxQueryHitType::eBLOCK;
        }

    private:
        const physx::PxActor* m_ignoreActor;
    };

    class GroundSweepCallback final : public physx::PxSweepCallback {
    public:
        GroundSweepCallback(physx::PxSweepHit* hits, physx::PxU32 maxHits)
            : physx::PxSweepCallback(hits, maxHits)
        {}

        bool processTouches(const physx::PxSweepHit* buffer, physx::PxU32 nbHits) override {
            for (physx::PxU32 i = 0; i < nbHits; ++i) {
                auto&& pActor = buffer[i].actor;
                auto&& pUserData = pActor ? static_cast<RigidActorUserData*>(pActor->userData) : nullptr;

                if (!hasHit || buffer[i].distance < hit.distance) {
                    hit = buffer[i];
                    hasHit = true;
                }
            }

            return true;
        }

        void finalizeQuery() override {
            if (hasBlock) {
                hit = block;
                hasHit = true;
            }
        }

        physx::PxSweepHit hit{};
        bool hasHit = false;
    };

    class ControllerPushReport final : public physx::PxUserControllerHitReport {
    public:
        void onShapeHit(const physx::PxControllerShapeHit& hit) override {
            auto&& pDynamic = hit.actor ? hit.actor->is<physx::PxRigidDynamic>() : nullptr;
            if (!pDynamic || !hit.controller) {
                return;
            }

            /// Кинематическое тело копит толчок, если его ведущий об этом попросил (Rigidbody::SetCollectKinematicPush)
            SR_PTYPES_NS::Rigidbody* pKinematicBody = nullptr;
            if (pDynamic->getRigidBodyFlags() & physx::PxRigidBodyFlag::eKINEMATIC) {
                auto&& pBodyData = static_cast<RigidActorUserData*>(pDynamic->userData);
                if (!pBodyData || !pBodyData->pUserData || pBodyData->type != RigidActorUserData::Type::Rigidbody) {
                    return;
                }

                pKinematicBody = static_cast<SR_PTYPES_NS::Rigidbody*>(pBodyData->pUserData);
                if (!pKinematicBody->IsCollectKinematicPush()) {
                    return;
                }
            }

            auto&& pUserData = static_cast<RigidActorUserData*>(hit.controller->getUserData());
            if (!pUserData || !pUserData->pUserData || pUserData->type != RigidActorUserData::Type::CharacterController) {
                return;
            }

            auto&& pController = static_cast<CharacterController*>(pUserData->pUserData);
            auto&& pImpl = static_cast<PhysXCharacterControllerImpl*>(pController->GetImpl());
            const float_t strength = pController->GetConfig().pushStrength;
            const float_t deltaTime = pImpl ? pImpl->GetMoveDeltaTime() : 0.f;
            if (strength <= 0.f || deltaTime <= 0.f) {
                return;
            }

            /// Только вдоль поверхности: стоящий на теле персонаж не вдавливает его вниз
            const physx::PxVec3 up = hit.controller->getUpDirection();
            physx::PxVec3 direction = hit.dir - up * hit.dir.dot(up);
            if (direction.magnitudeSquared() < 1e-6f) {
                return;
            }
            direction.normalize();

            /// Разгон до скорости, а не импульс на каждом касании: иначе толчок зависел бы от числа шагов физики
            const float_t targetSpeed = hit.length / deltaTime * strength;

            /// Скорость кинематического тела задает не толчок: до нее разгонит тот, кто тело симулирует
            if (pKinematicBody) {
                pKinematicBody->AddKinematicPush(SR_PHYSICS_UTILS_NS::PxV3ToFV3(direction * targetSpeed));
                return;
            }

            const float_t currentSpeed = pDynamic->getLinearVelocity().dot(direction);
            if (currentSpeed >= targetSpeed) {
                return;
            }

            const physx::PxVec3 impulse = direction * ((targetSpeed - currentSpeed) * pDynamic->getMass());

            const physx::PxVec3 position(static_cast<float_t>(hit.worldPos.x), static_cast<float_t>(hit.worldPos.y), static_cast<float_t>(hit.worldPos.z));
            physx::PxRigidBodyExt::addForceAtPos(*pDynamic, impulse, position, physx::PxForceMode::eIMPULSE);
        }

        void onControllerHit(const physx::PxControllersHit& hit) override {
        }

        void onObstacleHit(const physx::PxControllerObstacleHit& hit) override {
        }
    };

    physx::PxUserControllerHitReport* PhysXCharacterControllerImpl::GetHitReport() {
        static ControllerPushReport report;
        return &report;
    }

    CharacterControllerCollisionFlags PhysXCharacterControllerImpl::Move(const SR_MATH_NS::FVector3& displacement, float_t skinWidth, float_t deltaTime) {
        if (!m_pxController) {
            return CharacterControllerCollisionFlags::None;
        }

        m_moveDeltaTime = deltaTime;

        physx::PxControllerFilters filters = physx::PxControllerFilters();

        const auto pxDisplacement = SR_PHYSICS_UTILS_NS::FV3ToPxV3(displacement);
        const auto pxSkinWidth = skinWidth;
        const auto pxDeltaTime = deltaTime;

        const auto collisionFlags = m_pxController->move(pxDisplacement, pxSkinWidth, pxDeltaTime, filters);

        CharacterControllerCollisionFlags result = CharacterControllerCollisionFlags::None;

        if (collisionFlags & physx::PxControllerCollisionFlag::eCOLLISION_SIDES) {
            result |= CharacterControllerCollisionFlags::Sides;
        }
        if (collisionFlags & physx::PxControllerCollisionFlag::eCOLLISION_UP) {
            result |= CharacterControllerCollisionFlags::Up;
        }
        if (collisionFlags & physx::PxControllerCollisionFlag::eCOLLISION_DOWN) {
            result |= CharacterControllerCollisionFlags::Down;
        }

        return result;
    }

    void PhysXCharacterControllerImpl::Synchronize() {
        SR_TRACY_ZONE;

        auto&& pTransform = m_controller->GetTransform();
        if (!pTransform) {
            return;
        }

        // Получаем позицию и ориентацию капсулы из PhysX
        const physx::PxTransform& globalPose = m_pxController->getActor()->getGlobalPose();

        SR_MATH_NS::FVector3 physxPosition(globalPose.p.x, globalPose.p.y, globalPose.p.z);
        //SR_MATH_NS::Quaternion physxRotation(globalPose.q.x, globalPose.q.y, globalPose.q.z, globalPose.q.w);

        // --------------------------------------------------
        // Синхронизируем позицию напрямую, логика в FixedUpdate должна видеть настоящую физическую позицию
        SR_MATH_NS::FVector3 position = physxPosition - m_controller->GetConfig().offset;

        /// Трансформ поменяли извне (телепорт, редактор): контроллер переносится к нему, иначе позиция вернулась бы
        /// к физической; интерполировать от старой позиции нельзя
        const SR_MATH_NS::FVector3 transformPosition = pTransform->GetGlobalTranslation();
        const bool isMovedOutside = m_hasPhysicsPosition && transformPosition != m_writtenPosition;
        if (isMovedOutside) {
            position = transformPosition;
            m_pxController->setPosition(SR_PHYSICS_UTILS_NS::FV3ToPxV3Extended(position + m_controller->GetConfig().offset));
        }

        m_prevPhysicsPosition = (m_hasPhysicsPosition && !isMovedOutside) ? m_physicsPosition : position;
        m_physicsPosition = position;
        m_hasPhysicsPosition = true;

        pTransform->SetGlobalTranslation(position);
        m_writtenPosition = pTransform->GetGlobalTranslation();

        // --------------------------------------------------
        // Визуальный поворот: добавляем фиксированный оффсет
        // PhysX капсула стоит по Y, модель смотрит вдоль Z
        //static const SR_MATH_NS::Quaternion modelOffset = SR_MATH_NS::Quaternion::FromAxisAngle(
        //    SR_MATH_NS::FVector3(0, 0, 1), SR_DEG(-SR_PI / 2.0)
        //);

        // Итоговая ориентация для визуала
        //pTransform->SetRotation(modelOffset * physxRotation);

        // --------------------------------------------------
        // Обновляем внутренние матрицы трансформа
        m_controller->UpdateMatrix(true);

        // Сохраняем текущие трансформации для внутреннего состояния
        m_translation = m_controller->GetTranslation();
        m_rotation = m_controller->GetRotation();

        Super::Synchronize();
    }

    void PhysXCharacterControllerImpl::Interpolate(const float_t alpha) {
        SR_TRACY_ZONE;

        if (!m_hasPhysicsPosition || !m_controller->GetConfig().interpolate) {
            return;
        }

        auto&& pTransform = m_controller->GetTransform();
        if (!pTransform) {
            return;
        }

        /// Трансформ поменяли извне после шага - не перетираем его, следующий Synchronize начнёт с новой позиции
        if (pTransform->GetGlobalTranslation() != m_writtenPosition) {
            return;
        }

        const SR_MATH_NS::FVector3 position = m_prevPhysicsPosition + (m_physicsPosition - m_prevPhysicsPosition) * SR_CLAMP01(alpha);

        pTransform->SetGlobalTranslation(position);
        m_writtenPosition = pTransform->GetGlobalTranslation();
    }

    void PhysXCharacterControllerImpl::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        if (!m_hasPhysicsPosition) {
            return;
        }

        m_prevPhysicsPosition -= delta;
        m_physicsPosition -= delta;

        /// Сравнение с трансформом точное: берём его фактическое значение после сдвига, а не m_writtenPosition - delta,
        /// иначе ошибка округления выглядела бы как телепорт и сбивала интерполяцию
        if (auto&& pTransform = m_controller->GetTransform()) {
            m_writtenPosition = pTransform->GetGlobalTranslation();
        }
        else {
            m_writtenPosition -= delta;
        }
    }

    bool PhysXCharacterControllerImpl::IsGrounded() const {
        SR_TRACY_ZONE;

        if (!m_pxController) {
            return false;
        }

        auto&& position = SR_PHYSICS_UTILS_NS::PxExtendedV3ToPxV3(m_pxController->getFootPosition());
        auto&& pScene = m_pxController->getScene();
        auto&& config = m_controller->GetConfig();
        const physx::PxVec3 up = m_pxController->getUpDirection();

        const float_t groundProbeRadius = config.radius * 1.0f;
        const float_t minGroundNormalY = cosf(SR_MATH_NS::ToRad(config.slopeLimit));

        physx::PxSphereGeometry geometry(groundProbeRadius);
        physx::PxTransform pose(position - up * config.groundProbeOffset);

        physx::PxSweepHit hits[16];
        GroundSweepCallback callback(hits, 16);

        physx::PxQueryFilterData filterData;
        filterData.flags = physx::PxQueryFlag::eSTATIC | physx::PxQueryFlag::eDYNAMIC | physx::PxQueryFlag::ePREFILTER;

        GroundQueryFilter filter(m_pxController->getActor());

        const bool hasHit = pScene->sweep(
            geometry,
            pose,
            -up,
            config.groundProbeDistance,
            callback,
            physx::PxHitFlag::eDEFAULT,
            filterData,
            &filter
        );

        if (!hasHit || !callback.hasHit) {
            return false;
        }

        return callback.hit.normal.dot(up) >= minGroundNormalY;
    }

    void PhysXCharacterControllerImpl::SetUpDirection(const SR_MATH_NS::FVector3& up) {
        if (m_pxController) {
            m_pxController->setUpDirection(SR_PHYSICS_UTILS_NS::FV3ToPxV3(up));
        }
    }
}
