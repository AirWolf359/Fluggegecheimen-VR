#pragma once

#include "Geometry/FracturePlanner.h"

#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Fluggegecheimen
{
    struct BrokenObjectRecord
    {
        RE::FormID             refFormID{ 0 };
        Geom::DestructibleKind kind{ Geom::DestructibleKind::GenericProp };
        float                  brokenGameDay{ 0.0f };
        bool                   hasStump{ false };
        float                  stumpCutZ{ 0.0f };
        std::uint64_t          seed{ 0 };
    };

    class PersistenceStore
    {
    public:
        static PersistenceStore& GetSingleton();

        void RegisterSerializationCallbacks();

        void MarkDestroyed(const BrokenObjectRecord& record);
        [[nodiscard]] bool IsDestroyed(RE::FormID refFormID) const;
        [[nodiscard]] std::vector<BrokenObjectRecord> GetAllRecords() const;
        [[nodiscard]] std::size_t Count() const;

        // Returns records whose respawn timer expired relative to currentDays
        std::vector<RE::FormID> CollectExpiredRespawns(float currentDays, float respawnDays);

        void Clear();
        void RemoveRecord(RE::FormID refFormID);

    private:
        PersistenceStore() = default;

        static void OnSave(SKSE::SerializationInterface* a_intfc);
        static void OnLoad(SKSE::SerializationInterface* a_intfc);
        static void OnRevert(SKSE::SerializationInterface* a_intfc);

        mutable std::mutex mutex_;
        std::unordered_map<RE::FormID, BrokenObjectRecord> records_;
    };
}
