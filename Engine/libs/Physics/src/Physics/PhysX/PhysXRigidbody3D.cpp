//
// Created by Monika on 25.11.2022.
//

#include <Physics/PhysX/PhysXRigidbody3D.h>
#include <Physics/PhysX/PhysXLibraryImpl.h>

namespace SR_PTYPES_NS {
    PhysXRigidbody3DImpl::~PhysXRigidbody3DImpl() {
        if (m_rigidActor) {
            m_rigidActor->release();
            m_rigidActor = nullptr;
        }
    }

    void* PhysXRigidbody3DImpl::GetHandle() const noexcept {
        return m_rigidActor;
    }

    void PhysXRigidbody3DImpl::UpdateInertia() {
        SR_TRACY_ZONE;

        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            physx::PxRigidBodyExt::updateMassAndInertia(*pRigidBody, m_rigidbody->GetMass());

            if (auto&& centerOfMass = m_rigidbody->GetCenterOfMassOffset(); !centerOfMass.Empty()) {
                physx::PxTransform cm = pRigidBody->getCMassLocalPose();
                cm.p += physx::PxVec3(centerOfMass.x, centerOfMass.y, centerOfMass.z);
                pRigidBody->setCMassLocalPose(cm);
            }
        }
    }

    bool PhysXRigidbody3DImpl::InitBody() {
        SR_TRACY_ZONE;

        if (!Super::InitBody()) {
            SRHalt("failed to init base body!");
            return false;
        }

        auto&& pPhysics = m_rigidbody->GetLibrary<PhysXLibraryImpl>()->GetPxPhysics();
        if (!pPhysics) {
            SRHalt("pPhysics is nullptr!");
            return false;
        }

        m_rigidbodyTranslation = m_rigidbody->GetTranslation();
        m_rigidbodyRotation = m_rigidbody->GetRotation();

        if (m_rigidActor) {
            m_rigidActor->release();
            m_rigidActor = nullptr;
        }

        if (m_rigidbody->IsStatic()) {
            m_rigidActor = pPhysics->createRigidStatic(physx::PxTransform(physx::PxVec3(0.f, 0.f, 0.f)));
        }
        else {
            m_rigidActor = pPhysics->createRigidDynamic(physx::PxTransform(physx::PxVec3(0.f, 0.f, 0.f)));
        }

        if (!m_rigidActor) {
            SR_ERROR("PhysXRigidbody3D::InitBody() : failed to create rigid body!");
            return false;
        }

        m_rigidActor->setActorFlag(physx::PxActorFlag::eDISABLE_GRAVITY, !m_rigidbody->IsUseGravity());

        //if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
        //    pRigidBody->setRigidBodyFlag(physx::PxRigidBodyFlag::eENABLE_CCD, false);
        //    pRigidBody->setLinearDamping(0.f);
        //    pRigidBody->setAngularDamping(0.f);
        //}

        UpdateLocks();
        UpdateKinematic();

        m_userData.pUserData = (void*)m_rigidbody;
        m_userData.type = RigidActorUserData::Type::Rigidbody;
        m_rigidActor->userData = &m_userData;

        m_rigidbody->UpdateMatrix(true);
        m_rigidbody->SetShapeDirty(true);

        /// проверяем именно на Updated, так как остальные варианты тут недопустимы
        if (m_rigidbody->UpdateShape() != RBUpdShapeRes::Updated) {
            SR_ERROR("PhysXRigidbody3D::InitBody() : shape is not updated!");
            return false;
        }

        /// Актор новый и без форм. UpdateShape прикрепляет их только если сами формы пересоздавались:
        /// при повторном включении тела (меш уже закукан, например чанк террейна вернулся в зону физики)
        /// актор оставался пустым - коллизии не было, а тело считалось готовым
        if (!UpdateShapeInternal()) {
            SR_ERROR("PhysXRigidbody3D::InitBody() : failed to attach shapes!");
            return false;
        }
        m_rigidbody->UpdateMatrix(true);

        UpdateInertia();

        return true;
    }

    void PhysXRigidbody3DImpl::AddLinearVelocity(const SR_MATH_NS::FVector3& velocity) {
        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            pRigidBody->setLinearVelocity(pRigidBody->getLinearVelocity() + SR_PHYSICS_UTILS_NS::FV3ToPxV3(velocity));
        }
    }

    void PhysXRigidbody3DImpl::AddAngularVelocity(const SR_MATH_NS::FVector3& velocity) {
        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            pRigidBody->setAngularVelocity(pRigidBody->getAngularVelocity() + SR_PHYSICS_UTILS_NS::FV3ToPxV3(velocity));
        }
    }

    void PhysXRigidbody3DImpl::SetLinearVelocity(const SR_MATH_NS::FVector3 &velocity) {
        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            pRigidBody->setLinearVelocity(SR_PHYSICS_UTILS_NS::FV3ToPxV3(velocity));
        }
    }

    void PhysXRigidbody3DImpl::SetAngularVelocity(const SR_MATH_NS::FVector3 &velocity) {
        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            pRigidBody->setAngularVelocity(SR_PHYSICS_UTILS_NS::FV3ToPxV3(velocity));
        }
    }

    SR_MATH_NS::FVector3 PhysXRigidbody3DImpl::GetLinearVelocity() const {
        if (!m_rigidActor) {
            return SR_MATH_NS::FVector3();
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            return SR_PHYSICS_UTILS_NS::PxV3ToFV3(pRigidBody->getLinearVelocity());
        }

        return SR_MATH_NS::FVector3();
    }

    SR_MATH_NS::FVector3 PhysXRigidbody3DImpl::GetAngularVelocity() const {
        if (!m_rigidActor) {
            return SR_MATH_NS::FVector3();
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            return SR_PHYSICS_UTILS_NS::PxV3ToFV3(pRigidBody->getAngularVelocity());
        }

        return SR_MATH_NS::FVector3();
    }

    bool PhysXRigidbody3DImpl::UpdateMatrix(bool force) {
        if (!Super::UpdateMatrix(force)) {
            return false;
        }

        auto&& translation = m_rigidbody->GetTranslation(); // + m_rigidbody->GetCenterDirection();

        physx::PxTransform transform;

        SR_MATH_NS::Quaternion q;

        //if (m_rigidbody->GetCollisionShape()->GetType() == ShapeType::Capsule3D) {
        //    q = m_rigidbody->GetRotation().RotateZ(90);
        //}
        //else {
            q = m_rigidbody->GetRotation();
        //}

        transform.p = physx::PxVec3(translation.x, translation.y, translation.z);
        transform.q = physx::PxQuat(q.X(), q.Y(), q.Z(), q.W());

        /// Цель, а не телепорт: за шаг тело проходит путь со скоростью, и динамические тела на пути толкаются
        auto&& pDynamic = m_rigidActor->is<physx::PxRigidDynamic>();
        if (pDynamic && m_rigidbody->IsKinematic() && pDynamic->getScene()) {
            pDynamic->setKinematicTarget(transform);
        }
        else {
            m_rigidActor->setGlobalPose(transform);
        }

        // TODO: воостановить для редактора ClearForces();

        return true;
    }

    bool PhysXRigidbody3DImpl::UpdateShapeInternal() {
        SR_TRACY_ZONE;

        if (!m_rigidActor) {
            SRHalt("m_rigidActor is nullptr!");
            return false;
        }

        const uint32_t shapesCount = m_rigidActor->getNbShapes();
        if (shapesCount > 0) {
            SR_UTILS_NS::Vector<physx::PxShape*> shapes;
            shapes.resize(shapesCount);
            m_rigidActor->getShapes(shapes.data(), shapesCount);
            for (auto&& pShape : shapes) {
                m_rigidActor->detachShape(*pShape);
            }
        }

        for (auto&& pShape : m_rigidbody->GetShapes()) {
            if (!pShape) {
                SRHalt("PhysXRigidbody3D::UpdateShapeInternal() : shape is nullptr!");
                return false;
            }

            const SR_UTILS_NS::Vector<void*>& handles = pShape->GetHandles();
            for (auto&& pHandle : handles) {
                if (!pHandle) {
                    SRHalt("PhysXRigidbody3D::UpdateShapeInternal() : shape handle is nullptr!");
                    return false;
                }
                if (!m_rigidActor->attachShape(*(physx::PxShape *)pHandle)) {
                    SRHalt("PhysXRigidbody3D::UpdateShapeInternal() : failed to attach shape!");
                    return false;
                }
            }
        }

        return true;
    }

    void PhysXRigidbody3DImpl::UpdateKinematic() {
        if (!m_rigidActor) {
            return;
        }

        auto&& pDynamic = m_rigidActor->is<physx::PxRigidDynamic>();
        if (!pDynamic) {
            return;
        }

        const bool isKinematic = m_rigidbody->IsKinematic();
        pDynamic->setRigidBodyFlag(physx::PxRigidBodyFlag::eKINEMATIC, isKinematic);

        auto&& pScene = pDynamic->getScene();
        if (!pScene) {
            return;
        }

        /// Пары фильтруются при создании: без этого ставшее динамическим тело не решало бы контакты с соседями,
        /// которые были отфильтрованы как пары двух кинематических тел. Заодно будит актор
        pScene->resetFiltering(*pDynamic);
    }

    void PhysXRigidbody3DImpl::SetLinearLock(const SR_MATH_NS::BVector3& lock) {
        Super::SetLinearLock(lock);
        UpdateLocks();
    }
    void PhysXRigidbody3DImpl::SetAngularLock(const SR_MATH_NS::BVector3& lock) {
        Super::SetAngularLock(lock);
        UpdateLocks();
    }

    void PhysXRigidbody3DImpl::UpdateLocks() {
        SR_TRACY_ZONE;

        if (!m_rigidActor) {
            return;
        }

        if (auto&& pDynamic = m_rigidActor->is<physx::PxRigidDynamic>()) {
            auto&& flags = static_cast<physx::PxRigidDynamicLockFlags>(0);
            auto&& linearLock = GetRigidbody<Rigidbody3D>()->GetLinearLock();
            auto&& angularLock = GetRigidbody<Rigidbody3D>()->GetAngularLock();

            if (linearLock.X()) { flags |= physx::PxRigidDynamicLockFlag::eLOCK_LINEAR_X; }
            if (linearLock.Y()) { flags |= physx::PxRigidDynamicLockFlag::eLOCK_LINEAR_Y; }
            if (linearLock.Z()) { flags |= physx::PxRigidDynamicLockFlag::eLOCK_LINEAR_Z; }

            if (angularLock.X()) { flags |= physx::PxRigidDynamicLockFlag::eLOCK_ANGULAR_X; }
            if (angularLock.Y()) { flags |= physx::PxRigidDynamicLockFlag::eLOCK_ANGULAR_Y; }
            if (angularLock.Z()) { flags |= physx::PxRigidDynamicLockFlag::eLOCK_ANGULAR_Z; }

            pDynamic->setRigidDynamicLockFlags(flags);
        }
    }

    void PhysXRigidbody3DImpl::ClearForces() {
        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>(); pRigidBody && pRigidBody->getScene()) {
            pRigidBody->clearForce();
            pRigidBody->setLinearVelocity(physx::PxVec3(0, 0, 0));
            pRigidBody->setAngularVelocity(physx::PxVec3(0, 0, 0));
        }
        Super::ClearForces();
    }

    void PhysXRigidbody3DImpl::Synchronize() {
        if (!m_rigidActor || !m_isSyncAllowed) {
            return;
        }

        auto&& pTransform = m_rigidbody->GetTransform();
        if (!pTransform) {
            return;
        }

        /// Кинематическое тело ведет трансформ, физика его не двигает: поза только отправляется в физику
        if (m_rigidbody->IsKinematic()) {
            m_rigidbody->UpdateMatrix();
            m_rigidbodyTranslation = m_rigidbody->GetTranslation();
            m_rigidbodyRotation = m_rigidbody->GetRotation();
            Super::Synchronize();
            return;
        }

        auto&& globalPose = m_rigidActor->getGlobalPose();

        auto&& rigidbodyTranslation = SR_MATH_NS::FVector3(globalPose.p.x, globalPose.p.y, globalPose.p.z);
        auto&& rigidbodyRotation = SR_MATH_NS::Quaternion(globalPose.q.x, globalPose.q.y, globalPose.q.z, globalPose.q.w);

        //if (m_rigidbody->GetType() == ShapeType::Capsule3D) {
        //    rigidbodyRotation = rigidbodyRotation.RotateZ(-90);
        //}

        /// ------------------------------------------------------------------------------------------------------------

        auto&& pRigidbody3D = static_cast<Rigidbody3D*>(m_rigidbody);

        SR_MATH_NS::FVector3 deltaTranslation(SR_MATH_NS::Unit(0));
        SR_MATH_NS::Quaternion deltaQuaternion(SR_MATH_NS::Quaternion::Identity());

        bool changed = false;

        if (m_rigidbodyTranslation.IsFinite()) {
            deltaTranslation = (rigidbodyTranslation) - m_rigidbodyTranslation;
        }

        if (!deltaTranslation.IsEquals(SR_MATH_NS::FVector3(SR_MATH_NS::Unit(0)), SR_MATH_NS::Unit(0.001))) {
            pTransform->GlobalTranslate(deltaTranslation);
            changed = true;
        }

        if (pRigidbody3D->GetAngularLock() != SR_MATH_NS::BVector3(true)) {
            if (m_rigidbodyRotation.IsFinite()) {
                deltaQuaternion = rigidbodyRotation * m_rigidbodyRotation.Inverse();
            }

            if (!deltaQuaternion.IsEquals(SR_MATH_NS::FVector3(SR_MATH_NS::Unit(0)), SR_MATH_NS::Unit(0.0001))) {
                pTransform->SetRotation(rigidbodyRotation);
                changed = true;
                // TODO: maybe use? pTransform->Rotate(deltaQuaternion);
            }
        }

        if (changed) {
            m_rigidbody->UpdateMatrix(true);
        }

        m_rigidbodyTranslation = m_rigidbody->GetTranslation();
        m_rigidbodyRotation = m_rigidbody->GetRotation();

        Super::Synchronize();
    }

    void PhysXRigidbody3DImpl::AddImpulse(const SR_MATH_NS::FVector3& impulse) {
        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            pRigidBody->addForce(SR_PHYSICS_UTILS_NS::FV3ToPxV3(impulse), physx::PxForceMode::eIMPULSE);
        }
    }

    void PhysXRigidbody3DImpl::AddForce(const SR_MATH_NS::FVector3& force) {
        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            pRigidBody->addForce(SR_PHYSICS_UTILS_NS::FV3ToPxV3(force), physx::PxForceMode::eFORCE);
        }
    }

    void PhysXRigidbody3DImpl::AddTorque(const SR_MATH_NS::FVector3& torque) {
        if (!m_rigidActor) {
            return;
        }

        if (auto&& pRigidBody = m_rigidActor->is<physx::PxRigidBody>()) {
            pRigidBody->addTorque(SR_PHYSICS_UTILS_NS::FV3ToPxV3(torque));
        }
    }
}
