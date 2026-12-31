#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>
#include <algorithm>

#include "types.hpp"

namespace lob {

// Flat hash table: order id -> slab index.
// One contiguous array, open addressing with linear probing, kept at most half full.
// No memory is allocated per entry.
class IdTable {
public:
    static constexpr std::uint32_t kEmpty = 0xFFFFFFFFu;   // marks an empty slot / "not found"

    IdTable() { init(16); }

    std::size_t size() const { return size_; }
    bool contains(OrderId id) const { return find(id) != kEmpty; }

    // Returns the stored value, or kEmpty if the id is not present.
    std::uint32_t find(OrderId id) const {
        std::size_t i = home(id);
        while (slots_[i].value != kEmpty) {
            if (slots_[i].key == id) return slots_[i].value;
            i = (i + 1) & mask_;
        }
        return kEmpty;
    }

    // The id must not be present yet.
    void insert(OrderId id, std::uint32_t value) {
        if ((size_ + 1) * 2 > slots_.size()) grow(slots_.size() * 2);
        insert_raw(id, value);
    }

    // Removes the id if present. Later entries in the probe chain shift back
    // to fill the hole, so lookups never need "deleted" markers.
    void erase(OrderId id) {
        std::size_t i = home(id);
        while (slots_[i].value != kEmpty && slots_[i].key != id) i = (i + 1) & mask_;
        if (slots_[i].value == kEmpty) return;             // not present

        std::size_t j = i;
        for (;;) {
            j = (j + 1) & mask_;
            if (slots_[j].value == kEmpty) break;
            const std::size_t k = home(slots_[j].key);     // where this entry would like to live
            const bool stays = (i <= j) ? (i < k && k <= j) : (i < k || k <= j);
            if (stays) continue;                           // moving it would break its probe chain
            slots_[i] = slots_[j];
            i = j;
        }
        slots_[i].value = kEmpty;
        --size_;
    }
    // Remove every entry but keep the allocated array.
    void clear() {
        std::fill(slots_.begin(), slots_.end(), Slot{0, kEmpty});
        size_ = 0;
    }
    // Make room for n entries up front, so the table never has to grow mid-run.
    void reserve(std::size_t n) {
        std::size_t cap = slots_.size();
        while (cap < n * 2) cap *= 2;
        if (cap != slots_.size()) grow(cap);
    }

private:
    struct Slot {
        OrderId key;
        std::uint32_t value;      // kEmpty means this slot is unused
    };

    static constexpr std::uint64_t kMul = 0x9E3779B97F4A7C15ull;   // Fibonacci hashing constant

    std::vector<Slot> slots_;
    std::size_t mask_ = 0;
    unsigned shift_ = 0;
    std::size_t size_ = 0;

    std::size_t home(OrderId id) const {
        return static_cast<std::size_t>((id * kMul) >> shift_);
    }

    void init(std::size_t cap) {                           // cap must be a power of two, >= 16
        slots_.assign(cap, Slot{0, kEmpty});
        mask_ = cap - 1;
        unsigned bits = 0;
        while ((std::size_t{1} << bits) < cap) ++bits;
        shift_ = 64 - bits;
        size_ = 0;
    }

    void insert_raw(OrderId id, std::uint32_t value) {
        std::size_t i = home(id);
        while (slots_[i].value != kEmpty) i = (i + 1) & mask_;
        slots_[i] = Slot{id, value};
        ++size_;
    }

    void grow(std::size_t new_cap) {
        std::vector<Slot> old = std::move(slots_);
        init(new_cap);
        for (const Slot& s : old)
            if (s.value != kEmpty) insert_raw(s.key, s.value);
    }
};

}  // namespace lob