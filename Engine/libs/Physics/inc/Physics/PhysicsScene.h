//
// Created by Monika on 28.07.2022.
//

#ifndef SR_ENGINE_PHYSICSSCENE_H
#define SR_ENGINE_PHYSICSSCENE_H

#include <Physics/PhysicsLib.h>

#include <Utils/Math/AABB.h>
#include <Utils/Types/Function.h>
#include <Utils/Types/RefObject.h>
#include <Utils/World/ISceneModule.h>

namespace SR_WORLD_NS {
    class Scene;
}

namespace SR_PHYSICS_NS::Types {
    class Rigidbody;
}

namespace SR_PHYSICS_NS {
    class CharacterController;
    class PhysicsWorld;

    class SR_PHYSICS_DLL_API PhysicsScene : public SR_HTYPES_NS::RefObject<PhysicsScene, SR_UTILS_NS::RefOwnership::External>, public SR_UTILS_NS::ISceneModule {
        friend struct SR_HTYPES_NS::RefHeapOps<PhysicsScene>;
    public:
        using Super = SR_HTYPES_NS::RefObject<PhysicsScene, SR_UTILS_NS::RefOwnership::External>;
        using Ptr = SR_HTYPES_NS::Ref<PhysicsScene>;
        using RigidbodyPtr = SR_HTYPES_NS::Ref<SR_PTYPES_NS::Rigidbody>;
        using CharacterControllerPtr = SR_HTYPES_NS::Ref<SR_PHYSICS_NS::CharacterController>;
        using PhysicsWorldPtr = SR_PHYSICS_NS::PhysicsWorld*;
        using LibraryPtr = SR_PHYSICS_NS::LibraryImpl*;
        using ScenePtr = SR_HTYPES_NS::Ref<SR_WORLD_NS::Scene>;
        using Space = SR_UTILS_NS::Measurement;
    public:
        explicit PhysicsScene(const ScenePtr& scene);
        virtual ~PhysicsScene();

    public:
        virtual void Update(float_t dt);
        virtual void FixedUpdate();
        /// Вызывается раз в кадр после всех шагов физики. alpha - доля времени до следующего шага
        void Interpolate(float_t alpha);
        virtual bool Init();

        void OnOriginShifted(const SR_MATH_NS::FVector3& delta) override;

        virtual void Register(RigidbodyPtr pRigidbody);
        virtual void Register(CharacterControllerPtr pController);

        virtual void Remove(RigidbodyPtr pRigidbody);
        virtual void Remove(CharacterControllerPtr pController);

        virtual void ClearForces();

        SR_NODISCARD SR_PHYSICS_NS::PhysicsWorld* Get2DWorld() const noexcept { return m_2DWorld; }
        SR_NODISCARD SR_PHYSICS_NS::PhysicsWorld* Get3DWorld() const noexcept { return m_3DWorld; }
        SR_NODISCARD bool IsDebugEnabled() const noexcept;

        void SetIsGameMode(bool enabled) noexcept { m_isGameMode = enabled; }

        /// Шагает ли симуляция (сцена запущена и не на паузе). Выставляет движок каждый кадр.
        /// Без симуляции тела не попадают в мир (Flush не зовется) - ждать их коллизию бессмысленно
        void SetSimulating(bool simulating) noexcept { m_isSimulating = simulating; }
        SR_NODISCARD bool IsSimulating() const noexcept { return m_isSimulating; }

        /// Растёт, когда форма статического тела появляется, исчезает, сдвигается или меняется (CollisionShape).
        /// Работает и без симуляции
        SR_NODISCARD uint64_t GetStaticRevision() const noexcept { return m_staticRevision; }
        /// Мировые области изменений после revision. false - часть истории потеряна: изменилось что угодно.
        /// Области до сдвига начала координат не сдвигаются
        bool ForEachStaticChangeSince(uint64_t revision, const SR_HTYPES_NS::Function<void(const SR_MATH_NS::AABB&)>& callback) const;
        void AddStaticChange(const SR_MATH_NS::AABB& bounds);

    private:
        SR_NODISCARD bool IsSceneEmpty() const noexcept;

        bool Flush();

        virtual bool CreateDynamicWorld();

    private:
        SR_UTILS_NS::Vector<RigidbodyPtr> m_rigidbodyToRemove;
        SR_UTILS_NS::Vector<RigidbodyPtr> m_rigidbodyToRegister;

        SR_UTILS_NS::Vector<CharacterControllerPtr> m_characterControllersToRemove;
        SR_UTILS_NS::Vector<CharacterControllerPtr> m_characterControllersToRegister;

        ScenePtr m_scene;

        LibraryPtr m_library2D = nullptr;
        LibraryPtr m_library3D = nullptr;

        PhysicsWorldPtr m_2DWorld = nullptr;
        PhysicsWorldPtr m_3DWorld = nullptr;

        bool m_needClearForces = false;
        bool m_debugEnabled = true;
        bool m_isGameMode = false;
        bool m_isSimulating = false;

        struct StaticChange {
            uint64_t revision = 0;
            SR_MATH_NS::AABB bounds;
        };

        static constexpr uint32_t SR_PHYSICS_STATIC_CHANGES_HISTORY = 512;

        uint64_t m_staticRevision = 0;
        SR_UTILS_NS::Vector<StaticChange> m_staticChanges;

    };
}

#endif //SR_ENGINE_PHYSICSSCENE_H
