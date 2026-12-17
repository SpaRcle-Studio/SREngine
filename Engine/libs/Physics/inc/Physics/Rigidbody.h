//
// Created by Monika on 28.07.2022.
//

#ifndef SR_ENGINE_RIGIDBODY_H
#define SR_ENGINE_RIGIDBODY_H

#include <Physics/stdInclude.h>

#include <Physics/PhysicsLib.h>
#include <Physics/PhysicsMaterial.h>
#include <Physics/CollisionShape.h>

#include <Utils/Common/Measurement.h>
#include <Utils/ECS/Component.h>
#include <Utils/Math/Matrix4x4.h>

namespace SR_HTYPES_NS {
    class RawMesh;
}

namespace SR_PHYSICS_NS {
    class PhysicsScene;
    class LibraryImpl;

    /// Rigidbody Update Shape Result
    enum class RBUpdShapeRes : uint8_t {
        Updated = 0,
        Error = 1,
        Nothing = 2
    };
}

namespace SR_PTYPES_NS {
    class Rigidbody;

    class RigidbodyImpl : public SR_UTILS_NS::NonCopyable {
    protected:
        using Super = SR_UTILS_NS::NonCopyable;
        using LibraryPtr = SR_PHYSICS_NS::LibraryImpl*;
        using PhysicsScenePtr = SR_HTYPES_NS::Ref<PhysicsScene>;
    public:
        SR_NODISCARD virtual void* GetHandle() const noexcept = 0;

    public:
        void SetRigidbody(Rigidbody* pRigidbody) { m_rigidbody = pRigidbody; }

        virtual void UpdateInertia() { }
        virtual void ClearForces() { }

        virtual void Synchronize() { }

        virtual bool InitBody() { return true; }

        virtual bool UpdateMatrix(bool force) { return true; }
        virtual bool UpdateShapeInternal() { return true; }
        virtual void UpdateKinematic() { }

        /// Физический мир и трансформ уже сдвинуты на -delta (PhysicsWorld::ShiftOrigin), сдвигается последняя
        /// известная поза, иначе Synchronize примет сдвиг за движение тела и сдвинет трансформ второй раз
        virtual void OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
            if (m_rigidbodyTranslation.IsFinite()) {
                m_rigidbodyTranslation -= delta;
            }
        }

        void SetSyncAllowed(bool allowed) { m_isSyncAllowed = allowed; }

    protected:
        template<typename T> SR_NODISCARD T* GetRigidbody() const noexcept {
            return dynamic_cast<T*>(m_rigidbody);
        }

    protected:
        bool m_isSyncAllowed = true;
        Rigidbody* m_rigidbody = nullptr;
        SR_MATH_NS::Quaternion m_rigidbodyRotation = SR_MATH_NS::InfinityQuaternion;
        SR_MATH_NS::FVector3 m_rigidbodyTranslation = SR_MATH_NS::InfinityFV3;

    };

    /// ----------------------------------------------------------------------------------------------------------------

    /// @abstract
    class SR_PHYSICS_DLL_API Rigidbody : public SR_UTILS_NS::Component {
        friend class SR_PHYSICS_NS::PhysicsScene;
        SR_CLASS()
    protected:
        using Super = SR_UTILS_NS::Component;
        using LibraryPtr = SR_PHYSICS_NS::LibraryImpl*;
        using PhysicsScenePtr = SR_HTYPES_NS::Ref<PhysicsScene>;

    public:
        using Ptr = SR_HTYPES_NS::Ref<Rigidbody>;

    public:
        Rigidbody();
        ~Rigidbody() override;

    public:
        bool UpdateMatrix(bool force = false);
        void Synchronize();
        /// Физический мир сдвинут вместе с началом координат (PhysicsWorld::ShiftOrigin)
        void OnWorldOriginShifted(const SR_MATH_NS::FVector3& delta);

        void UpdateInertia();
        void ClearForces();

        SR_NODISCARD virtual SR_UTILS_NS::Measurement GetMeasurement() const {
            SRHalt("Abstract method called!");
            return SR_UTILS_NS::Measurement::MeasurementMAX;
        }

        SR_NODISCARD bool ExecuteInEditMode() const override { return true; }
        SR_NODISCARD const SR_UTILS_NS::Vector<CollisionShape*>& GetShapes() const noexcept { return m_shapes; }
        SR_NODISCARD float_t GetMass() const noexcept;
        SR_NODISCARD bool IsTrigger() const noexcept { return m_isTrigger; }
        SR_NODISCARD bool IsUseGravity() const noexcept { return m_useGravity; }
        SR_NODISCARD bool IsStatic() const noexcept;
        SR_NODISCARD bool IsKinematic() const noexcept { return m_isKinematic; }
        SR_NODISCARD bool IsMatrixDirty() const noexcept { return m_isMatrixDirty; }
        SR_NODISCARD bool IsShapeDirty() const noexcept { return m_isShapeDirty; }
        SR_NODISCARD bool IsBodyDirty() const noexcept { return m_isBodyDirty; }
        SR_NODISCARD void* GetHandle() const noexcept;
        SR_NODISCARD const SR_MATH_NS::FVector3& GetTranslation() const noexcept { return m_translation; }
        SR_NODISCARD const SR_MATH_NS::Quaternion& GetRotation() const noexcept { return m_rotation; }
        SR_NODISCARD const SR_MATH_NS::FVector3& GetScale() const noexcept { return m_scale; }
        SR_NODISCARD const SR_MATH_NS::FVector3& GetCenterOfMassOffset() const noexcept { return m_centerOfMassOffset; }
        SR_NODISCARD bool IsDebugEnabled() const noexcept;
        SR_NODISCARD RBUpdShapeRes UpdateShape();
        SR_NODISCARD bool IsShapeSupported(ShapeType type) const;

        SR_HTYPES_NS::Ref<CollisionShape> AddCollider(ShapeType type);

        void SetMatrixDirty(const bool value = true) { m_isMatrixDirty = value; }
        void SetShapeDirty(const bool value = true) { m_isShapeDirty = value; }

        void AttachShape(CollisionShape* pShape);
        void DetachShape(CollisionShape* pShape);

        virtual void SetIsTrigger(bool value);
        virtual void SetIsStatic(bool value);
        /// Переключается без пересоздания тела: скорости, заданные сразу после выключения, не теряются
        /// @method
        virtual void SetIsKinematic(bool value);

        /// Персонажи не толкают кинематическое тело. Если сбор включен, запоминается самая большая скорость, до которой
        /// персонаж разогнал бы динамическое тело, пока ее не заберут, - тот, кто ведет тело, может передать ее тому,
        /// кто тело симулирует. Скорость, а не импульс: кинематическое тело не ускоряется от толчка, и сумма импульсов
        /// за время ответа симулирующего разгоняла бы тело во много раз сильнее
        void SetCollectKinematicPush(bool value);
        SR_NODISCARD bool IsCollectKinematicPush() const noexcept { return m_isCollectKinematicPush; }
        void AddKinematicPush(const SR_MATH_NS::FVector3& velocity);
        SR_NODISCARD SR_MATH_NS::FVector3 TakeKinematicPush();
        virtual void SetUseGravity(bool value);
        virtual void SetFetchResults(bool value);

        virtual void SetCenterOfMassOffset(const SR_MATH_NS::FVector3& offset);

        void SetMass(float_t mass);

        bool InitBody();

        template<typename T = LibraryImpl> SR_NODISCARD T* GetLibrary() const {
            if (auto&& pLibrary = dynamic_cast<T*>(m_library)) {
                return pLibrary;
            }
            SRHalt("Failed to cast library!");
            return nullptr;
        }

    protected:
        bool UpdateShapeInternal();

        void Update(float_t dt) override;
        void OnEnable() override;
        void OnDisable() override;
        void OnAttached() override;
        void OnDetached() override;
        void OnDestroy() override;

        void OnMatrixDirty() override;

        SR_NODISCARD const PhysicsScenePtr& GetPhysicsScene() const;

        template<typename T> SR_NODISCARD T* GetImpl() const {
            return dynamic_cast<T*>(m_impl);
        }

    protected:
        /// @property @setter(SetMass) @getter(GetMass) @drag(0.01f)
        float_t m_mass = 1.f;
        /// @property @setter(SetIsTrigger) @getter(IsTrigger)
        bool m_isTrigger = false;
        /// @property @setter(SetIsStatic) @getter(IsStatic)
        bool m_isStatic = false;
        /// @property @setter(SetIsKinematic) @getter(IsKinematic) @tooltip(The body is not simulated and follows its transform, other bodies collide with it)
        bool m_isKinematic = false;
        /// @property @setter(SetUseGravity) @getter(IsUseGravity)
        bool m_useGravity = true;
        /// @property @setter(SetCenterOfMassOffset) @drag(0.1f)
        SR_MATH_NS::FVector3 m_centerOfMassOffset;

        bool m_fetchResults = true;

        RigidbodyImpl* m_impl = nullptr;
        LibraryPtr m_library = nullptr;

        mutable SR_UTILS_NS::Vector<CollisionShape*> m_shapes;
        mutable PhysicsScenePtr m_physicsScene;

        /// decomposed matrix
        SR_MATH_NS::FVector3 m_translation;
        SR_MATH_NS::Quaternion m_rotation;
        SR_MATH_NS::FVector3 m_scale = SR_MATH_NS::FVector3::One();

        bool m_isBodyDirty = true;
        bool m_isMatrixDirty = false;
        bool m_isShapeDirty = false;

        bool m_isCollectKinematicPush = false;
        SR_MATH_NS::FVector3 m_kinematicPush;

    };
}

#endif //SR_ENGINE_RIGIDBODY_H
