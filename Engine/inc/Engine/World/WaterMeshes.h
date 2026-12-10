//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_MESHES_H
#define SR_ENGINE_WORLD_WATER_MESHES_H

#include <Engine/World/WaterBlock.h>
#include <Engine/World/WaterMeshBuilder.h>

#include <Utils/Common/Vertices.h>
#include <Utils/ECS/GameObject.h>

namespace SR_GTYPES_NS {
    class ProceduralMesh;
}

namespace SR_CORE_NS {
    /// Меши воды блоков симуляции ("Water Mesh" под пулом чанков, вершины от начала блока). Задания собираются в потоке
    /// сцены, строятся в рабочем потоке все по одному состоянию блоков и подменяются в одном кадре; шейдер ведёт вершины
    /// от положения в прошлом меше к новому по waterMeshBlend, пока не построены следующие.
    class WaterMeshes : public SR_UTILS_NS::NonCopyable {
    public:
        /// Время до следующего сбора заданий
        void AddTime(float_t dt);
        /// Убирает ненужные меши; раз в WATER_MESH_REBUILD_INTERVAL - задания на меши изменившихся блоков и их соседей
        /// в радиусе radius от блока наблюдателя. true - задания есть
        SR_NODISCARD bool Collect(Terrain& terrain, const SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks,
            const SR_UTILS_NS::Path& material, uint32_t radius, float_t dt);
        /// В рабочем потоке: читает блоки воды. Задания - заданиями parallel(count, job) в любом порядке и потоках
        void Build(const SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks,
            const SR_HTYPES_NS::Function<void(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job)>& parallel);
        void Apply(Terrain& terrain, const SR_UTILS_NS::Path& material, SR_UTILS_NS::StringAtom layer);
        /// Задания, не применённые после остановки рабочего потока
        void CancelJobs() { m_jobsCount = 0; }
        /// Доля пути вершин от прошлого меша к новому - шейдеру
        void UpdateBlend(float_t dt);
        /// Места удара струй применённых мешей, в координатах террейна
        void ForEachSplash(const SR_HTYPES_NS::Function<void(WaterMeshSplash& splash)>& callback);
        /// Отладка: углы меша блока - число, наименьший и наибольший уровень, версия блока, по которой он построен
        SR_NODISCARD SR_UTILS_NS::String GetInfo(const SR_MATH_NS::IVector3& coord) const;
        void Destroy();

    private:
        SR_NODISCARD static bool IsNeeded(const WaterBlock* pBlock, const SR_MATH_NS::IVector3& center, uint32_t radius);
        struct Job;
        static void BuildJob(Job& job, const SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks);

    private:
        struct Entry {
            SR_UTILS_NS::GameObject::Ptr object;
            SR_HTYPES_NS::Ref<SR_GTYPES_NS::ProceduralMesh> mesh;
            /// WaterBlock::version, по которой построен меш
            uint64_t version = 0;
            /// углы поверхности меша: по ним следующий меш находит прежние положения вершин
            SR_UTILS_NS::Vector<WaterMeshCorner> corners;
            SR_UTILS_NS::Vector<WaterMeshSplash> splashes;
            /// вершины меша идут от прошлого положения: на следующей постройке ему нужны прошлые, равные новым
            bool isMoving = false;
        };

        struct Job {
            SR_MATH_NS::IVector3 coord;
            WaterMeshBuilder::Settings settings;
            uint64_t version = 0;
            /// углы прошлого меша блока
            SR_UTILS_NS::Vector<WaterMeshCorner> previous;
            SR_UTILS_NS::Vector<WaterMeshCorner> corners;
            SR_UTILS_NS::Vector<WaterMeshSplash> splashes;
            SR_UTILS_NS::VertexDataBuffer vertices;
            SR_UTILS_NS::Vector<uint32_t> indices;
            bool isMoving = false;
            /// своя постройка на задание: задания идут в разных потоках
            WaterMeshBuilder builder;
        };

        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, Entry> m_entries;
        /// Задания рабочему потоку: первые m_jobsCount, остальные хранят память для следующих
        SR_UTILS_NS::Vector<Job> m_jobs;
        uint32_t m_jobsCount = 0;
        SR_HTYPES_NS::FlatHashSet<SR_MATH_NS::IVector3> m_rebuild;
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_changed;
        /// Время с прошлого сбора заданий и с подмены мешей
        float_t m_jobTime = 0.f;
        float_t m_blendTime = 1e6f;

    };
}

#endif //SR_ENGINE_WORLD_WATER_MESHES_H
