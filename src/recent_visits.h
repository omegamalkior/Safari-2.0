#pragma once
#include <cstddef>
#include <set>
#include <unordered_map>

namespace safari {

// Bounded lookup for the browser and each feed reader. Build the eviction
// order only when the first overflow occurs. The archive is never trimmed.
template<class Key, std::size_t Capacity = 100000>
class RecentVisits {
    static_assert(Capacity > 0);
    using Table = std::unordered_map<Key, long long>;
public:
    using value_type = typename Table::value_type;
    enum class Change { none, updated, inserted };

    RecentVisits() = default;
    RecentVisits(const RecentVisits&) = delete;
    RecentVisits& operator=(const RecentVisits&) = delete;

    bool contains(const Key& key) const { return entries.contains(key); }
    std::size_t size() const { return entries.size(); }
    auto begin() const { return entries.begin(); }
    auto end() const { return entries.end(); }
    void clear() {
        order.clear();
        entries.clear();
    }

    template<class Evict>
    Change record(const Key& key, long long stamp, Evict evict) {
        if (auto it = entries.find(key); it != entries.end()) {
            if (it->second >= stamp) return Change::none;
            const bool ranked = !order.empty();
            if (ranked) order.erase(&*it);
            it->second = stamp;
            if (ranked) order.insert(&*it);
            return Change::updated;
        }
        const bool full = entries.size() == Capacity;
        if (full) {
            if (order.empty())
                for (const auto& entry : entries) order.insert(&entry);
            const auto* oldest = *order.begin();
            if (stamp < oldest->second || (stamp == oldest->second && key > oldest->first))
                return Change::none;
            evict(oldest->first);
            order.erase(order.begin());
            entries.erase(entries.find(oldest->first));
        }
        auto it = entries.emplace(key, stamp).first;
        if (full) order.insert(&*it);
        return Change::inserted;
    }

    Change record(const Key& key, long long stamp) {
        return record(key, stamp, [](const Key&) {});
    }

private:
    struct OldestFirst {
        bool operator()(const value_type* a, const value_type* b) const {
            if (a->second != b->second) return a->second < b->second;
            // Mirror the sidebar feed's ascending URL tie-break.
            return a->first > b->first;
        }
    };

    // Rehashing preserves element addresses. Always unlink an entry from
    // order before changing its timestamp or removing it from entries.
    Table entries;
    std::set<const value_type*, OldestFirst> order;
};
}
