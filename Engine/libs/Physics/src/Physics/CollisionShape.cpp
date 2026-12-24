//
// Created by Monika on 28.09.2022.
//

#include <Physics/CollisionShape.h>
#include <Physics/LibraryImpl.h>
#include <Physics/PhysicsScene.h>
#include <Physics/Rigidbody.h>

#include <Utils/ECS/Transform.h>
#include <Utils/World/Scene.h>
#include <Utils/DebugDraw.h>
#include <Utils/FileSystem/PathDataAccessor.h>

#include <Codegen/CollisionShape.generated.hpp>

namespace SR_PTYPES_NS {
    CollisionShape::~CollisionShape() {
        RemoveDebugShape();
        if (m_materialData) {
            m_materialData->RemoveUsePoint();
            m_materialData = nullptr;
        }
        SR_SAFE_DELETE_PTR(m_impl);
    }

    void CollisionShape::OnMatrixDirty() {
        SR_TRACY_ZONE;

        if (auto&& pTransform = GetTransform()) {
            pTransform->GetMatrix().Decompose(
                m_translation,
                m_rotation,
                m_scale
            );
        }

        m_isShapeDirty = true;
        m_isStaticBoundsDirty = true;
        Super::OnMatrixDirty();
    }

    void CollisionShape::UpdateDebugShape() {
        SR_TRACY_ZONE;

        auto&& pRigidbody = GetRigidbody();

        if (!pRigidbody || !pRigidbody->IsDebugEnabled()) {
            return;
        }

        if (!pRigidbody->IsAttached() || !pRigidbody->IsActive()) {
            return;
        }

        m_isShapeDirty = false;

        const ShapeType type = GetType();

        if (SR_PHYSICS_UTILS_NS::IsBox(type)) {
            m_debugId = SR_UTILS_NS::DebugDraw::Instance().DrawCube(
                    m_debugId,
                    m_translation + GetCenterDirection(),
                    m_rotation,
                    m_scale * GetSize(),
                    SR_MATH_NS::FColor(0, 255, 200, 255) / 255.f,
                    SR_FLOAT_MAX
            );
        }
        else if (SR_PHYSICS_UTILS_NS::IsPlane(type)) {
            m_debugId = SR_UTILS_NS::DebugDraw::Instance().DrawPlane(
                    m_debugId,
                    m_translation + GetCenterDirection(),
                    m_rotation,
                    m_scale * SR_MATH_NS::FVector3(GetPlaneSize().x, 0.f, GetPlaneSize().y),
                    SR_MATH_NS::FColor(0, 255, 200, 255) / 255.f,
                    SR_FLOAT_MAX
            );
        }
        else if (SR_PHYSICS_UTILS_NS::IsSphere(type)) {
                    m_debugId = SR_UTILS_NS::DebugDraw::Instance().DrawSphere(
                    m_debugId,
                    m_translation + GetCenterDirection(),
                    m_rotation,
                    (m_scale * GetRadius()).Max3(),
                    SR_MATH_NS::FColor(0, 255, 200, 255) / 255.f,
                    SR_FLOAT_MAX
            );
        }
        else if (SR_PHYSICS_UTILS_NS::IsCapsule(type)) {
            SR_MATH_NS::Unit width = (m_scale * GetRadius()).ZeroAxis(SR_MATH_NS::Axis::Y).Max();
            SR_MATH_NS::FVector3 size = SR_MATH_NS::FVector3(width, GetHeight() * m_scale.y, width);
            m_debugId = SR_UTILS_NS::DebugDraw::Instance().DrawCapsule(
                    m_debugId,
                    m_translation + GetCenterDirection(),
                    m_rotation,
                    size,
                    SR_MATH_NS::FColor(0, 255, 200, 255) / 255.f,
                    SR_FLOAT_MAX
            );
        }
        else if (HasGeometry()) {
            m_debugId = SR_UTILS_NS::DebugDraw::Instance().DrawMesh(
                    const_cast<SR_HTYPES_NS::RawMesh*>(GetRawMesh().Get()), GetMeshId(),
                    m_debugId,
                    m_translation + GetCenterDirection(),
                    m_rotation,
                    m_scale * GetSize(),
                    SR_MATH_NS::FColor(0, 255, 200, 255) / 255.f,
                    SR_FLOAT_MAX
            );
        }
    }

    void CollisionShape::SetHeight(const float_t height) {
        m_bounds.y = height;
        OnShapeDirty();
        UpdateMatrix();
    }

    void CollisionShape::SetRadius(const float_t radius) {
        if (SR_PHYSICS_UTILS_NS::IsCylinder(m_type) || SR_PHYSICS_UTILS_NS::IsCapsule(m_type)) {
            m_bounds.x = radius;
            m_bounds.z = radius;
        }
        else if (SR_PHYSICS_UTILS_NS::IsSphere(m_type)) {
            m_bounds = SR_MATH_NS::FVector3(radius);
        }

        OnShapeDirty();
        UpdateMatrix();
    }

    void CollisionShape::SetSize(const SR_MATH_NS::FVector3& size) {
        m_bounds = SR_MATH_NS::FVector3(size.x, size.y, size.z);
        OnShapeDirty();
        UpdateMatrix();
    }

    float_t CollisionShape::GetHeight() const {
        return m_bounds.y;
    }

    float_t CollisionShape::GetRadius() const {
        if (SR_PHYSICS_UTILS_NS::IsCylinder(m_type) || SR_PHYSICS_UTILS_NS::IsCapsule(m_type)) {
            return m_bounds.x;
        }
        if (SR_PHYSICS_UTILS_NS::IsSphere(m_type)) {
            return m_bounds.x;
        }

        return 0.f;
    }

    SR_MATH_NS::FVector3 CollisionShape::GetSize() const {
        if (SR_PHYSICS_UTILS_NS::IsShapeHasSize(m_type)) {
            return m_bounds;
        }
        return SR_MATH_NS::FVector3::One();
    }

    Rigidbody* CollisionShape::GetRigidbody() const {
        return m_rigidbody.Get().Get();
    }

    bool CollisionShape::HasGeometry() const noexcept {
        return SR_PHYSICS_UTILS_NS::IsShapeHasGeometry(m_type);
    }

    void CollisionShape::OnDisable() {
        ClearStaticBounds();
        UnregisterActive();

        if (m_currentRigidbody) {
            m_currentRigidbody->DetachShape(this);
        }
        Super::OnDisable();
    }

    void CollisionShape::OnEnable() {
        ReInitRigidbody();
        RegisterActive();
        m_isStaticBoundsDirty = true;
        Super::OnEnable();
    }

    void CollisionShape::OnDestroy() {
        ClearStaticBounds();
        UnregisterActive();
        Super::OnDestroy();
    }

    bool CollisionShape::IsStaticCollision() const {
        return IsActive() && m_currentRigidbody && m_currentRigidbody->IsActive() && m_currentRigidbody->IsStatic();
    }

    bool CollisionShape::ForEachWorldBox(const SR_HTYPES_NS::Function<void(const SR_MATH_NS::FVector3&, const SR_MATH_NS::FVector3&, const SR_MATH_NS::Quaternion&)>& callback) const {
        const SR_MATH_NS::FVector3 center = m_translation + GetCenterDirection();

        /// Размеры как у PhysXCollisionShape::UpdateMatrix: полуразмеры коробки, половина высоты цилиндрической части капсулы
        switch (m_type) {
            case ShapeType::Box3D:
                callback(center, m_scale * GetSize(), m_rotation);
                return true;
            case ShapeType::Plane3D:
                callback(center, SR_MATH_NS::FVector3(GetSize().x * m_scale.x, 0.01f, GetSize().z * m_scale.z), m_rotation);
                return true;
            case ShapeType::Sphere3D: {
                const float_t radius = GetRadius() * m_scale.Max();
                callback(center, SR_MATH_NS::FVector3(radius), m_rotation);
                return true;
            }
            case ShapeType::Capsule3D: {
                const float_t radius = GetRadius() * SR_MAX(m_scale.x, m_scale.z);
                callback(center, SR_MATH_NS::FVector3(radius, GetHeight() * m_scale.y + radius, radius), m_rotation);
                return true;
            }
            case ShapeType::Cylinder3D:
                callback(center, SR_MATH_NS::FVector3(GetRadius() * m_scale.x, GetHeight() * m_scale.y, GetRadius() * m_scale.z), m_rotation);
                return true;
            case ShapeType::Boxes3D:
                /// Коробки в осях объекта, масштаб объекта к ним не применяется
                for (auto&& box : m_boxes) {
                    callback(center + m_rotation * box.GetCenter(), box.GetExtends(), m_rotation);
                }
                return true;
            default:
                return false;
        }
    }

    void CollisionShape::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        Super::OnOriginShifted(delta);

        if (m_hasStaticBounds) {
            m_staticBounds.min -= delta;
            m_staticBounds.max -= delta;
            m_isOriginShifted = true;
        }
    }

    void CollisionShape::UpdateStaticBounds() {
        m_isStaticBoundsDirty = false;

        const bool isOriginShifted = m_isOriginShifted;
        m_isOriginShifted = false;

        bool hasBounds = false;
        SR_MATH_NS::AABB bounds;

        if (IsStaticCollision()) {
            ForEachWorldBox([&hasBounds, &bounds](const SR_MATH_NS::FVector3& center, const SR_MATH_NS::FVector3& halfExtents, const SR_MATH_NS::Quaternion& rotation) {
                for (int32_t i = 0; i < 8; ++i) {
                    const SR_MATH_NS::FVector3 corner = center + rotation * SR_MATH_NS::FVector3(
                        (i & 1) ? halfExtents.x : -halfExtents.x,
                        (i & 2) ? halfExtents.y : -halfExtents.y,
                        (i & 4) ? halfExtents.z : -halfExtents.z
                    );

                    if (!hasBounds) {
                        bounds = SR_MATH_NS::AABB(corner, corner);
                        hasBounds = true;
                    }
                    else {
                        bounds.min = bounds.min.Min(corner);
                        bounds.max = bounds.max.Max(corner);
                    }
                }
            });
        }

        if (!hasBounds && !m_hasStaticBounds) {
            return;
        }

        if (isOriginShifted && hasBounds && m_hasStaticBounds &&
            SR_EQUALS_T(bounds.min.x, m_staticBounds.min.x, 1e-3f) && SR_EQUALS_T(bounds.min.y, m_staticBounds.min.y, 1e-3f) &&
            SR_EQUALS_T(bounds.min.z, m_staticBounds.min.z, 1e-3f) && SR_EQUALS_T(bounds.max.x, m_staticBounds.max.x, 1e-3f) &&
            SR_EQUALS_T(bounds.max.y, m_staticBounds.max.y, 1e-3f) && SR_EQUALS_T(bounds.max.z, m_staticBounds.max.z, 1e-3f))
        {
            m_staticBounds = bounds;
            return;
        }

        auto&& pPhysicsScene = GetScenePhysics();
        if (!pPhysicsScene) {
            return;
        }

        if (m_hasStaticBounds) {
            pPhysicsScene->AddStaticChange(m_staticBounds);
        }

        if (hasBounds) {
            pPhysicsScene->AddStaticChange(bounds);
        }

        m_staticBounds = bounds;
        m_hasStaticBounds = hasBounds;
    }

    void CollisionShape::ClearStaticBounds() {
        if (!m_hasStaticBounds) {
            return;
        }

        if (auto&& pPhysicsScene = GetScenePhysics()) {
            pPhysicsScene->AddStaticChange(m_staticBounds);
        }

        m_hasStaticBounds = false;
        m_isStaticBoundsDirty = true;
    }

    CollisionShape::PhysicsScenePtr CollisionShape::GetScenePhysics() const {
        auto&& pScene = TryGetScene();
        if (!pScene) {
            return PhysicsScenePtr();
        }

        return PhysicsScenePtr(dynamic_cast<PhysicsScene*>(pScene->GetModule("Physics")));
    }

    void CollisionShape::RegisterActive() {
        auto&& pScene = TryGetScene();
        if (m_pRegisteredScene || !pScene) {
            return;
        }

        pScene->RegisterActiveComponent(this);
        m_pRegisteredScene = pScene;
    }

    void CollisionShape::UnregisterActive() {
        if (!m_pRegisteredScene) {
            return;
        }

        m_pRegisteredScene->UnregisterActiveComponent(this);
        m_pRegisteredScene = nullptr;
    }

    void CollisionShape::OnDetached() {
        if (m_currentRigidbody) {
            m_currentRigidbody->DetachShape(this);
        }
        Super::OnDetached();
    }

    void CollisionShape::OnRigidbodyDetached() {
        RemoveDebugShape();
        m_currentRigidbody = nullptr;
    }

    void CollisionShape::SetMaterial(const SR_UTILS_NS::Path& path) {
        if (m_material == path) {
            return;
        }

        m_material = path;

        if (m_materialData) {
            m_materialData->RemoveUsePoint();
            m_materialData = nullptr;
        }

        if (!m_material.IsEmpty()) {
            if ((m_materialData = SR_UTILS_NS::Asset::Load<PhysicsMaterial>(m_material))) {
                m_materialData->AddUsePoint();
            }
        }
    }

    void CollisionShape::OnShapeDirty() {
        if (m_currentRigidbody) {
            m_currentRigidbody->SetShapeDirty(true);
        }
        m_isShapeDirty = true;
        m_isStaticBoundsDirty = true;
    }

    void CollisionShape::ReInitRigidbody() {
        SR_TRACY_ZONE;

        if (m_currentRigidbody) {
            m_currentRigidbody->DetachShape(this);
            m_currentRigidbody = nullptr;
        }

        if (auto&& pRigidbody = GetRigidbody()) {
            pRigidbody->AttachShape(this);
            m_currentRigidbody = pRigidbody;
        }

        OnShapeDirty();
    }

    ShapeType CollisionShape::GetType() const noexcept {
        return m_type;
    }

    const SR_UTILS_NS::Vector<void*>& CollisionShape::GetHandles() const noexcept {
        static SR_UTILS_NS::Vector<void*> emptyHandles;
        return m_impl ? m_impl->GetHandles() : emptyHandles;
    }

    void CollisionShape::SetCenter(const SR_MATH_NS::FVector3& center) {
        if (m_center == center) {
            return;
        }
        m_center = center;
        OnShapeDirty();
    }

    /*void CollisionShape::SetType(ShapeType type) {
        if (GetType() == type) {
            return;
        }

        if (m_library && !m_library->IsShapeSupported(type)) {
            SR_ERROR("Rigidbody::SetType() : shape \"" + SR_UTILS_NS::EnumReflector::ToStringAtom(type).ToStringRef() + "\" unsupported!");
            return;
        }

        GetCollisionShape()->SetType(type);

        SetShapeDirty(true);
    }*/

    SR_MATH_NS::FVector3 CollisionShape::CalculateLocalInertia(float_t mass) const {
        if (m_impl) {
            return m_impl->CalculateLocalInertia(mass);
        }
        return SR_MATH_NS::FVector3::Zero();
    }

    bool CollisionShape::IsShapeValid() const noexcept {
        return GetRigidbody()->GetLibrary()->IsShapeSupported(m_type);
    }

    void CollisionShape::SetRigidbody(Rigidbody* pRigidbody) {
        if (!pRigidbody) {
            m_rigidbody = SR_UTILS_NS::EntityRef<Rigidbody>();
        }
        else {
            m_rigidbody.SetEntityId(pRigidbody->GetEntityId());
        }
        ReInitRigidbody();
    }

    void CollisionShape::SetType(const ShapeType type) {
        m_type = type;
        m_bounds = SR_MATH_NS::FVector3(1.f);
        OnShapeDirty();
    }

    void CollisionShape::RemoveDebugShape() {
        SR_TRACY_ZONE;

        if (m_debugId != SR_ID_INVALID) {
            SR_UTILS_NS::DebugDraw::Instance().Remove(m_debugId);
            m_debugId = SR_ID_INVALID;
        }
    }

    void CollisionShape::SetBounds(const SR_MATH_NS::FVector3& bounds) {
        m_bounds = bounds;
        OnShapeDirty();
        UpdateMatrix();
    }

    SR_MATH_NS::FVector3 CollisionShape::GetCenterDirection() const noexcept {
        return m_rotation * (m_scale * m_center);
    }

    void CollisionShape::SetPlaneSize(const SR_MATH_NS::FVector2& size) {
        m_bounds = SR_MATH_NS::FVector3(size.x, 0.f, size.y);
        OnShapeDirty();
        UpdateMatrix();
    }

    void CollisionShape::SetCustomTriangleMeshIndices(const SR_HTYPES_NS::FastMemoryArray<uint32_t>& indices) {
        SR_TRACY_ZONE;
        m_customTriangleMeshData.indices.resize(indices.size());
        SRAssert(!m_customTriangleMeshData.indices.empty());
        std::memcpy(m_customTriangleMeshData.indices.data(), indices.data(), indices.size() * sizeof(uint32_t));
        OnShapeDirty();
    }

    void CollisionShape::SwapCustomTriangleMeshVertices(SR_HTYPES_NS::FastMemoryArray<SR_MATH_NS::FVector3>& vertices) {
        SR_TRACY_ZONE;
        std::swap(m_customTriangleMeshData.vertices, vertices);
        SRAssert(!m_customTriangleMeshData.vertices.empty());
        m_customTriangleMeshData.isDirty = true;
        OnShapeDirty();
    }

    void CollisionShape::SwapCustomTriangleMeshIndices(SR_HTYPES_NS::FastMemoryArray<uint32_t>& indices) {
        SR_TRACY_ZONE;
        std::swap(m_customTriangleMeshData.indices, indices);
        SRAssert(!m_customTriangleMeshData.indices.empty());
        m_customTriangleMeshData.isDirty = true;
        OnShapeDirty();
    }

    void CollisionShape::Update(float_t dt) {
        if (m_impl) {
            m_impl->Update(dt);
        }

        if (m_isStaticBoundsDirty) {
            UpdateStaticBounds();
        }

        auto&& pRigidbody = GetRigidbody();
        if (!pRigidbody) {
            RemoveDebugShape();
            return;
        }

        const bool isDebugEnabled = pRigidbody->IsDebugEnabled();

        if (isDebugEnabled && (m_debugId == SR_ID_INVALID || m_isShapeDirty)) {
            UpdateDebugShape();
        }
        else if (!isDebugEnabled && m_debugId != SR_ID_INVALID) {
            RemoveDebugShape();
        }
    }

    void CollisionShape::OnRawMeshChanged() {
        IRawMeshHolder::OnRawMeshChanged();

        if (!HasGeometry()) {
            return;
        }

        OnShapeDirty();
    }

    SR_UTILS_NS::Optional<bool> CollisionShape::UpdateShape() {
        if (!m_impl) {
            if (m_type == ShapeType::Unknown) {
                SetType(GetRigidbody()->GetLibrary()->GetDefaultShape());
            }

            m_impl = GetRigidbody()->GetLibrary()->CreateCollisionShapeImpl();
            if (!m_impl) {
                return false;
            }

            m_impl->SetShape(this);
        }

        return m_impl->UpdateShape();
    }

    bool CollisionShape::UpdateMatrix() {
        return m_impl && m_impl->UpdateMatrix();
    }

    void CollisionShape::SwapBoxes(SR_HTYPES_NS::FastMemoryArray<SR_MATH_NS::AABB>& boxes) {
        std::swap(m_boxes, boxes);
        OnShapeDirty();
    }

    void CollisionShape::SetBoxes(const SR_UTILS_NS::Vector<SR_MATH_NS::AABB>& boxes) {
        m_boxes.resize(boxes.size());
        for (uint32_t i = 0; i < boxes.size(); ++i) {
            m_boxes[i] = boxes[i];
        }
        OnShapeDirty();
    }
}
