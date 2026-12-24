//
// Created by Monika on 27.08.2026.
//

#include <Engine/World/Terrain.h>

#include <Graphics/Render/RenderScene.h>

#include <Utils/World/Scene.h>
#include <Utils/ECS/GameObject.h>

#include <Codegen/Terrain.generated.hpp>

namespace SR_CORE_NS {
    ITerrainChunkData::ITerrainChunkData() { }

    ITerrainChunk::ITerrainChunk() { }

    bool ITerrainChunk::IsGrassReady() const {
        return !m_grass || m_grass->IsChunkReady(*this);
    }

    bool ITerrainChunk::IsScatterReady() const {
        return !m_scatter || m_scatter->IsChunkReady(*this);
    }

    void ITerrainChunk::Deactivate() {
        SR_TRACY_ZONE;
        m_isGrassSuppressed = false;
        if (m_grass) {
            m_grass->OnChunkDeactivated(*this);
        }
        if (m_scatter) {
            m_scatter->OnChunkDeactivated(*this);
        }
        if (m_data) {
            m_data->Deactivate();
        }
    }

    SR_UTILS_NS::SceneObject::Ptr ITerrainChunkGenerator::AcquireChunkObject(ITerrainChunk& chunk) {
        SR_TRACY_ZONE;

        if (auto&& pObject = chunk.GetObject()) {
            return pObject;
        }

        SR_UTILS_NS::SceneObject::Ptr pObject;
        if (!m_freeObjects.empty()) {
            pObject = m_freeObjects.back();
            m_freeObjects.pop_back();
        }
        else {
            auto&& pProto = m_chunkObjectProto.Get();
            auto&& pPool = m_poolObject.Get();
            if (!pProto || !pPool) {
                SR_ERROR("ITerrainChunkGenerator::AcquireChunkObject() : chunk object proto or pool object is null!");
                return nullptr;
            }
            pObject = pProto->CloneSceneObject();
            /// Чанки генерируются и в редакторе - в сцену их сохранять нельзя
            pPool->SetChildrenTransient(true);
            pPool->AddChild(pObject);
        }

        chunk.SetObject(pObject);
        SetupChunkObject(chunk, *pObject);
        pObject->SetEnabled(true);

        return pObject;
    }

    void ITerrainChunkGenerator::ReleaseChunkObject(ITerrainChunk& chunk) {
        SR_TRACY_ZONE;

        chunk.Deactivate();

        SR_UTILS_NS::SceneObject::Ptr pObject = chunk.GetObject();
        if (!pObject) {
            return;
        }

        /// Трава рисуется относительно текущей позиции объекта. Если объект уйдёт в пул с инстансами,
        /// следующий чанк нарисует их на своём месте поверх своей травы. Чистим независимо от того,
        /// успел ли чанк получить траву (SetGrass вызывается только после генерации травы).
        if (auto&& pGrassRenderer = pObject->GetComponent<TerrainGrassRenderer>()) {
            pGrassRenderer->ClearInstances();
            pGrassRenderer->SetSuppressed(false);
        }

        chunk.SetObject(nullptr);
        chunk.SetGrass(nullptr);
        chunk.SetScatter(nullptr);

        pObject->SetEnabled(false);
        m_freeObjects.emplace_back(pObject);
    }

    void ITerrainChunkGenerator::TrimFreeObjects() {
        if (m_freeObjects.size() <= m_maxFreeObjects) {
            return;
        }

        SR_TRACY_ZONE;

        m_freeObjects.back()->Destroy();
        m_freeObjects.pop_back();
    }

    void ITerrainChunkGenerator::AddSurfaceChange(const SR_MATH_NS::AABB& bounds) {
        ++m_surfaceRevision;

        if (m_surfaceChanges.size() >= SR_TERRAIN_SURFACE_CHANGES_HISTORY) {
            m_surfaceChanges.erase(m_surfaceChanges.begin());
        }

        SurfaceChange& change = m_surfaceChanges.emplace_back();
        change.revision = m_surfaceRevision;
        change.bounds = bounds;
    }

    bool ITerrainChunkGenerator::ForEachSurfaceChangeSince(uint64_t revision, const SR_HTYPES_NS::Function<void(const SR_MATH_NS::AABB&)>& callback) const {
        if (revision >= m_surfaceRevision) {
            return true;
        }

        const bool isComplete = !m_surfaceChanges.empty() && m_surfaceChanges.front().revision <= revision + 1;

        for (auto&& change : m_surfaceChanges) {
            if (change.revision > revision) {
                callback(change.bounds);
            }
        }

        return isComplete;
    }

    ITerrainChunkGenerator::ITerrainChunkGenerator() { }

    ITerrainChunkDataGenerator::ITerrainChunkDataGenerator() { }

    void Terrain::Update(float_t dt) {
        Super::Update(dt);

        if (m_chunkGenerator) {
            auto&& observer = GetObserver();

            /// Сначала забираем готовые асинхронные генерации - освободившиеся задачи сразу берут новые чанки
            if (m_chunkDataGenerator) {
                m_chunkDataGenerator->UpdateChunkData(*this, [this](ITerrainChunk& chunk) {
                    m_chunkGenerator->OnChunkLoaded(chunk);
                });
            }

            m_chunkGenerator->LoadNextChunk([this, &observer](ITerrainChunk& chunk) -> bool {
                if (!m_chunkDataGenerator) {
                    m_chunkGenerator->OnChunkLoaded(chunk);
                    return true;
                }

                if (!m_chunkDataGenerator->CanBeginChunkData()) {
                    return false;
                }

                chunk.SetStatus(ITerrainChunk::Status::Generating);
                if (!m_chunkDataGenerator->BeginChunkData(*this, chunk, observer)) {
                    m_chunkGenerator->OnChunkLoaded(chunk);
                }
                return true;
            });

            m_chunkGenerator->Update(*this, observer, dt);
        }

        if (m_grass) {
            m_grass->Update(*this, dt);
        }

        if (m_scatter) {
            m_scatter->Update(*this, dt);
        }
    }

    void Terrain::OnDestroy() {
        if (m_chunkDataGenerator) {
            m_chunkDataGenerator->Shutdown();
        }
        if (m_grass) {
            m_grass->Shutdown();
        }
        if (m_scatter) {
            m_scatter->Shutdown();
        }
        Super::OnDestroy();
    }

    TerrainGrass* Terrain::GetGrass() const noexcept {
        if (m_grass && m_grass->IsEnabled()) {
            return const_cast<TerrainGrass*>(m_grass.Get());
        }
        return nullptr;
    }

    TerrainScatter* Terrain::GetScatter() const noexcept {
        if (m_scatter && m_scatter->IsEnabled()) {
            return const_cast<TerrainScatter*>(m_scatter.Get());
        }
        return nullptr;
    }

    ITerrainChunkGenerator* Terrain::GetChunkGenerator() const noexcept {
        return const_cast<ITerrainChunkGenerator*>(m_chunkGenerator.Get());
    }

    TerrainObserverData Terrain::GetObserver() const {
        SR_TRACY_ZONE;

        TerrainObserverData data;

        /// Без явной камеры: в редакторе мир грузится вокруг редакторной камеры, в игре - вокруг игровой
        /// (окно сцены редактора может оставаться открытым и во время игры)
        SR_GTYPES_NS::Camera::Ptr pCamera;
        if (auto&& pCameraRef = m_camera.Get()) {
            pCamera = pCameraRef;
        }
        else if (auto&& pRenderScene = dynamic_cast<SR_GRAPH_NS::RenderScene*>(GetScene()->GetModule("Render"))) {
            pCamera = GetScene()->IsEditorMode() ? pRenderScene->GetMainCamera() : pRenderScene->GetGameCamera();
            if (!pCamera) {
                pCamera = pRenderScene->GetMainCamera();
            }
        }
        else if (auto&& pMainCamera = GetScene()->GetMainCamera()) {
            pCamera = pMainCamera->GetComponent<SR_GTYPES_NS::Camera>();
        }

        if (pCamera) {
            data.position = ToTerrainSpace(pCamera->GetPosition());
            /// Направление берётся из тех же матриц, с которыми рисуется кадр: строка w матрицы PROJECTION * VIEW -
            /// это градиент глубины, т.е. направление "вперёд" независимо от соглашений осей камеры.
            const SR_MATH_NS::Matrix4x4 viewProjection = pCamera->GetProjection() * pCamera->GetViewTranslate();
            const SR_MATH_NS::FVector3 forward(viewProjection[0][3], viewProjection[1][3], viewProjection[2][3]);
            data.direction = forward.Length() > 1e-6f ? forward.Normalized() : pCamera->GetViewDirection();
            data.fovY = SR_RAD(pCamera->GetFOV());
            data.aspect = pCamera->GetAspect();
            data.farPlane = pCamera->GetFar();
        }

        return data;
    }

    void Terrain::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        /// Сам террейн живёт в своих координатах и сдвига не замечает, кроме мировых следов травы
        if (m_grass) {
            m_grass->OnOriginShifted(delta);
        }
        Super::OnOriginShifted(delta);
    }

    SR_MATH_NS::FVector3 Terrain::GetTerrainOrigin() const {
        auto&& pPool = m_chunkGenerator ? m_chunkGenerator->GetPoolObject() : SR_UTILS_NS::SceneObject::Ptr();
        if (auto&& pPoolObject = dynamic_cast<SR_UTILS_NS::GameObject*>(pPool.Get())) {
            if (auto&& pTransform = pPoolObject->TryGetTransform()) {
                return pTransform->GetMatrix().GetTranslate();
            }
        }

        if (auto&& pTransform = GetTransform()) {
            return pTransform->GetMatrix().GetTranslate();
        }

        return SR_MATH_NS::FVector3();
    }

    SR_MATH_NS::FVector3 Terrain::ToTerrainSpace(const SR_MATH_NS::FVector3& worldPosition) const {
        return worldPosition - GetTerrainOrigin();
    }

    SR_MATH_NS::FVector3 Terrain::GetUpDirection(const SR_MATH_NS::FVector3& position) const {
        return GetLocalUpDirection(ToTerrainSpace(position));
    }

    TerrainMaterialSample Terrain::SampleMaterial(const SR_MATH_NS::FVector3& localPosition, float_t radius) const {
        SR_TRACY_ZONE;

        TerrainMaterialSample sample;
        if (!m_chunkGenerator || !m_chunkDataGenerator || radius <= 0.f) {
            return sample;
        }

        std::array<float_t, SR_TERRAIN_MATERIAL_COUNT> accumulated = { };
        const SR_MATH_NS::AABB bounds(localPosition - SR_MATH_NS::FVector3(radius), localPosition + SR_MATH_NS::FVector3(radius));
        m_chunkGenerator->ForEachChunkIn(bounds, [&](const ITerrainChunk& chunk) {
            m_chunkDataGenerator->AccumulateMaterials(chunk, localPosition, radius, accumulated);
        });

        sample.Assign(accumulated);
        return sample;
    }

    SR_MATH_NS::FVector3 Terrain::GetLocalUpDirection(const SR_MATH_NS::FVector3& localPosition) const {
        if (m_shape == TerrainShape::Sphere) {
            const SR_MATH_NS::FVector3 delta = localPosition - m_sphereCenter;
            const float_t length = delta.Length();
            if (length > 1e-4f) {
                return delta / length;
            }
        }
        return SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
    }

    bool Terrain::IsVolumeIntersects(const SR_MATH_NS::AABB& bounds) const {
        if (m_shape != TerrainShape::Sphere) {
            return true;
        }

        /// Ближайшая и самая дальняя точки коробки от центра сферы
        float_t nearSq = 0.f;
        float_t farSq = 0.f;
        for (int32_t axis = 0; axis < 3; ++axis) {
            const float_t toMin = bounds.min[axis] - m_sphereCenter[axis];
            const float_t toMax = bounds.max[axis] - m_sphereCenter[axis];

            float_t nearest = 0.f;
            if (toMin > 0.f) {
                nearest = toMin;
            }
            else if (toMax < 0.f) {
                nearest = toMax;
            }
            const float_t farthest = std::max(std::abs(toMin), std::abs(toMax));

            nearSq += nearest * nearest;
            farSq += farthest * farthest;
        }

        return nearSq <= m_sphereOuterRadius * m_sphereOuterRadius && farSq >= m_sphereInnerRadius * m_sphereInnerRadius;
    }

    SR_MATH_NS::AABB TerrainDeformation::GetBounds() const noexcept {
        const SR_MATH_NS::FVector3 extents = size.Abs();
        return SR_MATH_NS::AABB(position - extents, position + extents);
    }

    void Terrain::AddDeformation(const TerrainDeformation& deformation) {
        /// Правки плотности - в координатах террейна, иначе после сдвига мира они уехали бы вместе с ним
        TerrainDeformation local = deformation;
        local.position = ToTerrainSpace(deformation.position);
        AddLocalDeformation(local);
    }

    void Terrain::AddLocalDeformation(const TerrainDeformation& deformation) {
        if (deformation.strength <= 0.f) {
            return;
        }
        m_pendingDeformations.emplace_back(deformation);
    }

    void Terrain::ClearDeformations() {
        m_pendingDeformations.clear();

        if (m_editBlocks.empty()) {
            return;
        }

        SR_TRACY_ZONE;

        SR_MATH_NS::IVector3 minBlock = m_editBlocks.begin()->first;
        SR_MATH_NS::IVector3 maxBlock = minBlock;
        for (auto&& [blockCoord, pBlock] : m_editBlocks) {
            minBlock = SR_MATH_NS::IVector3(std::min(minBlock.x, blockCoord.x), std::min(minBlock.y, blockCoord.y), std::min(minBlock.z, blockCoord.z));
            maxBlock = SR_MATH_NS::IVector3(std::max(maxBlock.x, blockCoord.x), std::max(maxBlock.y, blockCoord.y), std::max(maxBlock.z, blockCoord.z));
        }

        m_editBlocks.clear();

        if (!m_chunkGenerator) {
            return;
        }

        /// Точки блока - [coord * size, coord * size + size - 1], точка d лежит на (d - 0.5) * voxelSize
        constexpr int32_t blockSize = SR_TERRAIN_EDIT_BLOCK_SIZE;
        const SR_MATH_NS::FVector3 voxelSize = m_chunkGenerator->GetVoxelSize();
        const SR_MATH_NS::AABB region(
            SR_MATH_NS::FVector3(
                (static_cast<float_t>(minBlock.x * blockSize) - 0.5f) * voxelSize.x,
                (static_cast<float_t>(minBlock.y * blockSize) - 0.5f) * voxelSize.y,
                (static_cast<float_t>(minBlock.z * blockSize) - 0.5f) * voxelSize.z
            ),
            SR_MATH_NS::FVector3(
                (static_cast<float_t>(maxBlock.x * blockSize + blockSize - 1) - 0.5f) * voxelSize.x,
                (static_cast<float_t>(maxBlock.y * blockSize + blockSize - 1) - 0.5f) * voxelSize.y,
                (static_cast<float_t>(maxBlock.z * blockSize + blockSize - 1) - 0.5f) * voxelSize.z
            )
        );

        AddDensityChange(region);
        m_chunkGenerator->InvalidateRegion(region);
    }

    void Terrain::AddDensityChange(const SR_MATH_NS::AABB& bounds) {
        ++m_densityRevision;

        if (m_densityChanges.size() >= SR_TERRAIN_DENSITY_CHANGES_HISTORY) {
            m_densityChanges.erase(m_densityChanges.begin());
        }

        DensityChange& change = m_densityChanges.emplace_back();
        change.revision = m_densityRevision;
        change.bounds = bounds;
    }

    bool Terrain::ForEachDensityChangeSince(uint64_t revision, const SR_HTYPES_NS::Function<void(const SR_MATH_NS::AABB&)>& callback) const {
        if (revision >= m_densityRevision) {
            return true;
        }

        const bool isComplete = !m_densityChanges.empty() && m_densityChanges.front().revision <= revision + 1;

        for (auto&& change : m_densityChanges) {
            if (change.revision > revision) {
                callback(change.bounds);
            }
        }

        return isComplete;
    }

    void Terrain::LateUpdate() {
        Super::LateUpdate();

        if (m_pendingDeformations.empty()) {
            return;
        }

        SR_TRACY_ZONE;

        /// Область всех деформаций кадра: чанки перегенерируются один раз, а не на каждую деформацию
        SR_MATH_NS::AABB region = m_pendingDeformations[0].GetBounds();
        for (auto&& deformation : m_pendingDeformations) {
            ApplyDeformation(deformation);

            const SR_MATH_NS::AABB bounds = deformation.GetBounds();
            region.min = SR_MATH_NS::FVector3(std::min(region.min.x, bounds.min.x), std::min(region.min.y, bounds.min.y), std::min(region.min.z, bounds.min.z));
            region.max = SR_MATH_NS::FVector3(std::max(region.max.x, bounds.max.x), std::max(region.max.y, bounds.max.y), std::max(region.max.z, bounds.max.z));
        }

        m_pendingDeformations.clear();

        AddDensityChange(region);

        if (m_chunkGenerator) {
            m_chunkGenerator->InvalidateRegion(region);
        }
    }

    void Terrain::ApplyDeformation(const TerrainDeformation& deformation) {
        SR_TRACY_ZONE;

        if (!m_chunkGenerator) {
            return;
        }

        /// Точка плотности d лежит в мире на (d - 0.5) * voxelSize (см. Density.srsl).
        /// Плотность измеряется в вокселях, поэтому strength (метры) делится на размер вокселя.
        const SR_MATH_NS::FVector3 voxelSize = m_chunkGenerator->GetVoxelSize();
        const SR_MATH_NS::FVector3 size = SR_MATH_NS::FVector3(
            std::max(std::abs(deformation.size.x), 0.001f),
            std::max(std::abs(deformation.size.y), 0.001f),
            std::max(std::abs(deformation.size.z), 0.001f)
        );
        const float_t strength = (deformation.isAdditive ? deformation.strength : -deformation.strength) / voxelSize.y;

        const SR_MATH_NS::AABB bounds = deformation.GetBounds();
        const SR_MATH_NS::IVector3 minPoint(
            static_cast<int32_t>(std::floor(bounds.min.x / voxelSize.x + 0.5f)),
            static_cast<int32_t>(std::floor(bounds.min.y / voxelSize.y + 0.5f)),
            static_cast<int32_t>(std::floor(bounds.min.z / voxelSize.z + 0.5f))
        );
        const SR_MATH_NS::IVector3 maxPoint(
            static_cast<int32_t>(std::ceil(bounds.max.x / voxelSize.x + 0.5f)),
            static_cast<int32_t>(std::ceil(bounds.max.y / voxelSize.y + 0.5f)),
            static_cast<int32_t>(std::ceil(bounds.max.z / voxelSize.z + 0.5f))
        );

        constexpr int32_t blockSize = SR_TERRAIN_EDIT_BLOCK_SIZE;

        for (int32_t z = minPoint.z; z <= maxPoint.z; ++z) {
            for (int32_t y = minPoint.y; y <= maxPoint.y; ++y) {
                for (int32_t x = minPoint.x; x <= maxPoint.x; ++x) {
                    const SR_MATH_NS::FVector3 worldPos(
                        (static_cast<float_t>(x) - 0.5f) * voxelSize.x,
                        (static_cast<float_t>(y) - 0.5f) * voxelSize.y,
                        (static_cast<float_t>(z) - 0.5f) * voxelSize.z
                    );
                    const SR_MATH_NS::FVector3 local = (worldPos - deformation.position) / size;

                    /// Нормированное расстояние до границы формы: 0 в центре, 1 на границе
                    float_t distance = 0.f;
                    if (deformation.shape == TerrainDeformationShape::Box) {
                        distance = std::max({ std::abs(local.x), std::abs(local.y), std::abs(local.z) });
                    }
                    else {
                        distance = local.Length();
                    }

                    if (distance >= 1.f) {
                        continue;
                    }

                    const SR_MATH_NS::IVector3 blockCoord(
                        static_cast<int32_t>(std::floor(static_cast<float_t>(x) / blockSize)),
                        static_cast<int32_t>(std::floor(static_cast<float_t>(y) / blockSize)),
                        static_cast<int32_t>(std::floor(static_cast<float_t>(z) / blockSize))
                    );

                    auto&& pBlock = m_editBlocks[blockCoord];
                    if (!pBlock) {
                        pBlock = SR_UTILS_NS::RawPointerHolder<DensityEditBlock>(new DensityEditBlock());
                    }

                    const int32_t lx = x - blockCoord.x * blockSize;
                    const int32_t ly = y - blockCoord.y * blockSize;
                    const int32_t lz = z - blockCoord.z * blockSize;
                    pBlock->values[(lz * blockSize + ly) * blockSize + lx] += strength * (1.f - distance);
                }
            }
        }
    }

    float_t Terrain::GetDensityOffset(const SR_MATH_NS::IVector3& point) const {
        constexpr int32_t blockSize = SR_TERRAIN_EDIT_BLOCK_SIZE;

        const SR_MATH_NS::IVector3 blockCoord(
            static_cast<int32_t>(std::floor(static_cast<float_t>(point.x) / blockSize)),
            static_cast<int32_t>(std::floor(static_cast<float_t>(point.y) / blockSize)),
            static_cast<int32_t>(std::floor(static_cast<float_t>(point.z) / blockSize))
        );

        auto&& pIt = m_editBlocks.find(blockCoord);
        if (pIt == m_editBlocks.end()) {
            return 0.f;
        }

        const int32_t lx = point.x - blockCoord.x * blockSize;
        const int32_t ly = point.y - blockCoord.y * blockSize;
        const int32_t lz = point.z - blockCoord.z * blockSize;
        return pIt->second->values[(lz * blockSize + ly) * blockSize + lx];
    }

    bool Terrain::HasDensityOffsets(const SR_MATH_NS::IVector3& min, const SR_MATH_NS::IVector3& max) const {
        if (m_editBlocks.empty()) {
            return false;
        }

        constexpr int32_t blockSize = SR_TERRAIN_EDIT_BLOCK_SIZE;

        const auto toBlock = [](int32_t v) {
            return static_cast<int32_t>(std::floor(static_cast<float_t>(v) / blockSize));
        };

        const SR_MATH_NS::IVector3 minBlock(toBlock(min.x), toBlock(min.y), toBlock(min.z));
        const SR_MATH_NS::IVector3 maxBlock(toBlock(max.x), toBlock(max.y), toBlock(max.z));

        const uint64_t rangeBlocks =
            static_cast<uint64_t>(maxBlock.x - minBlock.x + 1) *
            static_cast<uint64_t>(maxBlock.y - minBlock.y + 1) *
            static_cast<uint64_t>(maxBlock.z - minBlock.z + 1);

        /// Перебираем меньшее из двух. Дальний LOD-чанк покрывает ~1000 блоков по оси (10^9 поисков) - его проверяем
        /// по списку правок, иначе после первого копания каждая перегенерация крупного чанка вешала кадр
        if (rangeBlocks > static_cast<uint64_t>(m_editBlocks.size())) {
            for (auto&& [blockCoord, pBlock] : m_editBlocks) {
                if (blockCoord.x >= minBlock.x && blockCoord.x <= maxBlock.x &&
                    blockCoord.y >= minBlock.y && blockCoord.y <= maxBlock.y &&
                    blockCoord.z >= minBlock.z && blockCoord.z <= maxBlock.z)
                {
                    return true;
                }
            }
            return false;
        }

        for (int32_t z = minBlock.z; z <= maxBlock.z; ++z) {
            for (int32_t y = minBlock.y; y <= maxBlock.y; ++y) {
                for (int32_t x = minBlock.x; x <= maxBlock.x; ++x) {
                    if (m_editBlocks.find(SR_MATH_NS::IVector3(x, y, z)) != m_editBlocks.end()) {
                        return true;
                    }
                }
            }
        }

        return false;
    }

    void Terrain::ForEachDensityEditBlock(const SR_HTYPES_NS::Function<void(const SR_MATH_NS::IVector3&)>& callback) const {
        for (auto&& [blockCoord, pBlock] : m_editBlocks) {
            callback(blockCoord);
        }
    }

    bool Terrain::CollectDensityOffsets(const SR_MATH_NS::IVector3& origin, int32_t step, int32_t axis, float_t* pOffsets) const {
        if (axis <= 0 || step <= 0) {
            return false;
        }

        constexpr int32_t blockSize = SR_TERRAIN_EDIT_BLOCK_SIZE;

        std::memset(pOffsets, 0, static_cast<uint64_t>(axis) * axis * axis * sizeof(float_t));

        if (m_editBlocks.empty()) {
            return false;
        }

        const auto floorDiv = [](int32_t value, int32_t divisor) {
            return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
        };

        const auto ceilDiv = [&floorDiv](int32_t value, int32_t divisor) {
            return -floorDiv(-value, divisor);
        };

        const SR_MATH_NS::IVector3 last = origin + SR_MATH_NS::IVector3((axis - 1) * step);
        const SR_MATH_NS::IVector3 minBlock(floorDiv(origin.x, blockSize), floorDiv(origin.y, blockSize), floorDiv(origin.z, blockSize));
        const SR_MATH_NS::IVector3 maxBlock(floorDiv(last.x, blockSize), floorDiv(last.y, blockSize), floorDiv(last.z, blockSize));

        bool hasOffsets = false;

        const auto applyBlock = [&](const SR_MATH_NS::IVector3& blockCoord, const DensityEditBlock& block) {
            std::array<int32_t, 3> from = { };
            std::array<int32_t, 3> to = { };
            for (int32_t i = 0; i < 3; ++i) {
                const int32_t blockStart = blockCoord[i] * blockSize - origin[i];
                from[i] = std::max(ceilDiv(blockStart, step), 0);
                to[i] = std::min(floorDiv(blockStart + blockSize - 1, step), axis - 1);
                if (from[i] > to[i]) {
                    return;
                }
            }

            for (int32_t z = from[2]; z <= to[2]; ++z) {
                const int32_t lz = origin.z + z * step - blockCoord.z * blockSize;
                for (int32_t y = from[1]; y <= to[1]; ++y) {
                    const int32_t ly = origin.y + y * step - blockCoord.y * blockSize;
                    const uint64_t rowOffset = (static_cast<uint64_t>(z) * axis + y) * axis;
                    for (int32_t x = from[0]; x <= to[0]; ++x) {
                        const int32_t lx = origin.x + x * step - blockCoord.x * blockSize;
                        const float_t offset = block.values[(lz * blockSize + ly) * blockSize + lx];
                        pOffsets[rowOffset + x] = offset;
                        hasOffsets |= !SR_EQUALS(offset, 0.f);
                    }
                }
            }
        };

        const uint64_t rangeBlocks =
            static_cast<uint64_t>(maxBlock.x - minBlock.x + 1) *
            static_cast<uint64_t>(maxBlock.y - minBlock.y + 1) *
            static_cast<uint64_t>(maxBlock.z - minBlock.z + 1);

        if (rangeBlocks > static_cast<uint64_t>(m_editBlocks.size())) {
            for (auto&& [blockCoord, pBlock] : m_editBlocks) {
                if (blockCoord.x >= minBlock.x && blockCoord.x <= maxBlock.x &&
                    blockCoord.y >= minBlock.y && blockCoord.y <= maxBlock.y &&
                    blockCoord.z >= minBlock.z && blockCoord.z <= maxBlock.z)
                {
                    applyBlock(blockCoord, *pBlock.Get());
                }
            }
            return hasOffsets;
        }

        for (int32_t z = minBlock.z; z <= maxBlock.z; ++z) {
            for (int32_t y = minBlock.y; y <= maxBlock.y; ++y) {
                for (int32_t x = minBlock.x; x <= maxBlock.x; ++x) {
                    const SR_MATH_NS::IVector3 blockCoord(x, y, z);
                    if (auto&& pIt = m_editBlocks.find(blockCoord); pIt != m_editBlocks.end()) {
                        applyBlock(blockCoord, *pIt->second.Get());
                    }
                }
            }
        }

        return hasOffsets;
    }
}
