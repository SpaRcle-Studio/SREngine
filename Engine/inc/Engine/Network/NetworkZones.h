//
// Created by Monika on 03.12.2026.
//

#ifndef SR_ENGINE_CORE_NETWORK_ZONES_H
#define SR_ENGINE_CORE_NETWORK_ZONES_H

#include <Engine/stdInclude.h>

#include <Utils/Common/NonCopyable.h>
#include <Utils/Math/Vector3.h>
#include <Utils/Math/Vector4.h>
#include <Utils/Types/Function.h>

namespace SR_WORLD_NS {
    class Scene;
}

namespace SR_CORE_NS {
    class NetworkObject;
    struct NetworkPose;

    struct NetworkZoneSettings {
        /// Метры
        double_t cellSize = 32.0;
        uint32_t ownershipRadius = 1;
        uint32_t interestRadius = 4;
    };

    /// Сетка клеток в системе отсчета состояний (NetworkPose) и наблюдатели в ней - персонажи игроков
    /// (NetworkObject::IsObserver). Сервер по ней выбирает, кто симулирует объекты сцены и кому пересылать состояния
    /// объектов, клиент рисует ее для отладки
    class NetworkZones : public SR_UTILS_NS::NonCopyable {
    public:
        /// Сервер. Владелец объектов сцены в клетке - игрок, наблюдатель которого не дальше ownershipRadius клеток:
        /// прежний владелец остается, пока он рядом (из нескольких - последний получивший объект), без игроков рядом -
        /// никто. Получатели объекта - игроки, наблюдатель которых не дальше interestRadius клеток (уже получающий
        /// перестает им быть на клетку дальше, чтобы объект на границе не появлялся и не пропадал каждое обновление),
        /// и игроки без наблюдателя. onNewReceiver/onLostReceiver - игрок, кроме владельца, стал или перестал быть
        /// получателем (в том числе отключился)
        void Update(float_t dt, SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, const SR_UTILS_NS::Vector<uint32_t>& players,
            const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t owner)>& changeOwner,
            const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t player)>& onNewReceiver,
            const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t player)>& onLostReceiver);

        /// Сервер: объекты сцены в клетке объекта переходят к игроку, который его толкает, - дальше он симулирует их
        /// сам, без задержки на пересылку толчков. Объект, у которого владелец сменился раньше time, не забирается:
        /// два игрока, толкающие одно и то же, не перебрасывают владение каждый толчок
        bool TakeOver(SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, NetworkObject* pObject, uint32_t player, double_t time,
            const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t owner)>& changeOwner) const;

        /// Клиент: клетки с объектами сцены цветом владельца и зона интереса своего наблюдателя
        void Draw(float_t dt, SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, uint32_t localPlayer);

        void Clear();

    private:
        struct Cell {
            SR_UTILS_NS::StringAtom frame;
            int64_t x = 0;
            int64_t y = 0;
            int64_t z = 0;

            SR_NODISCARD bool operator==(const Cell& other) const noexcept {
                return frame == other.frame && x == other.x && y == other.y && z == other.z;
            }

            SR_NODISCARD bool operator<(const Cell& other) const noexcept {
                if (!(frame == other.frame)) {
                    return frame < other.frame;
                }
                if (x != other.x) {
                    return x < other.x;
                }
                if (y != other.y) {
                    return y < other.y;
                }
                return z < other.z;
            }
        };

        struct CellObject {
            Cell cell;
            NetworkObject* pObject = nullptr;
        };

        struct Observer {
            Cell cell;
            SR_MATH_NS::Vector3<double_t> position;
            uint32_t player = 0;
        };

    private:
        /// Объекты сцены, отсортированные по клетке, и наблюдатели игроков players
        void Collect(SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, const SR_UTILS_NS::Vector<uint32_t>& players);
        void AssignOwner(SR_UTILS_NS::SizeType begin, SR_UTILS_NS::SizeType end, const NetworkZoneSettings& settings,
            const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t owner)>& changeOwner) const;
        void UpdateReceivers(SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, const SR_UTILS_NS::Vector<uint32_t>& players,
            const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t player)>& onNewReceiver,
            const SR_HTYPES_NS::Function<void(NetworkObject* pObject, uint32_t player)>& onLostReceiver);
        SR_NODISCARD bool IsReceiver(uint32_t player, const Cell& cell, const NetworkZoneSettings& settings, bool isReceiving) const;
        void DrawBox(SR_WORLD_NS::Scene* pScene, const NetworkZoneSettings& settings, SR_UTILS_NS::SizeType index, const Cell& cell,
            float_t halfSize, const SR_MATH_NS::FColor& color);

        SR_NODISCARD static bool IsNear(const Observer& observer, const Cell& cell, uint32_t radius);
        SR_NODISCARD static Cell GetCell(const NetworkPose& pose, const NetworkZoneSettings& settings);
        SR_NODISCARD static SR_MATH_NS::Vector3<double_t> GetCellCenter(const Cell& cell, const NetworkZoneSettings& settings);

    private:
        float_t m_updateTimer = 0.f;
        float_t m_drawTimer = 0.f;

        SR_UTILS_NS::Vector<CellObject> m_objects;
        SR_UTILS_NS::Vector<Observer> m_observers;
        SR_UTILS_NS::Vector<uint32_t> m_receivers;
        SR_UTILS_NS::Vector<uint32_t> m_drawPlayers;
        /// Фигуры обновляются по ID, а не создаются заново каждую перерисовку
        SR_UTILS_NS::Vector<uint64_t> m_debugIds;

    };
}

#endif //SR_ENGINE_CORE_NETWORK_ZONES_H
