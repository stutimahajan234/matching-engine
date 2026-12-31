#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "id_table.hpp"
#include "types.hpp"

namespace lob {

class OrderBook {
public:
    // Fast API: events are appended to `out`. The caller can clear() and reuse
    // the same vector, so no memory is allocated per call.
    void limit(OrderId id, Side side, Price price, Quantity qty, std::vector<Event>& out);
    void market(OrderId id, Side side, Quantity qty, std::vector<Event>& out);
    void cancel(OrderId id, std::vector<Event>& out);
    void modify(OrderId id, Price new_price, Quantity new_qty, std::vector<Event>& out);

    // Convenience API: returns a new vector each call (used by tests and the demo)
    std::vector<Event> limit(OrderId id, Side side, Price price, Quantity qty);
    std::vector<Event> market(OrderId id, Side side, Quantity qty);
    std::vector<Event> cancel(OrderId id);
    std::vector<Event> modify(OrderId id, Price new_price, Quantity new_qty);

    // Read-only helpers for tests
    std::optional<Price> best_bid() const;
    std::optional<Price> best_ask() const;
    std::size_t order_count() const;
    bool check_invariants() const;               // true if every book rule holds (used by tests)
    void reserve(std::size_t expected_orders);   // pre-size the internal tables (avoids resize pauses)
    void clear();

private:
    static constexpr std::uint32_t kNil = 0xFFFFFFFFu;   // "no node" marker

    struct Node {                     // one resting order, stored in the slab
        Order order;
        std::uint32_t prev;           // neighbours in the same price level (slab indices)
        std::uint32_t next;
    };

    struct Level {                    // all resting orders at one price, oldest first
        std::uint32_t head = kNil;
        std::uint32_t tail = kNil;
    };

    std::vector<Node> nodes_;         // the slab: every resting order lives here
    std::uint32_t free_head_ = kNil;  // first unused slot (unused slots are chained via `next`)
    std::map<Price, Level, std::greater<Price>> bids_;   // best (highest) first
    std::map<Price, Level> asks_;                        // best (lowest) first
    IdTable lookup_;                  // order id -> slab index (flat hash table)
    SeqNum next_seq_ = 1;

    std::uint32_t alloc_node(const Order& order);
    void free_node(std::uint32_t idx);
    void append(Level& level, std::uint32_t idx);   // add to the back of a price level
    void unlink(Level& level, std::uint32_t idx);   // remove from a price level
    void rest(const Order& order);                  // put an order into the book

    template <typename BookSide>
    void match(BookSide& opposite, Order& incoming, bool is_market, std::vector<Event>& events);

    template <typename BookSide>
    void remove_resting(BookSide& side, std::uint32_t idx);   // used by cancel and modify
};

}  // namespace lob