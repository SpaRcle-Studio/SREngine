//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterStore.h>

namespace SR_CORE_NS {
    static bool WaterStoreHasBytes(const SR_HTYPES_NS::Marshal& marshal, uint64_t bytes) {
        return marshal.GetPosition() <= marshal.Size() && marshal.Size() - marshal.GetPosition() >= bytes;
    }

    void WaterStore::Store(const SR_MATH_NS::IVector3& coord, const Mass& mass, const SR_UTILS_NS::Vector<WaterStoredLake>& lakes) {
        auto&& block = m_blocks[coord];
        Encode(mass, block.runs);
        block.lakes = lakes;
    }

    bool WaterStore::Take(const SR_MATH_NS::IVector3& coord, Mass& mass, SR_UTILS_NS::Vector<WaterStoredLake>& lakes) {
        auto&& pIt = m_blocks.find(coord);
        if (pIt == m_blocks.end()) {
            return false;
        }

        if (!Decode(pIt->second.runs, mass)) {
            SR_ERROR("WaterStore::Take() : block {} {} {} is corrupted!", coord.x, coord.y, coord.z);
            m_blocks.erase(pIt);
            return false;
        }

        lakes = pIt->second.lakes;
        m_blocks.erase(pIt);
        return true;
    }

    bool WaterStore::Contains(const SR_MATH_NS::IVector3& coord) const {
        return m_blocks.contains(coord);
    }

    void WaterStore::Clear() {
        m_blocks.clear();
    }

    uint64_t WaterStore::GetDataSize() const {
        uint64_t size = 0;
        for (auto&& [coord, block] : m_blocks) {
            size += block.runs.size() * sizeof(int32_t) + block.lakes.size() * sizeof(WaterStoredLake);
        }
        return size;
    }

    void WaterStore::Encode(const Mass& mass, SR_UTILS_NS::Vector<int32_t>& runs) {
        runs.clear();

        int32_t index = 0;
        while (index < WaterBlock::VOLUME) {
            const int32_t value = mass[index];
            int32_t count = 1;
            while (index + count < WaterBlock::VOLUME && mass[index + count] == value) {
                ++count;
            }

            runs.emplace_back(count);
            runs.emplace_back(value);
            index += count;
        }
    }

    bool WaterStore::Decode(const SR_UTILS_NS::Vector<int32_t>& runs, Mass& mass) {
        if (runs.size() % 2 != 0) {
            return false;
        }

        int32_t index = 0;
        for (uint64_t i = 0; i < runs.size(); i += 2) {
            const int32_t count = runs[i];
            if (count <= 0 || count > WaterBlock::VOLUME - index) {
                return false;
            }

            std::fill_n(mass.begin() + index, count, runs[i + 1]);
            index += count;
        }

        return index == WaterBlock::VOLUME;
    }

    void WaterStore::Save(SR_HTYPES_NS::Marshal& marshal) const {
        marshal.Write<uint32_t>(static_cast<uint32_t>(m_blocks.size()));

        for (auto&& [coord, block] : m_blocks) {
            marshal.Write<int32_t>(coord.x);
            marshal.Write<int32_t>(coord.y);
            marshal.Write<int32_t>(coord.z);

            marshal.Write<uint32_t>(static_cast<uint32_t>(block.runs.size()));
            for (auto&& value : block.runs) {
                marshal.Write<int32_t>(value);
            }

            marshal.Write<uint32_t>(static_cast<uint32_t>(block.lakes.size()));
            for (auto&& lake : block.lakes) {
                marshal.Write<uint32_t>(lake.id);
                marshal.Write<float_t>(lake.drop);
            }
        }
    }

    bool WaterStore::Load(SR_HTYPES_NS::Marshal& marshal) {
        if (!WaterStoreHasBytes(marshal, sizeof(uint32_t))) {
            return false;
        }

        const uint32_t count = marshal.Read<uint32_t>();

        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, Block> blocks;
        Mass mass = { };

        for (uint32_t i = 0; i < count; ++i) {
            if (!WaterStoreHasBytes(marshal, sizeof(int32_t) * 3 + sizeof(uint32_t))) {
                return false;
            }

            SR_MATH_NS::IVector3 coord;
            coord.x = marshal.Read<int32_t>();
            coord.y = marshal.Read<int32_t>();
            coord.z = marshal.Read<int32_t>();

            Block block;

            const uint32_t runsCount = marshal.Read<uint32_t>();
            if (runsCount > static_cast<uint32_t>(WaterBlock::VOLUME) * 2 || !WaterStoreHasBytes(marshal, static_cast<uint64_t>(runsCount) * sizeof(int32_t) + sizeof(uint32_t))) {
                return false;
            }

            block.runs.reserve(runsCount);
            for (uint32_t run = 0; run < runsCount; ++run) {
                block.runs.emplace_back(marshal.Read<int32_t>());
            }

            if (!Decode(block.runs, mass)) {
                return false;
            }

            const uint32_t lakesCount = marshal.Read<uint32_t>();
            if (lakesCount > static_cast<uint32_t>(WaterBlock::VOLUME) || !WaterStoreHasBytes(marshal, static_cast<uint64_t>(lakesCount) * (sizeof(uint32_t) + sizeof(float_t)))) {
                return false;
            }

            block.lakes.reserve(lakesCount);
            for (uint32_t lake = 0; lake < lakesCount; ++lake) {
                WaterStoredLake storedLake;
                storedLake.id = marshal.Read<uint32_t>();
                storedLake.drop = marshal.Read<float_t>();
                block.lakes.emplace_back(storedLake);
            }

            blocks[coord] = std::move(block);
        }

        m_blocks = std::move(blocks);
        return true;
    }
}
