//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterSurface.h>
#include <Engine/World/WaterGrid.h>

#include <Graphics/Render/ShaderGlobals.h>
#include <Graphics/Types/Geometry/ProceduralMesh.h>

#include <Utils/ECS/Transform.h>
#include <Utils/Common/Vertices.h>

namespace SR_CORE_NS {
    static const SR_UTILS_NS::String WATER_SURFACE_INFO_NAME = "waterSurfaceInfo";
    static const SR_UTILS_NS::String WATER_SURFACE_ORIGIN_NAME = "waterSurfaceOrigin";
    static const SR_UTILS_NS::String WATER_SURFACE_BLOCKS_NAME = "waterSurfaceBlocks";
    static const SR_UTILS_NS::String WATER_SURFACE_COLUMNS_NAMES[4] = {
        "waterSurfaceColumns0", "waterSurfaceColumns1", "waterSurfaceColumns2", "waterSurfaceColumns3"
    };
    static const SR_UTILS_NS::String WATER_SURFACE_LEVELS_NAME = "waterSurfaceLevels";

    /// Водоёмов с опущенным уровнем, которые знает шейдер поверхности (размер waterLakes)
    static constexpr uint32_t WATER_MAX_SURFACE_LAKES = 16;
    static const SR_UTILS_NS::String WATER_LAKES_NAME = "waterLakes";
    static const SR_UTILS_NS::String WATER_LAKES_INFO_NAME = "waterLakesInfo";

    void WaterSurface::Update(Terrain& terrain, const SR_UTILS_NS::Path& material, SR_UTILS_NS::StringAtom layer, uint32_t rings,
        uint32_t segments, float_t innerRadius, float_t distance
    ) {
        if (material.empty()) {
            Destroy();
            return;
        }

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (!pPool) {
            return;
        }

        /// Объект живёт под пулом чанков: его дети не сохраняются со сценой, локальные координаты - координаты террейна
        if (!m_object || m_object->IsDestroyed()) {
            pPool->SetChildrenTransient(true);
            m_object = pPool->CreateChild("Water Surface");
            if (!m_object) {
                return;
            }

            m_mesh = m_object->AddComponent<SR_GTYPES_NS::ProceduralMesh>();
            if (!m_mesh) {
                SR_ERROR("WaterSurface::Update() : failed to add water surface mesh!");
                Destroy();
                return;
            }

            m_object->SetLayer(layer);
            m_mesh->SetMaterial(material);
            m_mesh->SetCastShadows(false);
            m_mesh->SetUseColorBuffer(false);
            m_meshRadius = -1.f;
        }

        const SR_MATH_NS::FVector3 observer = terrain.GetObserver().position;
        const bool isSphere = terrain.GetShape() == TerrainShape::Sphere;

        SR_MATH_NS::FVector3 up(0.f, 1.f, 0.f);
        SR_MATH_NS::FVector3 base(observer.x, 0.f, observer.z);
        float_t meshRadius = 0.f;

        if (isSphere) {
            const SR_MATH_NS::FVector3 fromCenter = observer - terrain.GetSphereCenter();
            const float_t observerRadius = std::max(fromCenter.Length(), 1.f);
            up = fromCenter / observerRadius;

            /// Сетка строится на сфере радиуса наблюдателя и перестраивается при его смене больше чем на 1%:
            /// вершины на уровень воды переносит шейдер
            const bool isMeshValid = m_meshRadius > 0.f && std::abs(observerRadius - m_meshRadius) < m_meshRadius * 0.01f;
            meshRadius = isMeshValid ? m_meshRadius : observerRadius;

            base = terrain.GetSphereCenter() + up * meshRadius;
        }

        if (!SR_EQUALS(meshRadius, m_meshRadius) || m_meshRings != rings || m_meshSegments != segments) {
            BuildMesh(meshRadius, rings, segments, innerRadius, distance);
        }

        const SR_MATH_NS::FVector3 helper = std::abs(up.y) < 0.9f ? SR_MATH_NS::FVector3(0.f, 1.f, 0.f) : SR_MATH_NS::FVector3(1.f, 0.f, 0.f);
        const SR_MATH_NS::FVector3 right = helper.Cross(up).Normalized();
        const SR_MATH_NS::FVector3 forward = right.Cross(up).Normalized();

        auto&& pTransform = m_object->GetTransform();
        pTransform->SetTranslation(base);
        pTransform->SetQuaternion(SR_MATH_NS::Quaternion::FromBasis(right, up, forward));

        UpdateShaderGlobals(terrain);
    }

    void WaterSurface::BuildMesh(float_t radius, uint32_t rings, uint32_t segments, float_t innerRadius, float_t distance) {
        SR_TRACY_ZONE;

        m_meshRadius = radius;
        m_meshRings = rings;
        m_meshSegments = segments;

        if (!m_mesh) {
            return;
        }

        const uint32_t ringsCount = std::max<uint32_t>(rings, 2);
        const uint32_t segmentsCount = std::max<uint32_t>(segments, 3);
        const float_t inner = std::max(innerRadius, 0.01f);
        const float_t outer = std::max(distance, inner * 2.f);
        const float_t growth = std::pow(outer / inner, 1.f / static_cast<float_t>(ringsCount - 1));

        SR_UTILS_NS::VertexDataBuffer vertices;
        vertices.SetLayout(SR_UTILS_NS::VertexLayoutDescription()
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Position, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
        );
        vertices.Allocate(1 + static_cast<uint64_t>(ringsCount) * segmentsCount);

        /// Кольцо на расстоянии distance по поверхности: на сфере - через угол от точки наблюдателя, начало - на поверхности
        auto&& ringPoint = [radius](float_t ringDistance, float_t angle) -> SR_MATH_NS::FVector3 {
            if (radius <= 0.f) {
                return SR_MATH_NS::FVector3(ringDistance * std::cos(angle), 0.f, ringDistance * std::sin(angle));
            }
            const float_t arc = std::min(ringDistance / radius, static_cast<float_t>(SR_PI) * 0.5f);
            const float_t planar = radius * std::sin(arc);
            return SR_MATH_NS::FVector3(planar * std::cos(angle), radius * std::cos(arc) - radius, planar * std::sin(angle));
        };

        vertices.SetVertexT(0, SR_UTILS_NS::VertexAttribute::Position, SR_MATH_NS::FVector3(0.f));

        float_t ringDistance = inner;
        for (uint32_t ring = 0; ring < ringsCount; ++ring) {
            for (uint32_t segment = 0; segment < segmentsCount; ++segment) {
                const float_t angle = static_cast<float_t>(segment) / static_cast<float_t>(segmentsCount) * static_cast<float_t>(SR_PI) * 2.f;
                vertices.SetVertexT(1 + ring * segmentsCount + segment, SR_UTILS_NS::VertexAttribute::Position, ringPoint(ringDistance, angle));
            }
            ringDistance *= growth;
        }

        SR_HTYPES_NS::FastMemoryArray<uint32_t> indices;
        indices.resize(static_cast<uint64_t>(segmentsCount) * 3 + static_cast<uint64_t>(ringsCount - 1) * segmentsCount * 6);
        uint64_t index = 0;

        for (uint32_t segment = 0; segment < segmentsCount; ++segment) {
            const uint32_t next = (segment + 1) % segmentsCount;
            indices[index++] = 0;
            indices[index++] = 1 + next;
            indices[index++] = 1 + segment;
        }

        for (uint32_t ring = 0; ring + 1 < ringsCount; ++ring) {
            const uint32_t innerFirst = 1 + ring * segmentsCount;
            const uint32_t outerFirst = innerFirst + segmentsCount;
            for (uint32_t segment = 0; segment < segmentsCount; ++segment) {
                const uint32_t next = (segment + 1) % segmentsCount;
                indices[index++] = innerFirst + segment;
                indices[index++] = innerFirst + next;
                indices[index++] = outerFirst + segment;
                indices[index++] = outerFirst + segment;
                indices[index++] = innerFirst + next;
                indices[index++] = outerFirst + next;
            }
        }

        m_mesh->SetIndexedVertices(vertices);
        m_mesh->SetIndices(indices.data(), indices.size());
    }

    void WaterSurface::UpdateShaderGlobals(const Terrain& terrain) {
        auto&& pGenerator = dynamic_cast<TerrainChunkDataMarchingCubesGenerator*>(terrain.GetChunkDataGenerator());
        if (!pGenerator) {
            return;
        }

        /// Шейдер поверхности видит параметры водоёмов те же, что у шейдера плотности
        auto&& parameters = pGenerator->GetDensityParameters();
        if (parameters == m_appliedParameters) {
            return;
        }

        auto&& globals = SR_GRAPH_NS::ShaderGlobals::Instance();
        for (auto&& parameter : parameters) {
            globals.SetVector(SR_UTILS_NS::String(parameter.name.c_str()), parameter.value.x, parameter.value.y, parameter.value.z, parameter.value.w);
        }

        m_appliedParameters = parameters;
    }

    void WaterSurface::BuildColumns(const Terrain& terrain, WaterBlock& block) {
        int32_t& axis = block.surfaceAxis;
        auto&& words = block.surfaceWords;
        block.hasSurface = false;

        const float_t voxelHeight = WaterGrid::GetVoxelHeight(terrain);

        const SR_MATH_NS::IVector3 origin = block.coord * WaterBlock::SIZE;
        const SR_MATH_NS::FVector3 up = terrain.GetLocalUpDirection(WaterGrid::GetPointPosition(terrain, origin + SR_MATH_NS::IVector3(WaterBlock::SIZE / 2)));

        /// Столбец - точки вдоль оси, ближайшей к "вверх": поверхность водоёма пересекает каждый столбец блока не больше раза
        axis = 0;
        for (int32_t i = 1; i < 3; ++i) {
            if (std::abs(WaterGrid::AxisValue(up, i)) > std::abs(WaterGrid::AxisValue(up, axis))) {
                axis = i;
            }
        }
        const bool isAscending = WaterGrid::AxisValue(up, axis) > 0.f;

        /// -1 - у поверхности грунт или поверхность не в этом блоке, 0 - сухо, 1 - вода
        std::array<int8_t, WaterBlock::SIZE * WaterBlock::SIZE> states = { };
        bool hasState = false;

        for (int32_t v = 0; v < WaterBlock::SIZE; ++v) {
            for (int32_t u = 0; u < WaterBlock::SIZE; ++u) {
                int8_t state = -1;

                for (int32_t step = 0; step < WaterBlock::SIZE; ++step) {
                    const int32_t k = isAscending ? step : WaterBlock::SIZE - 1 - step;
                    int32_t index = 0;
                    if (axis == 0) {
                        index = WaterGrid::BlockIndex(k, u, v);
                    }
                    else if (axis == 1) {
                        index = WaterGrid::BlockIndex(u, k, v);
                    }
                    else {
                        index = WaterGrid::BlockIndex(u, v, k);
                    }

                    const float_t depth = block.surfaceLevel > 0.f ? block.surfaceLevel - block.height[index] : block.depth[index];
                    if (depth <= SR_WATER_NO_DEPTH * 0.5f) {
                        break;
                    }

                    /// Первая снизу точка не глубже вокселя - клетка у самой поверхности
                    if (depth >= 0.f && depth < voxelHeight) {
                        if (block.fill[index] >= SR_WATER_SURFACE_MIN_FILL) {
                            state = 1;
                        }
                        else if (WaterGrid::CellFill(block.ground[index], depth, voxelHeight) > 0) {
                            state = 0;
                        }
                        break;
                    }
                }

                states[v * WaterBlock::SIZE + u] = state;
                hasState = hasState || state >= 0;
            }
        }

        if (!hasState) {
            return;
        }

        /// Столбец без своего состояния берёт воду соседа: поверхность над грунтом скрыта им самим, а у кромки
        /// выкопанного вода не должна обрываться раньше берега
        words.fill(0.f);
        for (int32_t v = 0; v < WaterBlock::SIZE; ++v) {
            for (int32_t u = 0; u < WaterBlock::SIZE; ++u) {
                const int32_t column = v * WaterBlock::SIZE + u;
                bool isWet = states[column] == 1;

                if (states[column] < 0) {
                    for (int32_t dv = -1; dv <= 1 && !isWet; ++dv) {
                        for (int32_t du = -1; du <= 1 && !isWet; ++du) {
                            const int32_t nu = u + du;
                            const int32_t nv = v + dv;
                            if (nu < 0 || nv < 0 || nu >= WaterBlock::SIZE || nv >= WaterBlock::SIZE) {
                                continue;
                            }
                            isWet = states[nv * WaterBlock::SIZE + nu] == 1;
                        }
                    }
                }

                if (isWet) {
                    /// 16 бит на float: целые до 2^24 представимы точно
                    words[column / 16] += static_cast<float_t>(1u << (column % 16));
                }
            }
        }

        block.hasSurface = true;
    }

    void WaterSurface::UpdateBlocks(const Terrain& terrain, const SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks,
        const SR_MATH_NS::IVector3& center, uint32_t radius, bool hasMeshes
    ) {
        if (center != m_blocksCenter) {
            m_blocksCenter = center;
            m_isBlocksDirty = true;
        }

        if (!m_isBlocksDirty || !m_object) {
            return;
        }

        SR_TRACY_ZONE;

        m_isBlocksDirty = false;

        auto&& globals = SR_GRAPH_NS::ShaderGlobals::Instance();
        const float_t voxelSize = WaterGrid::GetVoxelSize(terrain).y;

        /// Шейдер переводит точку в координаты террейна прибавлением центра сферы; плоский мир не поддержан
        if (terrain.GetShape() != TerrainShape::Sphere) {
            globals.SetVector(WATER_SURFACE_INFO_NAME, 0.f, voxelSize, 0.f, 0.f);
            m_blocks.clear();
            return;
        }

        auto&& candidates = m_candidates;
        candidates.clear();
        for (auto&& [coord, pBlock] : blocks) {
            /// Сухой блок без пустоты под уровнем водоёма шейдер и без данных не заливает
            const bool isNeeded = pBlock->hasWater || pBlock->hasZoneWater;
            const bool hasOwnWater = (pBlock->isTouched && pBlock->isFlooded) || pBlock->isSimulated;
            /// Блок с мешем передаётся, только чтобы скрыть в нём воду водоёма: вне зоны водоёма её там нет
            const bool isMeshOnly = hasMeshes && pBlock->isSimulated && !pBlock->hasZoneWater;
            if (hasOwnWater && !isMeshOnly && pBlock->hasSurface && isNeeded && WaterGrid::Chebyshev(coord - center) <= static_cast<int32_t>(radius)) {
                candidates.emplace_back(pBlock.Get());
            }
        }

        /// Блоки с мешем - первыми: без них сетка колец рисовала бы воду водоёма поверх меша
        std::sort(candidates.begin(), candidates.end(), [&center, hasMeshes](const WaterBlock* pLeft, const WaterBlock* pRight) {
            if (hasMeshes && pLeft->isSimulated != pRight->isSimulated) {
                return pLeft->isSimulated;
            }
            const int32_t left = WaterGrid::Chebyshev(pLeft->coord - center);
            const int32_t right = WaterGrid::Chebyshev(pRight->coord - center);
            if (left != right) {
                return left < right;
            }
            if (pLeft->coord.x != pRight->coord.x) {
                return pLeft->coord.x < pRight->coord.x;
            }
            if (pLeft->coord.y != pRight->coord.y) {
                return pLeft->coord.y < pRight->coord.y;
            }
            return pLeft->coord.z < pRight->coord.z;
        });

        const uint32_t count = std::min<uint32_t>(static_cast<uint32_t>(candidates.size()), SR_WATER_MAX_SURFACE_BLOCKS);

        const bool isOverflow = candidates.size() > SR_WATER_MAX_SURFACE_BLOCKS;
        if (isOverflow && !m_isBlocksOverflow) {
            SR_WARN("WaterSurface::UpdateBlocks() : {} blocks need the surface shader, it takes {}: water of the farthest is drawn at the level of its water body",
                candidates.size(), SR_WATER_MAX_SURFACE_BLOCKS);
        }
        m_isBlocksOverflow = isOverflow;

        bool isSame = count == m_blocks.size();
        for (uint32_t i = 0; i < count && isSame; ++i) {
            isSame = candidates[i]->coord == m_blocks[i].coord && candidates[i]->version == m_blocks[i].version;
        }

        if (!isSame) {
            m_blocks.clear();
            for (uint32_t i = 0; i < count; ++i) {
                const WaterBlock& block = *candidates[i];
                auto&& words = block.surfaceWords;

                /// Блок с мешем шейдер узнаёт по оси + 4: кольца в нём отбрасываются по клетке самой поверхности, как у меша
                const int32_t axisCode = block.surfaceAxis + ((hasMeshes && block.isSimulated) ? 4 : 0);
                globals.SetArrayElement(WATER_SURFACE_BLOCKS_NAME, i,
                    static_cast<float_t>(block.coord.x), static_cast<float_t>(block.coord.y), static_cast<float_t>(block.coord.z), static_cast<float_t>(axisCode));
                for (uint32_t part = 0; part < 4; ++part) {
                    globals.SetArrayElement(WATER_SURFACE_COLUMNS_NAMES[part], i,
                        words[part * 4], words[part * 4 + 1], words[part * 4 + 2], words[part * 4 + 3]);
                }

                m_blocks.emplace_back(BlockKey { block.coord, block.version });
            }

            for (uint32_t i = 0; i < count; i += 4) {
                std::array<float_t, 4> levels = { };
                for (uint32_t part = 0; part < 4 && i + part < count; ++part) {
                    levels[part] = candidates[i + part]->surfaceLevel;
                }
                globals.SetArrayElement(WATER_SURFACE_LEVELS_NAME, i / 4, levels[0], levels[1], levels[2], levels[3]);
            }
        }

        const SR_MATH_NS::FVector3 sphereCenter = terrain.GetSphereCenter();
        globals.SetVector(WATER_SURFACE_ORIGIN_NAME, sphereCenter.x, sphereCenter.y, sphereCenter.z, 0.f);
        globals.SetVector(WATER_SURFACE_INFO_NAME, static_cast<float_t>(count), voxelSize, static_cast<float_t>(WaterBlock::SIZE), 0.f);
    }

    void WaterSurface::UpdateLakes(const WaterLakes& lakes) {
        auto&& globals = SR_GRAPH_NS::ShaderGlobals::Instance();

        uint32_t count = 0;
        uint32_t lowered = 0;
        for (auto&& [id, lake] : lakes.GetLakes()) {
            if (lake.appliedDrop <= 0.f) {
                continue;
            }
            ++lowered;
            if (count < WATER_MAX_SURFACE_LAKES) {
                globals.SetArrayElement(WATER_LAKES_NAME, count++, static_cast<float_t>(id), lake.appliedDrop, 0.f, 0.f);
            }
        }

        const bool isOverflow = lowered > WATER_MAX_SURFACE_LAKES;
        if (isOverflow && !m_isLakesOverflow) {
            SR_WARN("WaterSurface::UpdateLakes() : {} lowered water bodies, the surface shader takes {}: the rest are drawn at their original level",
                lowered, WATER_MAX_SURFACE_LAKES);
        }
        m_isLakesOverflow = isOverflow;

        globals.SetVector(WATER_LAKES_INFO_NAME, static_cast<float_t>(count), 0.f, 0.f, 0.f);
    }

    void WaterSurface::Destroy() {
        if (m_object && !m_object->IsDestroyed()) {
            m_object->Destroy();
        }
        m_object = nullptr;
        m_mesh = nullptr;
        m_meshRadius = -1.f;
        m_appliedParameters.clear();
        m_blocks.clear();
        m_isBlocksDirty = true;
    }
}
