#pragma once
#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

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
    void reserve(std::size_t expected_orders);   // pre-size the id lookup (avoids resize pauses)

private:
    using OrderList = std::list<Order>;  // FIFO queue at one price

    struct Location {                    // where an order lives, for fast cancel
        Side side;
        Price price;
        OrderList::iterator it;
    };

    std::map<Price, OrderList, std::greater<Price>> bids_;  // best (highest) first
    std::map<Price, OrderList> asks_;                       // best (lowest) first
    std::unordered_map<OrderId, Location> lookup_;
    SeqNum next_seq_ = 1;

    void rest(const Order& order);   // put an order into the book and the lookup table
};

}  // namespace lob