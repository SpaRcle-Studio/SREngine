//
// Created by innerviewer on 21.01.2023.
//

#ifndef SR_ENGINE_PHYSXSIMULATIONCALLBACK_H
#define SR_ENGINE_PHYSXSIMULATIONCALLBACK_H

#include <Physics/PhysX/PhysXUtils.h>

namespace SR_UTILS_NS {
    struct CollisionData;
    class SceneObject;
    class Component;
}

namespace SR_PHYSICS_NS {
    class ContactReportCallback : public physx::PxSimulationEventCallback {
        enum class TriggerEvent : uint8_t {
            Enter, Stay, Exit
        };

        struct TriggerPair {
            physx::PxShape* pTriggerShape = nullptr;
            physx::PxShape* pOtherShape = nullptr;
            bool isFoundThisStep = false;
        };

    public:
        void onConstraintBreak(physx::PxConstraintInfo* constraints, physx::PxU32 count) override { };
        void onWake(physx::PxActor** actors, physx::PxU32 count) override { };
        void onSleep(physx::PxActor** actors, physx::PxU32 count) override { };
        void onContact(const physx::PxContactPairHeader &pairHeader, const physx::PxContactPair *pairs, physx::PxU32 nbPairs) override;
        void onTrigger(physx::PxTriggerPair* pairs, physx::PxU32 count) override;
        void onAdvance(const physx::PxRigidBody*const* bodyBuffer, const physx::PxTransform* poseBuffer, const physx::PxU32 count) override { };

        /// Вызывается после fetchResults: PhysX не сообщает о продолжающемся пересечении с триггером
        void DispatchTriggerStay();

        void SetFlushing(bool isFlushing) noexcept { m_isFlushing = isFlushing; }

    private:
        void InvokeTrigger(physx::PxShape* pTriggerShape, physx::PxShape* pOtherShape, TriggerEvent event) const;
        static void InvokeTriggerOnObject(const SR_UTILS_NS::SceneObject* pObject, const SR_UTILS_NS::Component* pSkip,
            const SR_UTILS_NS::CollisionData& data, TriggerEvent event);

        SR_NODISCARD int64_t FindTriggerPair(const physx::PxShape* pTriggerShape, const physx::PxShape* pOtherShape) const;

    private:
        SR_UTILS_NS::Vector<TriggerPair> m_triggerPairs;
        bool m_isFlushing = false;

    };
}

#endif //SR_ENGINE_PHYSXSIMULATIONCALLBACK_H
