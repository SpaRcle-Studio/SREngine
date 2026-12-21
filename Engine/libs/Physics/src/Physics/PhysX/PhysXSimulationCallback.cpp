//
// Created by innerviewer on 21.01.2023.
//

#include <Physics/PhysX/PhysXSimulationCallback.h>
#include <Physics/Rigidbody.h>
#include <Physics/CharacterController.h>

#include <Utils/ECS/GameObject.h>
#include <Utils/Common/CollisionData.h>

namespace SR_PHYSICS_NS {
    /**
    This method handles only RigidBody-RigidBody collisions and calls the OnCollisionEnter/OnCollisionStay/OnCollisionExit method as appropriate.
     */
    void ContactReportCallback::onContact(const physx::PxContactPairHeader& pairHeader, const physx::PxContactPair* pairs, physx::PxU32 nbPairs)
    {
        SR_TRACY_ZONE;

        const physx::PxU32 bufferSize = 64;
        physx::PxContactPairPoint contacts[bufferSize];

        auto point = physx::PxVec3(0);
        auto impulse = physx::PxVec3(0);

        /// Отчёты, отданные при Flush, относятся к телам, удалённым в этом кадре: их компоненты уже могут быть уничтожены
        if (m_isFlushing) {
            return;
        }

        for (physx::PxU32 i = 0; i < nbPairs; i++) {
            physx::PxU32 nbContacts = pairs[i].extractContacts(contacts, bufferSize);

            for (physx::PxU32 j = 0; j < nbContacts; j++) {
                point += contacts[j].position;
                impulse += contacts[j].impulse;
            }

            point /= nbContacts > 0 ? nbContacts : 1.f;
            impulse /= nbContacts > 0 ? nbContacts : 1.f;

            const physx::PxContactPair& cp = pairs[i];

            auto shape1 = reinterpret_cast<SR_PTYPES_NS::CollisionShape*>(cp.shapes[0]->userData);
            auto shape2 = reinterpret_cast<SR_PTYPES_NS::CollisionShape*>(cp.shapes[1]->userData);

            SR_UTILS_NS::CollisionData data = { };

            SR_PTYPES_NS::Rigidbody* rigidbody1 = shape1 ? shape1->GetRigidbody() : nullptr;
            SR_PTYPES_NS::Rigidbody* rigidbody2 = shape2 ? shape2->GetRigidbody() : nullptr;

            const SR_UTILS_NS::SceneObject* pSceneObject1 = rigidbody1 ? rigidbody1->GetSceneObject().Get() : nullptr;
            const SR_UTILS_NS::SceneObject* pSceneObject2 = rigidbody2 ? rigidbody2->GetSceneObject().Get() : nullptr;

            data.point = SR_PHYSICS_UTILS_NS::PxV3ToFV3(point);
            data.impulse = SR_PHYSICS_UTILS_NS::PxV3ToFV3(impulse);
            data.pHandler = rigidbody2;

            if (pSceneObject1) {
                for (auto&& pComponent : pSceneObject1->GetComponents()) {
                    if (pComponent == rigidbody1) {
                        continue;
                    }
                    else {
                        if (cp.events & physx::PxPairFlag::eNOTIFY_TOUCH_FOUND) {
                            pComponent->OnCollisionEnter(data);
                        }
                        if (cp.events & physx::PxPairFlag::eNOTIFY_TOUCH_PERSISTS) {
                            pComponent->OnCollisionStay(data);
                        }
                        if (cp.events & physx::PxPairFlag::eNOTIFY_TOUCH_LOST) {
                            pComponent->OnCollisionExit(data);
                        }
                    }
                }
            }

            data.pHandler = rigidbody1;

            if (pSceneObject2) {
                for (auto&& pComponent : pSceneObject2->GetComponents()){
                    if (pComponent == rigidbody2){
                        continue;
                    }
                    else {
                        if (cp.events & physx::PxPairFlag::eNOTIFY_TOUCH_FOUND) {
                            pComponent->OnCollisionEnter(data);
                        }
                        if (cp.events & physx::PxPairFlag::eNOTIFY_TOUCH_PERSISTS) {
                            pComponent->OnCollisionStay(data);
                        }
                        if (cp.events & physx::PxPairFlag::eNOTIFY_TOUCH_LOST) {
                            pComponent->OnCollisionExit(data);
                        }
                    }
                }
            }
        }
    }
    void ContactReportCallback::onTrigger(physx::PxTriggerPair* pairs, physx::PxU32 count) {
        SR_TRACY_ZONE;

        for (physx::PxU32 i = 0; i < count; ++i) {
            const physx::PxTriggerPair& pair = pairs[i];

            /// Указатели удалённых форм ещё совпадают с записанными парами, но разыменовывать их нельзя
            const bool isShapeRemoved = pair.flags & (physx::PxTriggerPairFlag::eREMOVED_SHAPE_TRIGGER | physx::PxTriggerPairFlag::eREMOVED_SHAPE_OTHER);

            if (pair.status & physx::PxPairFlag::eNOTIFY_TOUCH_FOUND) {
                if (isShapeRemoved) {
                    continue;
                }

                if (FindTriggerPair(pair.triggerShape, pair.otherShape) < 0) {
                    m_triggerPairs.emplace_back(TriggerPair{ pair.triggerShape, pair.otherShape, true });
                }

                InvokeTrigger(pair.triggerShape, pair.otherShape, TriggerEvent::Enter);
            }
            else if (pair.status & physx::PxPairFlag::eNOTIFY_TOUCH_LOST) {
                const int64_t index = FindTriggerPair(pair.triggerShape, pair.otherShape);
                if (index >= 0) {
                    m_triggerPairs.erase(m_triggerPairs.begin() + index);
                }

                if (isShapeRemoved) {
                    continue;
                }

                InvokeTrigger(pair.triggerShape, pair.otherShape, TriggerEvent::Exit);
            }
        }
    }

    void ContactReportCallback::DispatchTriggerStay() {
        SR_TRACY_ZONE;

        for (SR_UTILS_NS::SizeType i = 0; i < m_triggerPairs.size(); ++i) {
            TriggerPair& pair = m_triggerPairs[i];
            if (pair.isFoundThisStep) {
                pair.isFoundThisStep = false;
                continue;
            }

            InvokeTrigger(pair.pTriggerShape, pair.pOtherShape, TriggerEvent::Stay);
        }
    }

    void ContactReportCallback::InvokeTrigger(physx::PxShape* pTriggerShape, physx::PxShape* pOtherShape, TriggerEvent event) const {
        auto&& pTriggerCollisionShape = static_cast<SR_PTYPES_NS::CollisionShape*>(pTriggerShape->userData);
        if (!pTriggerCollisionShape) {
            SRHaltOnce0();
            return;
        }

        /// Компонент, уничтоженный в этом кадре, уже без родителя, а его актор уходит из мира только в Flush
        SR_PTYPES_NS::Rigidbody* pTriggerRigidbody = pTriggerCollisionShape->GetRigidbody();
        if (!pTriggerRigidbody || !pTriggerRigidbody->TryGetParent()) {
            return;
        }

        SR_UTILS_NS::Component* pOtherComponent = nullptr;
        void* pOtherHandler = nullptr;

        if (auto&& pOtherCollisionShape = static_cast<SR_PTYPES_NS::CollisionShape*>(pOtherShape->userData)) {
            SR_PTYPES_NS::Rigidbody* pRigidbody = pOtherCollisionShape->GetRigidbody();
            pOtherComponent = pRigidbody;
            pOtherHandler = pRigidbody;
        }
        else {
            auto&& pActor = pOtherShape->getActor();
            auto&& pUserData = pActor ? static_cast<RigidActorUserData*>(pActor->userData) : nullptr;
            if (!pUserData || !pUserData->pUserData || pUserData->type != RigidActorUserData::Type::CharacterController) {
                SRHaltOnce0();
                return;
            }

            auto&& pController = static_cast<SR_PHYSICS_NS::CharacterController*>(pUserData->pUserData);
            pOtherComponent = pController;
            pOtherHandler = pController;
        }

        if (!pOtherComponent || !pOtherComponent->TryGetParent()) {
            return;
        }

        auto&& pTriggerObject = pTriggerRigidbody->GetSceneObject();
        auto&& pOtherObject = pOtherComponent->GetSceneObject();
        if (!pTriggerObject || !pOtherObject) {
            SRHaltOnce0();
            return;
        }

        SR_UTILS_NS::CollisionData data = { };

        data.pHandler = pOtherHandler;
        InvokeTriggerOnObject(pTriggerObject.Get(), pTriggerRigidbody, data, event);

        data.pHandler = pTriggerRigidbody;
        InvokeTriggerOnObject(pOtherObject.Get(), pOtherComponent, data, event);
    }

    void ContactReportCallback::InvokeTriggerOnObject(const SR_UTILS_NS::SceneObject* pObject, const SR_UTILS_NS::Component* pSkip,
        const SR_UTILS_NS::CollisionData& data, TriggerEvent event)
    {
        for (auto&& pComponent : pObject->GetComponents()) {
            if (pComponent.Get() == pSkip) {
                continue;
            }

            switch (event) {
                case TriggerEvent::Enter:
                    pComponent->OnTriggerEnter(data);
                    break;
                case TriggerEvent::Stay:
                    pComponent->OnTriggerStay(data);
                    break;
                case TriggerEvent::Exit:
                    pComponent->OnTriggerExit(data);
                    break;
            }
        }
    }

    int64_t ContactReportCallback::FindTriggerPair(const physx::PxShape* pTriggerShape, const physx::PxShape* pOtherShape) const {
        for (SR_UTILS_NS::SizeType i = 0; i < m_triggerPairs.size(); ++i) {
            if (m_triggerPairs[i].pTriggerShape == pTriggerShape && m_triggerPairs[i].pOtherShape == pOtherShape) {
                return static_cast<int64_t>(i);
            }
        }
        return -1;
    }
}