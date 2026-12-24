//
// Created by Monika on 28.07.2022.
//

#include <Physics/PhysicsScene.h>
#include <Physics/PhysicsWorld.h>
#include <Physics/LibraryImpl.h>
#include <Physics/CharacterController.h>

#include <Utils/Math/Mathematics.h>
#include <Utils/World/Scene.h>
#include <Utils/Types/Time.h>

namespace SR_PHYSICS_NS {
    PhysicsScene::PhysicsScene(const ScenePtr& scene)
        : m_scene(scene)
    {
        SR_TRACY_ZONE;
        m_rigidbodyToRemove.reserve(128);
        m_rigidbodyToRegister.reserve(128);
        m_characterControllersToRemove.reserve(32);
        m_characterControllersToRegister.reserve(32);
    }

    PhysicsScene::~PhysicsScene() {
        SR_TRACY_ZONE;

        if (!IsSceneEmpty()) {
            SR_LOG("PhysicsScene::~PhysicsScene() : physics scene is not empty! Flushing the scene before destruction...");
            while (!IsSceneEmpty()) {
                Flush();
            }
        }

        SR_SAFE_DELETE_PTR(m_2DWorld);
        SR_SAFE_DELETE_PTR(m_3DWorld);

        m_library2D = nullptr;
        m_library3D = nullptr;
    }

    bool PhysicsScene::Init() {
        SR_TRACY_ZONE;

        SR_INFO("PhysicsScene::Init() : initializing the physics scene...");

        if (!(m_library2D = SR_PHYSICS_NS::PhysicsLibrary::Instance().GetActiveLibrary(Space::Space2D))) {
            SR_ERROR("PhysicsScene::Init() : failed to get physics 2D library!");
            return false;
        }

        if (!(m_library3D = SR_PHYSICS_NS::PhysicsLibrary::Instance().GetActiveLibrary(Space::Space3D))) {
            SR_ERROR("PhysicsScene::Init() : failed to get physics 3D library!");
            return false;
        }

        if (!(m_2DWorld = m_library2D->CreatePhysicsWorld(Space::Space2D))) {
            SR_ERROR("PhysicsScene::Init() : failed to create 2d world!");
            return false;
        }

        if (!(m_3DWorld = m_library3D->CreatePhysicsWorld(Space::Space3D))) {
            SR_ERROR("PhysicsScene::Init() : failed to create 3d world!");
            return false;
        }

        if (!CreateDynamicWorld()) {
            SR_ERROR("PhysicsScene::Init() : failed to create dynamic world!");
            return false;
        }

        SR_LOG("PhysicsScene::Init() : physics scene initialized successfully!");

        m_2DWorld->StepSimulation(1.f / 60.f);
        m_3DWorld->StepSimulation(1.f / 60.f);

        return true;
    }

    bool PhysicsScene::IsDebugEnabled() const noexcept {
        return m_debugEnabled && !m_isGameMode;
    }

    void PhysicsScene::AddStaticChange(const SR_MATH_NS::AABB& bounds) {
        ++m_staticRevision;

        if (m_staticChanges.size() >= SR_PHYSICS_STATIC_CHANGES_HISTORY) {
            m_staticChanges.erase(m_staticChanges.begin());
        }

        StaticChange& change = m_staticChanges.emplace_back();
        change.revision = m_staticRevision;
        change.bounds = bounds;
    }

    bool PhysicsScene::ForEachStaticChangeSince(uint64_t revision, const SR_HTYPES_NS::Function<void(const SR_MATH_NS::AABB&)>& callback) const {
        if (revision >= m_staticRevision) {
            return true;
        }

        const bool isComplete = !m_staticChanges.empty() && m_staticChanges.front().revision <= revision + 1;

        for (auto&& change : m_staticChanges) {
            if (change.revision > revision) {
                callback(change.bounds);
            }
        }

        return isComplete;
    }

    bool PhysicsScene::Flush() {
        SR_TRACY_ZONE;

        const bool needFlush = !m_rigidbodyToRemove.empty() || !m_characterControllersToRemove.empty();

        for (auto&& pController : m_characterControllersToRegister) {
            if (m_3DWorld) {
                m_3DWorld->AddCharacterController(pController);
            }
        }

        for (auto&& pController : m_characterControllersToRemove) {
            if (m_3DWorld) {
                m_3DWorld->RemoveCharacterController(pController);
            }
            if (!pController->HasParent()) {
                pController.AutoFree();
            }
        }

        for (auto&& pRigidbody : m_rigidbodyToRegister) {
            auto&& type = pRigidbody->GetMeasurement();

            if (type == SR_UTILS_NS::Measurement::Space2D) {
                if (m_2DWorld) {
                    m_2DWorld->AddRigidbody(pRigidbody);
                }
            }
            else if (type == SR_UTILS_NS::Measurement::Space3D) {
                if (m_3DWorld) {
                    m_3DWorld->AddRigidbody(pRigidbody);
                }
            }
            else {
                SRHalt("Unknown measurement of rigidbody!");
            }
        }

        for (auto&& pRigidbody : m_rigidbodyToRemove) {
            if (!pRigidbody) {
                SRHalt("pRigidbody is nullptr!");
                continue;
            }
            auto&& type = pRigidbody->GetMeasurement();

            if (type == SR_UTILS_NS::Measurement::Space2D) {
                if (m_2DWorld) {
                    m_2DWorld->RemoveRigidbody(pRigidbody);
                }
            }
            else if (type == SR_UTILS_NS::Measurement::Space3D) {
                if (m_3DWorld) {
                    m_3DWorld->RemoveRigidbody(pRigidbody);
                }
            }
            else {
                SRHalt("Unknown measurement of rigidbody!");
            }

            if (!pRigidbody->HasParent()) {
                pRigidbody.AutoFree();
            }
        }

        m_rigidbodyToRemove.clear();
        m_rigidbodyToRegister.clear();
        m_characterControllersToRemove.clear();
        m_characterControllersToRegister.clear();

        return needFlush;
    }

    bool PhysicsScene::CreateDynamicWorld() {
        SR_LOG("PhysicsScene::Initialize() : creating dynamic world...");

        if (m_2DWorld) {
            if (!m_2DWorld->Initialize()) {
                SR_ERROR("PhysicsScene::Initialize() : failed to create dynamic world for 2d world!");
                return false;
            }
        }

        if (m_3DWorld) {
            if (!m_3DWorld->Initialize()) {
                SR_ERROR("PhysicsScene::Initialize() : failed to create dynamic world for 3d world!");
                return false;
            }
        }

        return true;
    }

    void PhysicsScene::FixedUpdate() {
        SR_TRACY_ZONE;

        Update(SR_HTYPES_NS::Time::Instance().FixedDeltaTime());
    }

    void PhysicsScene::Interpolate(const float_t alpha) {
        SR_TRACY_ZONE;

        if (m_2DWorld) {
            m_2DWorld->Interpolate(alpha);
        }

        if (m_3DWorld) {
            m_3DWorld->Interpolate(alpha);
        }
    }

    void PhysicsScene::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        SR_TRACY_ZONE;

        /// Тела в очереди на добавление создадутся по уже сдвинутым трансформам
        if (m_2DWorld) {
            m_2DWorld->ShiftOrigin(delta);
        }

        if (m_3DWorld) {
            m_3DWorld->ShiftOrigin(delta);
        }
    }

    void PhysicsScene::Update(float_t dt) {
        SR_TRACY_ZONE;

        if (Flush()) {
            if (m_2DWorld) {
                m_2DWorld->Flush();
            }

            if (m_3DWorld) {
                m_3DWorld->Flush();
            }
        }

        if (m_needClearForces) {
            if (m_2DWorld) {
                m_2DWorld->ClearForces();
            }
            if (m_3DWorld) {
                m_3DWorld->ClearForces();
            }
            m_needClearForces = false;
        }

        if (m_2DWorld) {
            m_2DWorld->StepSimulation(dt);
        }

        if (m_3DWorld) {
            m_3DWorld->StepSimulation(dt);
        }

        if (m_2DWorld) {
            m_2DWorld->Synchronize();
        }

        if (m_3DWorld) {
            m_3DWorld->Synchronize();
        }
    }

    void PhysicsScene::Register(PhysicsScene::RigidbodyPtr pRigidbody) {
        SR_TRACY_ZONE;
        /// Flush сначала добавляет, потом удаляет. Если тело выключили и снова включили в одном кадре,
        /// без этого оно останется вне сцены. Уничтожаемые тела (без родителя) должны дойти до удаления.
        if (pRigidbody->HasParent()) {
            m_rigidbodyToRemove.erase_if([&pRigidbody](auto&& pQueued) {
                return pQueued == pRigidbody;
            });
        }
        if (m_rigidbodyToRegister.find(pRigidbody) == m_rigidbodyToRegister.end()) {
            m_rigidbodyToRegister.emplace_back(pRigidbody);
        }
    }

    void PhysicsScene::Register(PhysicsScene::CharacterControllerPtr pController) {
        SR_TRACY_ZONE;
        m_characterControllersToRegister.emplace_back(pController);
    }

    void PhysicsScene::Remove(PhysicsScene::RigidbodyPtr pRigidbody) {
        SR_TRACY_ZONE;
        /// Удаление может прийти дважды до Flush (OnDisable, затем OnDestroy). Дубль нельзя: Flush освобождает
        /// уничтоженное тело (AutoFree) на первой записи, и вторая становится nullptr.
        /// В редакторе физика на паузе и Flush не зовётся, поэтому выключение и уничтожение копятся (чанки террейна)
        if (m_rigidbodyToRemove.find(pRigidbody) == m_rigidbodyToRemove.end()) {
            m_rigidbodyToRemove.emplace_back(pRigidbody);
        }
    }

    void PhysicsScene::Remove(PhysicsScene::CharacterControllerPtr pController) {
        SR_TRACY_ZONE;
        if (m_characterControllersToRemove.find(pController) == m_characterControllersToRemove.end()) {
            m_characterControllersToRemove.emplace_back(pController);
        }
    }

    void PhysicsScene::ClearForces() {
        m_needClearForces = true;
    }

    bool PhysicsScene::IsSceneEmpty() const noexcept {
        return m_rigidbodyToRegister.empty() && m_rigidbodyToRemove.empty() && m_characterControllersToRegister.empty() && m_characterControllersToRemove.empty();
    }
}