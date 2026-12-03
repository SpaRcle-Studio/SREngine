//
// Created by Monika on 27.09.2026.
//

#include <Engine/World/TerrainGrassRenderer.h>

#include <Graphics/Pipeline/Pipeline.h>
#include <Graphics/Render/RenderScene.h>
#include <Graphics/Memory/UBOManager.h>
#include <Graphics/Memory/DescriptorManager.h>
#include <Graphics/Types/Shader.h>

#include <Utils/ECS/Transform.h>

#include <Codegen/TerrainGrassRenderer.generated.hpp>

namespace SR_CORE_NS {
    /// Раскладка инстанс-буфера должна совпадать с TerrainGrassInstance байт в байт.
    /// VertexLayoutDescription выравнивает начало каждого атрибута по 16 байт:
    /// CUSTOM0 = (position.xyz, rank), CUSTOM1 = (normal.xyz, random), CUSTOM2 = variation (UNorm8) - смещения 0, 16, 32, шаг 36.
    static const auto TerrainGrassInstanceLayout = SR_UTILS_NS::VertexLayoutDescription()
        .AddAttribute(SR_UTILS_NS::VertexAttribute::Custom0, SR_UTILS_NS::VertexAttributeFormat::Float32, 4)
        .AddAttribute(SR_UTILS_NS::VertexAttribute::Custom1, SR_UTILS_NS::VertexAttributeFormat::Float32, 4)
        .AddAttribute(SR_UTILS_NS::VertexAttribute::Custom2, SR_UTILS_NS::VertexAttributeFormat::UNorm8, 4)
        .SetInstanced(true);

    static const SR_UTILS_NS::StringAtom SHADER_GRASS_ORIGIN = "grassOrigin";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_UP = "grassUp";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_FULL_DENSITY_DISTANCE = "grassFullDensityDistance";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_MAX_DISTANCE = "grassMaxDistance";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_FALLOFF = "grassFalloff";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_MIN_KEEP = "grassMinKeep";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_DENSITY_SCALE = "grassDensityScale";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_SEGMENTS = "grassSegments";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_LOW_SEGMENTS = "grassLowSegments";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_FAR_SEGMENTS = "grassFarSegments";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_CARD_QUADS = "grassCardQuads";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_LOW_CARD_QUADS = "grassLowCardQuads";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_FAR_CARD_QUADS = "grassFarCardQuads";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_CARD_CURVED = "grassCardCurved";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_BENDERS_COUNT = "grassBendersCount";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_BENDERS_SSBO = "grassBenders";
    static const SR_UTILS_NS::StringAtom SHADER_GRASS_BENDERS_BOUNDS = "grassBendersBounds";

    float_t TerrainGrassLodParams::GetKeepFraction(float_t distance) const noexcept {
        if (distance <= fullDensityDistance) {
            return 1.f;
        }
        if (distance >= maxDistance || maxDistance <= fullDensityDistance) {
            return 0.f;
        }
        const float_t x = 1.f - (distance - fullDensityDistance) / (maxDistance - fullDensityDistance);
        return std::max(minKeep, std::pow(x, falloff));
    }

    uint32_t TerrainGrassLodParams::GetSegmentsTier(float_t distance) const noexcept {
        if (segmentsLodDistance <= 0.f || distance < segmentsLodDistance) {
            return 0;
        }
        if (farSegmentsLodDistance <= 0.f || distance < farSegmentsLodDistance) {
            return 1;
        }
        return 2;
    }

    uint32_t TerrainGrassLodParams::GetTierSegments(uint32_t tier) const noexcept {
        const uint32_t fullCount = std::clamp<uint32_t>(segments, 1, SR_TERRAIN_GRASS_MAX_SEGMENTS);
        const uint32_t lowCount = std::clamp<uint32_t>(lowSegments, 1, fullCount);
        const uint32_t farCount = std::clamp<uint32_t>(farSegments, 1, lowCount);

        switch (tier) {
            case 0: return fullCount;
            case 1: return lowCount;
            default: return farCount;
        }
    }

    uint32_t TerrainGrassLodParams::GetTierCardQuads(uint32_t tier) const noexcept {
        const uint32_t fullCount = std::clamp<uint32_t>(cardQuads, 1, SR_TERRAIN_GRASS_MAX_CARD_QUADS);
        const uint32_t lowCount = std::clamp<uint32_t>(lowCardQuads, 1, fullCount);
        const uint32_t farCount = std::clamp<uint32_t>(farCardQuads, 1, lowCount);

        switch (tier) {
            case 0: return fullCount;
            case 1: return lowCount;
            default: return farCount;
        }
    }

    void TerrainGrassRenderer::SetInstances(SR_UTILS_NS::Vector<TerrainGrassInstance>&& instances, SR_UTILS_NS::Vector<TerrainGrassCell>&& cells) {
        SR_TRACY_ZONE;
        {
            std::lock_guard lock(m_mutex);
            m_instancesCount = static_cast<uint32_t>(instances.size());
            m_pendingInstances = std::move(instances);
            m_cells = std::move(cells);
            m_cellLevels.assign(m_cells.size(), 0);
            m_cellDistances.assign(m_cells.size(), 0.f);
            m_ranges.clear();
            m_drawnCount = 0;
            m_isDataDirty = true;
        }
        MarkRenderDirty();
    }

    void TerrainGrassRenderer::ClearInstances() {
        SR_TRACY_ZONE;
        {
            std::lock_guard lock(m_mutex);
            if (m_instancesCount == 0 && m_cells.empty()) {
                return;
            }
            m_instancesCount = 0;
            m_drawnCount = 0;
            SR_UTILS_NS::Vector<TerrainGrassInstance>().swap(m_pendingInstances);
            SR_UTILS_NS::Vector<TerrainGrassCell>().swap(m_cells);
            m_cellLevels.clear();
            m_cellDistances.clear();
            m_ranges.clear();
            m_isDataDirty = true;
            /// Пустой рендерер больше не рисуется, и Draw() не вызовется - буфер уходит в retired здесь,
            /// а освобождается в UpdateLod(), когда все кадры свапчейна пересоберутся
            Calculate();
        }
        MarkRenderDirty();
    }

    bool TerrainGrassCullCone::IsVisible(const SR_MATH_NS::AABB& bounds) const noexcept {
        const SR_MATH_NS::FVector3 center = bounds.GetCenter();
        const float_t radius = bounds.GetExtends().Length();

        const SR_MATH_NS::FVector3 toCenter = center - position;
        const float_t distance = toCenter.Length();

        if (distance <= radius) {
            return true; /// камера внутри (или вплотную к) ячейке
        }

        const float_t cosTheta = std::clamp(toCenter.Dot(direction) / distance, -1.f, 1.f);
        const float_t theta = std::acos(cosTheta);
        const float_t sphereAngle = std::asin(std::clamp(radius / distance, 0.f, 1.f));

        return theta <= halfAngle + sphereAngle;
    }

    bool TerrainGrassRenderer::UpdateLod(const SR_MATH_NS::FVector3& observer, const TerrainGrassLodParams& params, const TerrainGrassCullCone* pCone) {
        SR_TRACY_ZONE;

        bool changed = false;
        bool uniformsChanged = false;

        {
            std::lock_guard lock(m_mutex);

            /// Draw() не вызывается у пустых и выключенных рендереров, поэтому старые буферы досвобождаются и здесь.
            /// Каждый кадр свапчейна после SetDirty() пересобирает командный буфер, так что смена индекса кадра безопасна.
            if (!m_retiredVBOs.empty() && (m_ranges.empty() || !IsActive())) {
                FreeRetiredVBOs(TryGetPipeline());
            }

            if (!(m_lodParams == params)) {
                m_lodParams = params;
                uniformsChanged = true;
                changed = true;
            }

            for (size_t i = 0; i < m_cells.size(); ++i) {
                const auto& bounds = m_cells[i].bounds;

                const SR_MATH_NS::FVector3 closest(
                    std::clamp(observer.x, bounds.min.x, bounds.max.x),
                    std::clamp(observer.y, bounds.min.y, bounds.max.y),
                    std::clamp(observer.z, bounds.min.z, bounds.max.z)
                );
                const float_t distance = (observer - closest).Length();
                m_cellDistances[i] = distance;

                uint32_t buckets = 0;
                const float_t keep = params.GetDrawKeepFraction(distance);
                if (keep > 0.f) {
                    buckets = static_cast<uint32_t>(std::ceil(keep * static_cast<float_t>(SR_TERRAIN_GRASS_RANK_BUCKETS)));
                    buckets = ((buckets + SR_TERRAIN_GRASS_LOD_STEP - 1) / SR_TERRAIN_GRASS_LOD_STEP) * SR_TERRAIN_GRASS_LOD_STEP;
                    buckets = std::min(buckets, SR_TERRAIN_GRASS_RANK_BUCKETS);
                }

                /// Гистерезис: на один шаг вниз не опускаемся, иначе на границе шагов командные буферы
                /// пересобирались бы каждый кадр. Лишние травинки всё равно гасятся в шейдере.
                const uint32_t oldBuckets = m_cellLevels[i] & 0x3Fu;
                if (buckets != 0 && buckets < oldBuckets && oldBuckets - buckets <= SR_TERRAIN_GRASS_LOD_STEP) {
                    buckets = oldBuckets;
                }

                if (buckets != 0 && pCone && !pCone->IsVisible(bounds)) {
                    buckets = 0;
                }

                uint8_t level = 0;
                if (buckets != 0) {
                    level = static_cast<uint8_t>(buckets | (params.GetSegmentsTier(distance) << 6u));
                }

                if (m_cellLevels[i] != level) {
                    m_cellLevels[i] = level;
                    changed = true;
                }
            }

            if (changed) {
                RebuildRanges();
            }
        }

        if (uniformsChanged) {
            MarkUniformsDirty();
        }

        if (changed) {
            MarkRenderDirty();
        }

        return changed;
    }

    void TerrainGrassRenderer::RebuildRanges() {
        SR_TRACY_ZONE;
        m_ranges.clear();

        uint32_t drawn = 0;

        for (size_t i = 0; i < m_cells.size(); ++i) {
            const uint8_t level = m_cellLevels[i];
            const uint32_t buckets = level & 0x3Fu;
            if (buckets == 0) {
                continue;
            }

            auto&& cell = m_cells[i];
            const uint32_t count = cell.cumulative[buckets - 1];
            if (count == 0) {
                continue;
            }

            const uint32_t tier = level >> 6u;
            const float_t distance = m_cellDistances[i];

            /// Соседние ячейки лежат в буфере подряд, поэтому полностью нарисованные ячейки склеиваются в один draw call.
            if (!m_ranges.empty()) {
                auto&& last = m_ranges.back();
                if (last.start + last.count == cell.start && last.tier == tier) {
                    last.count += count;
                    last.distance = std::min(last.distance, distance);
                    drawn += count;
                    continue;
                }
            }

            m_ranges.emplace_back(DrawRange { .start = cell.start, .count = count, .tier = tier, .distance = distance });
            drawn += count;
        }

        std::sort(m_ranges.begin(), m_ranges.end(), [](const DrawRange& left, const DrawRange& right) {
            return left.distance < right.distance;
        });

        m_drawnCount = drawn;
    }

    void TerrainGrassRenderer::MarkRenderDirty() {
        if (auto&& pRenderScene = TryGetRenderScene()) {
            pRenderScene->SetDirty();
        }
    }

    void TerrainGrassRenderer::Calculate() {
        if (!m_isDataDirty) {
            return;
        }

        SR_TRACY_ZONE;

        m_isDataDirty = false;

        /// Старый буфер нельзя ни перезаписывать, ни удалять сразу: на него ссылаются закешированные командные
        /// буферы других кадров свапчейна. Он освобождается в FreeRetiredVBOs(), когда все кадры перезаписаны.
        if (m_VBO != SR_ID_INVALID) {
            m_retiredVBOs.emplace_back(RetiredVBO { .VBO = m_VBO });
            m_VBO = SR_ID_INVALID;
        }

        if (m_pendingInstances.empty()) {
            m_uploadedCount = 0;
            return;
        }

        auto&& pPipeline = GetPipeline();
        if (!pPipeline) SR_UNLIKELY_ATTRIBUTE {
            m_isDataDirty = true;
            return;
        }

        SRAssert(TerrainGrassInstanceLayout.GetStride() == sizeof(TerrainGrassInstance));
        const uint64_t size = m_pendingInstances.size() * sizeof(TerrainGrassInstance);
        m_VBO = pPipeline->AllocateVBO(SR_ID_INVALID, size, m_pendingInstances.data());

        if (m_VBO == SR_ID_INVALID) SR_UNLIKELY_ATTRIBUTE {
            SR_ERROR("TerrainGrassRenderer::Calculate() : failed to allocate grass instance buffer! Instances: {}", m_pendingInstances.size());
            m_uploadedCount = 0;
            return;
        }

        m_uploadedCount = static_cast<uint32_t>(m_pendingInstances.size());

        /// Данные уже на GPU, копия на CPU больше не нужна.
        SR_UTILS_NS::Vector<TerrainGrassInstance>().swap(m_pendingInstances);
    }

    bool TerrainGrassRenderer::Bind() {
        /// Все рендереры травы имеют одинаковый (пустой) GetVBO(), поэтому RenderQueue вызывает Bind()
        /// только у первого из них. Реальная привязка инстанс-буфера происходит в Draw().
        return true;
    }

    void TerrainGrassRenderer::Draw() {
        SR_TRACY_ZONE;

        if (m_hasErrors || m_isSuppressed) SR_UNLIKELY_ATTRIBUTE {
            return;
        }

        auto&& pPipeline = GetPipeline();

        const bool isCards = m_renderMode == TerrainGrassRenderMode::Cards;
        if (!(isCards ? EnsureCardIBOs(pPipeline) : EnsureIBOs(pPipeline))) SR_UNLIKELY_ATTRIBUTE {
            return;
        }

        static SR_THREAD_LOCAL SR_UTILS_NS::Vector<DrawRange> ranges;
        uint32_t uploadedCount = 0;
        int32_t VBO = SR_ID_INVALID;
        TerrainGrassLodParams lodParams;
        {
            std::lock_guard lock(m_mutex);
            Calculate();
            /// Текущий кадр перезаписывается и больше не будет ссылаться на старые буферы
            FreeRetiredVBOs(pPipeline);

            if (m_VBO == SR_ID_INVALID || m_uploadedCount == 0 || m_ranges.empty()) {
                return;
            }
            ranges = m_ranges;
            uploadedCount = m_uploadedCount;
            VBO = m_VBO;
            lodParams = m_lodParams;
        }

        const bool isCurvedCards = isCards && lodParams.curvedCards;
        auto&& IBOs = isCards ? (isCurvedCards ? m_curvedCardIBOs : m_cardIBOs) : m_IBOs;
        const uint32_t cardQuadIndices = isCurvedCards ? SR_TERRAIN_GRASS_CURVED_CARD_QUAD_INDICES : SR_TERRAIN_GRASS_CARD_QUAD_INDICES;

        pPipeline->BindVBO(VBO, 0, SR_GRAPH_NS::VertexInputRate::Instance);

        bool isFirst = true;
        uint32_t boundTier = SR_UINT32_MAX;

        for (auto&& range : ranges) {
            if (range.start >= uploadedCount || range.tier >= SR_TERRAIN_GRASS_SEGMENT_TIERS) SR_UNLIKELY_ATTRIBUTE {
                continue;
            }

            const uint32_t count = std::min(range.count, uploadedCount - range.start);
            pPipeline->SetDrawInstancesCount(count, range.start);

            if (boundTier != range.tier) {
                pPipeline->BindIBO(static_cast<uint32_t>(IBOs[range.tier]));
                boundTier = range.tier;
            }

            /// Индексы ступени упорядочены от верхушки к корню, поэтому травинка из segments сегментов - их префикс
            uint32_t indexCount = (4 * lodParams.GetTierSegments(range.tier) - 2) * 3;
            if (isCards) {
                indexCount = lodParams.GetTierCardQuads(range.tier) * cardQuadIndices;
            }

            if (isFirst) {
                /// Первый вызов привязывает UBO/дескрипторы, остальные диапазоны рисуются с тем же состоянием.
                SR_GRAPH_NS::DrawRenderObject(this, indexCount, m_virtualUBO, m_virtualDescriptor, m_dirtyMaterial, m_hasErrors);
                isFirst = false;
                if (m_hasErrors) SR_UNLIKELY_ATTRIBUTE {
                    break;
                }
            }
            else {
                pPipeline->DrawIndices(indexCount);
            }
        }

        pPipeline->ResetDrawInstancesCount();
    }

    bool TerrainGrassRenderer::EnsureIBOs(SR_GRAPH_NS::Pipeline* pPipeline) {
        if (!pPipeline) SR_UNLIKELY_ATTRIBUTE {
            return false;
        }

        if (m_IBOs[0] != SR_ID_INVALID) SR_LIKELY_ATTRIBUTE {
            return true;
        }

        SR_TRACY_ZONE;

        /// Вершина 0 - верхушка, ряд k (1 - под верхушкой, k = segments - корень) - вершины 1 + (k - 1) * 3 + {левый край, жилка, правый край}
        const auto rowVertex = [](uint32_t row, uint32_t column) -> uint32_t {
            return 1 + (row - 1) * 3 + column;
        };

        std::array<uint32_t, (4 * SR_TERRAIN_GRASS_MAX_SEGMENTS - 2) * 3> indices = { };

        for (uint32_t tier = 0; tier < SR_TERRAIN_GRASS_SEGMENT_TIERS; ++tier) {
            const uint32_t base = tier * SR_TERRAIN_GRASS_TIER_VERTEX_BASE;
            uint32_t index = 0;

            const auto addTriangle = [&](uint32_t a, uint32_t b, uint32_t c) {
                indices[index++] = base + a;
                indices[index++] = base + b;
                indices[index++] = base + c;
            };

            addTriangle(rowVertex(1, 0), rowVertex(1, 1), 0);
            addTriangle(rowVertex(1, 1), rowVertex(1, 2), 0);

            for (uint32_t row = 1; row < SR_TERRAIN_GRASS_MAX_SEGMENTS; ++row) {
                for (uint32_t column = 0; column < 2; ++column) {
                    const uint32_t upperLeft = rowVertex(row, column);
                    const uint32_t upperRight = rowVertex(row, column + 1);
                    const uint32_t lowerLeft = rowVertex(row + 1, column);
                    const uint32_t lowerRight = rowVertex(row + 1, column + 1);
                    addTriangle(upperLeft, upperRight, lowerLeft);
                    addTriangle(upperRight, lowerRight, lowerLeft);
                }
            }

            m_IBOs[tier] = pPipeline->AllocateIBO(indices.data(), sizeof(uint32_t), indices.size(), SR_ID_INVALID);
            if (m_IBOs[tier] == SR_ID_INVALID) SR_UNLIKELY_ATTRIBUTE {
                SR_ERROR("TerrainGrassRenderer::EnsureIBOs() : failed to allocate grass index buffer!");
                for (auto&& IBO : m_IBOs) {
                    if (IBO != SR_ID_INVALID) {
                        pPipeline->FreeIBO(&IBO);
                    }
                }
                return false;
            }
        }

        return true;
    }

    bool TerrainGrassRenderer::EnsureCardIBOs(SR_GRAPH_NS::Pipeline* pPipeline) {
        if (!pPipeline) SR_UNLIKELY_ATTRIBUTE {
            return false;
        }

        if (m_cardIBOs[0] != SR_ID_INVALID) SR_LIKELY_ATTRIBUTE {
            return true;
        }

        SR_TRACY_ZONE;

        std::array<uint32_t, SR_TERRAIN_GRASS_MAX_CARD_QUADS * SR_TERRAIN_GRASS_CURVED_CARD_QUAD_INDICES> indices = { };

        const auto freeAll = [this, pPipeline]() {
            for (auto&& IBO : m_cardIBOs) {
                if (IBO != SR_ID_INVALID) {
                    pPipeline->FreeIBO(&IBO);
                }
            }
            for (auto&& IBO : m_curvedCardIBOs) {
                if (IBO != SR_ID_INVALID) {
                    pPipeline->FreeIBO(&IBO);
                }
            }
        };

        /// Вершина квада: quad * 9 + ряд * 3 + столбец, ряд 0 - у корня. Плоский квад - полосы между столбцами 0 и 2,
        /// изогнутый - 0-1 и 1-2
        for (uint32_t variant = 0; variant < 2; ++variant) {
            const bool isCurved = variant == 1;
            auto&& IBOs = isCurved ? m_curvedCardIBOs : m_cardIBOs;
            const uint32_t columnStep = isCurved ? 1 : 2;

            for (uint32_t tier = 0; tier < SR_TERRAIN_GRASS_SEGMENT_TIERS; ++tier) {
                const uint32_t base = tier * SR_TERRAIN_GRASS_TIER_VERTEX_BASE;
                uint32_t index = 0;

                for (uint32_t quad = 0; quad < SR_TERRAIN_GRASS_MAX_CARD_QUADS; ++quad) {
                    const uint32_t quadBase = base + quad * SR_TERRAIN_GRASS_CARD_QUAD_VERTICES;

                    for (uint32_t row = 0; row < 2; ++row) {
                        for (uint32_t column = 0; column < 2; column += columnStep) {
                            const uint32_t lowerLeft = quadBase + row * 3 + column;
                            const uint32_t lowerRight = lowerLeft + columnStep;
                            const uint32_t upperLeft = lowerLeft + 3;
                            const uint32_t upperRight = lowerRight + 3;

                            indices[index++] = lowerLeft;
                            indices[index++] = lowerRight;
                            indices[index++] = upperLeft;

                            indices[index++] = lowerRight;
                            indices[index++] = upperRight;
                            indices[index++] = upperLeft;
                        }
                    }
                }

                IBOs[tier] = pPipeline->AllocateIBO(indices.data(), sizeof(uint32_t), index, SR_ID_INVALID);
                if (IBOs[tier] == SR_ID_INVALID) SR_UNLIKELY_ATTRIBUTE {
                    SR_ERROR("TerrainGrassRenderer::EnsureCardIBOs() : failed to allocate grass card index buffer!");
                    freeAll();
                    return false;
                }
            }
        }

        return true;
    }

    std::optional<int32_t> TerrainGrassRenderer::GetIBO() const {
        const int32_t IBO = m_renderMode == TerrainGrassRenderMode::Cards ? m_cardIBOs[0] : m_IBOs[0];
        if (IBO == SR_ID_INVALID) {
            return std::nullopt;
        }
        return IBO;
    }

    void TerrainGrassRenderer::UseMaterial(SR_GTYPES_NS::Shader& shader) {
        Super::UseMaterial(shader);
        UseModelMatrix(shader);
    }

    void TerrainGrassRenderer::UseModelMatrix(SR_GTYPES_NS::Shader& shader) {
        Super::UseModelMatrix(shader);

        SR_MATH_NS::FVector3 origin;
        if (auto&& pTransform = GetTransform()) SR_LIKELY_ATTRIBUTE {
            origin = pTransform->GetMatrix().GetTranslate();
        }

        TerrainGrassLodParams params;
        SR_MATH_NS::FVector3 up;
        {
            std::lock_guard lock(m_mutex);
            params = m_lodParams;
            up = m_up;
        }

        shader.SetVec3(SHADER_GRASS_ORIGIN, origin);
        shader.SetVec3(SHADER_GRASS_UP, up);
        shader.SetFloat(SHADER_GRASS_FULL_DENSITY_DISTANCE, params.fullDensityDistance);
        shader.SetFloat(SHADER_GRASS_MAX_DISTANCE, params.maxDistance);
        shader.SetFloat(SHADER_GRASS_FALLOFF, params.falloff);
        shader.SetFloat(SHADER_GRASS_MIN_KEEP, params.minKeep);
        shader.SetFloat(SHADER_GRASS_DENSITY_SCALE, params.densityScale);
        shader.SetInt(SHADER_GRASS_SEGMENTS, static_cast<int32_t>(params.GetTierSegments(0)));
        shader.SetInt(SHADER_GRASS_LOW_SEGMENTS, static_cast<int32_t>(params.GetTierSegments(1)));
        shader.SetInt(SHADER_GRASS_FAR_SEGMENTS, static_cast<int32_t>(params.GetTierSegments(2)));
        shader.SetInt(SHADER_GRASS_CARD_QUADS, static_cast<int32_t>(params.GetTierCardQuads(0)));
        shader.SetInt(SHADER_GRASS_LOW_CARD_QUADS, static_cast<int32_t>(params.GetTierCardQuads(1)));
        shader.SetInt(SHADER_GRASS_FAR_CARD_QUADS, static_cast<int32_t>(params.GetTierCardQuads(2)));
        shader.SetInt(SHADER_GRASS_CARD_CURVED, params.curvedCards ? 1 : 0);

        TerrainGrassBenders::Ptr pBenders;
        {
            std::lock_guard lock(m_mutex);
            pBenders = m_pBenders;
        }

        uint32_t bendersCount = 0;
        SR_MATH_NS::FVector4 bendersBounds;
        if (pBenders) {
            SR_MAYBE_UNUSED_VAR pBenders->PrepareFrame(GetPipeline(), bendersCount);
            bendersBounds = pBenders->GetBounds();
        }
        shader.SetInt(SHADER_GRASS_BENDERS_COUNT, static_cast<int32_t>(bendersCount));
        shader.SetVec4(SHADER_GRASS_BENDERS_BOUNDS, bendersBounds);
    }

    void TerrainGrassRenderer::UseSSBO() {
        Super::UseSSBO();

        TerrainGrassBenders::Ptr pBenders;
        {
            std::lock_guard lock(m_mutex);
            pBenders = m_pBenders;
        }

        uint32_t count = 0;
        const int32_t ssbo = pBenders ? pBenders->PrepareFrame(GetPipeline(), count) : SR_ID_INVALID;
        if (ssbo != SR_ID_INVALID) {
            GetPipeline()->GetCurrentShader()->BindSSBO(SHADER_GRASS_BENDERS_SSBO, static_cast<uint32_t>(ssbo));
        }
    }

    void TerrainGrassRenderer::SetBenders(const TerrainGrassBenders::Ptr& pBenders) {
        {
            std::lock_guard lock(m_mutex);
            if (m_pBenders == pBenders) {
                return;
            }
            m_pBenders = pBenders;
        }
        MarkMaterialDirty();
        MarkRenderDirty();
    }

    void TerrainGrassRenderer::SetSuppressed(bool suppressed) {
        if (m_isSuppressed == suppressed) {
            return;
        }

        m_isSuppressed = suppressed;

        /// Закешированные командные буферы записаны с прежним набором отрисовки
        MarkRenderDirty();
    }

    void TerrainGrassRenderer::SetRenderMode(TerrainGrassRenderMode mode) {
        if (m_renderMode == mode) {
            return;
        }

        m_renderMode = mode;

        MarkRenderDirty();
    }

    void TerrainGrassRenderer::SetUpDirection(const SR_MATH_NS::FVector3& up) {
        {
            std::lock_guard lock(m_mutex);
            if (m_up == up) {
                return;
            }
            m_up = up;
        }
        MarkUniformsDirty();
    }

    TerrainGrassBenders::TerrainGrassBenders() { }

    void TerrainGrassBenders::SetBenders(const SR_UTILS_NS::Vector<TerrainGrassBenderGPU>& benders) {
        std::lock_guard lock(m_mutex);

        const uint32_t count = static_cast<uint32_t>(std::min<size_t>(benders.size(), SR_TERRAIN_GRASS_MAX_BENDERS));
        if (count == 0 && m_count == 0) {
            return;
        }

        if (count > 0) {
            std::memcpy(m_data.data(), benders.data(), count * sizeof(TerrainGrassBenderGPU));

            SR_MATH_NS::FVector3 boundsMin(SR_FLOAT_MAX);
            SR_MATH_NS::FVector3 boundsMax(-SR_FLOAT_MAX);
            for (uint32_t i = 0; i < count; ++i) {
                const auto& bender = m_data[i];
                /// По вертикали точка влияет на травинку дальше своего радиуса (см. grassBendPush в шейдере)
                const SR_MATH_NS::FVector3 extent(bender.radius * 2.5f + 0.3f);
                const SR_MATH_NS::FVector3 min = bender.position - extent;
                const SR_MATH_NS::FVector3 max = bender.position + extent;
                boundsMin = SR_MATH_NS::FVector3(std::min(boundsMin.x, min.x), std::min(boundsMin.y, min.y), std::min(boundsMin.z, min.z));
                boundsMax = SR_MATH_NS::FVector3(std::max(boundsMax.x, max.x), std::max(boundsMax.y, max.y), std::max(boundsMax.z, max.z));
            }

            const SR_MATH_NS::FVector3 center = (boundsMin + boundsMax) * 0.5f;
            m_bounds = SR_MATH_NS::FVector4(center, (boundsMax - center).Length());
        }
        else {
            m_bounds = SR_MATH_NS::FVector4();
        }
        m_count = count;
        ++m_version;
    }

    int32_t TerrainGrassBenders::PrepareFrame(SR_GRAPH_NS::Pipeline* pPipeline, uint32_t& count) {
        std::lock_guard lock(m_mutex);

        count = m_count;

        if (!pPipeline) SR_UNLIKELY_ATTRIBUTE {
            return SR_ID_INVALID;
        }

        const uint32_t framesCount = SR_MATH_NS::Clamp<uint32_t>(pPipeline->GetSwapchainImagesCount(), 1, SR_MAX_FRAMES_IN_FLIGHT);
        const uint32_t frame = std::min<uint32_t>(pPipeline->GetCurrentImageIndex(), framesCount - 1);

        auto&& pSSBO = m_SSBOs[frame];
        if (!pSSBO) {
            pSSBO = SR_GRAPH_NS::SSBOInstance::Create<TerrainGrassBenderGPU>(SR_TERRAIN_GRASS_MAX_BENDERS, SR_GRAPH_NS::SSBOUsage::CPUToGPU, "grassBenders");
            if (!pSSBO) SR_UNLIKELY_ATTRIBUTE {
                return SR_ID_INVALID;
            }
            m_uploadedVersions[frame] = SR_UINT64_MAX;
        }

        if (m_uploadedVersions[frame] != m_version) {
            pSSBO->UpdateSSBO(m_data.data(), m_data.size() * sizeof(TerrainGrassBenderGPU));
            m_uploadedVersions[frame] = m_version;
        }

        return pSSBO->GetSSBO();
    }

    SR_MATH_NS::FVector4 TerrainGrassBenders::GetBounds() {
        std::lock_guard lock(m_mutex);
        return m_bounds;
    }

    void TerrainGrassBenders::FreeVideoMemory() {
        std::lock_guard lock(m_mutex);
        for (auto&& pSSBO : m_SSBOs) {
            pSSBO.reset();
        }
    }

    SR_UTILS_NS::VertexLayoutDescriptionsRef TerrainGrassRenderer::GetShaderVertexLayoutDescriptions() const noexcept {
        return SR_UTILS_NS::VertexLayoutDescriptionsRef(TerrainGrassInstanceLayout);
    }

    bool TerrainGrassRenderer::FreeRetired() {
        std::lock_guard lock(m_mutex);
        FreeRetiredVBOs(TryGetPipeline());
        return m_retiredVBOs.empty();
    }

    void TerrainGrassRenderer::FreeRetiredVBOs(SR_GRAPH_NS::Pipeline* pPipeline) {
        if (m_retiredVBOs.empty() || !pPipeline) {
            return;
        }

        const uint32_t framesCount = SR_MATH_NS::Clamp<uint32_t>(pPipeline->GetSwapchainImagesCount(), 1, SR_MAX_FRAMES_IN_FLIGHT);
        const uint32_t frame = std::min<uint32_t>(pPipeline->GetCurrentImageIndex(), framesCount - 1);

        for (auto pIt = m_retiredVBOs.begin(); pIt != m_retiredVBOs.end(); ) {
            pIt->rebuiltFrames.set(frame);

            bool isFree = true;
            for (uint32_t i = 0; i < framesCount; ++i) {
                if (!pIt->rebuiltFrames.test(i)) {
                    isFree = false;
                    break;
                }
            }

            if (isFree) {
                pPipeline->FreeVBO(&pIt->VBO);
                pIt = m_retiredVBOs.erase(pIt);
            }
            else {
                ++pIt;
            }
        }
    }

    void TerrainGrassRenderer::FreeVideoMemory() {
        SR_TRACY_ZONE;

        Super::FreeVideoMemory();

        {
            std::lock_guard lock(m_mutex);

            if (m_VBO != SR_ID_INVALID) {
                GetPipeline()->FreeVBO(&m_VBO);
            }

            for (auto&& retired : m_retiredVBOs) {
                GetPipeline()->FreeVBO(&retired.VBO);
            }
            m_retiredVBOs.clear();

            for (auto&& IBO : m_IBOs) {
                if (IBO != SR_ID_INVALID) {
                    GetPipeline()->FreeIBO(&IBO);
                }
            }

            for (auto&& IBO : m_cardIBOs) {
                if (IBO != SR_ID_INVALID) {
                    GetPipeline()->FreeIBO(&IBO);
                }
            }

            for (auto&& IBO : m_curvedCardIBOs) {
                if (IBO != SR_ID_INVALID) {
                    GetPipeline()->FreeIBO(&IBO);
                }
            }

            m_uploadedCount = 0;
            /// Если данные ещё не были залиты, они останутся в m_pendingInstances. Иначе их нужно сгенерировать заново.
            m_isDataDirty = !m_pendingInstances.empty();
        }

        auto&& uboManager = SR_GRAPH_NS::Memory::UBOManager::Instance();
        auto&& descriptorManager = SR_GRAPH_NS::DescriptorManager::Instance();

        if (m_virtualUBO != SR_ID_INVALID && !uboManager.FreeUBO(&m_virtualUBO)) {
            SR_ERROR("TerrainGrassRenderer::FreeVideoMemory() : failed to free virtual uniform buffer object!");
        }

        if (m_virtualDescriptor != SR_ID_INVALID && !descriptorManager.FreeDescriptorSet(&m_virtualDescriptor)) {
            SR_ERROR("TerrainGrassRenderer::FreeVideoMemory() : failed to free virtual descriptor set!");
        }
    }
}
