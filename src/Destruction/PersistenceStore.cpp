#include "Destruction/PersistenceStore.h"

namespace Fluggegecheimen
{
    namespace
    {
        inline constexpr std::uint32_t kUniqueId = 'SKFR';
        inline constexpr std::uint32_t kRecordDestroyed = 'DBRK';
        inline constexpr std::uint32_t kFormatVersion = 1;
    }

    PersistenceStore& PersistenceStore::GetSingleton()
    {
        static PersistenceStore instance;
        return instance;
    }

    void PersistenceStore::RegisterSerializationCallbacks()
    {
        if (const auto* ser = SKSE::GetSerializationInterface()) {
            ser->SetUniqueID(kUniqueId);
            ser->SetSaveCallback(&PersistenceStore::OnSave);
            ser->SetLoadCallback(&PersistenceStore::OnLoad);
            ser->SetRevertCallback(&PersistenceStore::OnRevert);
            spdlog::info("PersistenceStore: registered SKSE serialization callbacks ('SKFR').");
        } else {
            spdlog::warn("PersistenceStore: SKSE serialization interface unavailable.");
        }
    }

    void PersistenceStore::MarkDestroyed(const BrokenObjectRecord& record)
    {
        if (record.refFormID == 0) {
            return;
        }
        std::scoped_lock lock(mutex_);
        records_[record.refFormID] = record;
    }

    bool PersistenceStore::IsDestroyed(RE::FormID refFormID) const
    {
        std::scoped_lock lock(mutex_);
        return records_.find(refFormID) != records_.end();
    }

    std::vector<BrokenObjectRecord> PersistenceStore::GetAllRecords() const
    {
        std::scoped_lock lock(mutex_);
        std::vector<BrokenObjectRecord> out;
        out.reserve(records_.size());
        for (const auto& [id, rec] : records_) {
            out.push_back(rec);
        }
        return out;
    }

    std::size_t PersistenceStore::Count() const
    {
        std::scoped_lock lock(mutex_);
        return records_.size();
    }

    std::vector<RE::FormID> PersistenceStore::CollectExpiredRespawns(float currentDays, float respawnDays)
    {
        std::vector<RE::FormID> expired;
        if (respawnDays <= 0.0f) {
            return expired;
        }
        std::scoped_lock lock(mutex_);
        for (auto it = records_.begin(); it != records_.end();) {
            if ((currentDays - it->second.brokenGameDay) >= respawnDays) {
                expired.push_back(it->first);
                it = records_.erase(it);
            } else {
                ++it;
            }
        }
        return expired;
    }

    void PersistenceStore::Clear()
    {
        std::scoped_lock lock(mutex_);
        records_.clear();
    }

    void PersistenceStore::RemoveRecord(RE::FormID refFormID)
    {
        std::scoped_lock lock(mutex_);
        records_.erase(refFormID);
    }

    void PersistenceStore::OnSave(SKSE::SerializationInterface* a_intfc)
    {
        if (!a_intfc) {
            return;
        }
        const auto snapshot = GetSingleton().GetAllRecords();
        if (!a_intfc->OpenRecord(kRecordDestroyed, kFormatVersion)) {
            spdlog::error("PersistenceStore: failed to open save record.");
            return;
        }
        const std::uint32_t count = static_cast<std::uint32_t>(snapshot.size());
        a_intfc->WriteRecordData(&count, sizeof(count));
        for (const auto& rec : snapshot) {
            a_intfc->WriteRecordData(&rec.refFormID, sizeof(rec.refFormID));
            const auto kindRaw = static_cast<std::uint8_t>(rec.kind);
            a_intfc->WriteRecordData(&kindRaw, sizeof(kindRaw));
            a_intfc->WriteRecordData(&rec.brokenGameDay, sizeof(rec.brokenGameDay));
            const std::uint8_t stumpFlag = rec.hasStump ? 1 : 0;
            a_intfc->WriteRecordData(&stumpFlag, sizeof(stumpFlag));
            a_intfc->WriteRecordData(&rec.stumpCutZ, sizeof(rec.stumpCutZ));
            a_intfc->WriteRecordData(&rec.seed, sizeof(rec.seed));
        }
        spdlog::debug("PersistenceStore: saved {} broken object records.", count);
    }

    void PersistenceStore::OnLoad(SKSE::SerializationInterface* a_intfc)
    {
        if (!a_intfc) {
            return;
        }
        auto& store = GetSingleton();
        store.Clear();

        std::uint32_t type = 0;
        std::uint32_t version = 0;
        std::uint32_t length = 0;
        while (a_intfc->GetNextRecordInfo(type, version, length)) {
            if (type != kRecordDestroyed || version != kFormatVersion) {
                continue;
            }
            std::uint32_t count = 0;
            if (!a_intfc->ReadRecordData(&count, sizeof(count))) {
                break;
            }
            for (std::uint32_t i = 0; i < count; ++i) {
                RE::FormID oldId = 0;
                std::uint8_t kindRaw = 0;
                float brokenDay = 0.0f;
                std::uint8_t stumpFlag = 0;
                float stumpZ = 0.0f;
                std::uint64_t seed = 0;

                if (!a_intfc->ReadRecordData(&oldId, sizeof(oldId)) ||
                    !a_intfc->ReadRecordData(&kindRaw, sizeof(kindRaw)) ||
                    !a_intfc->ReadRecordData(&brokenDay, sizeof(brokenDay)) ||
                    !a_intfc->ReadRecordData(&stumpFlag, sizeof(stumpFlag)) ||
                    !a_intfc->ReadRecordData(&stumpZ, sizeof(stumpZ)) ||
                    !a_intfc->ReadRecordData(&seed, sizeof(seed))) {
                    break;
                }

                RE::FormID newId = 0;
                if (a_intfc->ResolveFormID(oldId, newId) && newId != 0) {
                    BrokenObjectRecord rec{};
                    rec.refFormID = newId;
                    rec.kind = static_cast<Geom::DestructibleKind>(kindRaw);
                    rec.brokenGameDay = brokenDay;
                    rec.hasStump = (stumpFlag != 0);
                    rec.stumpCutZ = stumpZ;
                    rec.seed = seed;
                    store.MarkDestroyed(rec);
                }
            }
        }
        spdlog::info("PersistenceStore: loaded {} persistent broken records.", store.Count());
    }

    void PersistenceStore::OnRevert(SKSE::SerializationInterface*)
    {
        GetSingleton().Clear();
    }
}
