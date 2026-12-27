#include "order_book.hpp"
#include <iterator>

namespace lob {

// Stubs: parameter names are left out on purpose so the compiler
// doesn't warn about unused parameters (we have -Wextra on).
std::vector<Event> OrderBook::limit(OrderId id, Side side, Price price, Quantity qty) {
    std::vector<Event> events;

    // Validation (spec section 2)
    if (qty <= 0) {
        events.push_back(Rejected{id, RejectReason::InvalidQty});
        return events;
    }
    if (price <= 0) {
        events.push_back(Rejected{id, RejectReason::InvalidPrice});
        return events;
    }
    if (lookup_.count(id) > 0) {
        events.push_back(Rejected{id, RejectReason::DuplicateId});
        return events;
    }

    Order order{id, side, price, qty, next_seq_++};
    events.push_back(Accepted{id, side, price, qty});

    // Matching comes in the next step. For now, just rest the order.
    rest(order);
    return events;
}

void OrderBook::rest(const Order& order) {
    OrderList& queue = (order.side == Side::Buy) ? bids_[order.price]
                                                 : asks_[order.price];
    queue.push_back(order);
    lookup_[order.id] = Location{order.side, order.price, std::prev(queue.end())};
}

std::vector<Event> OrderBook::market(OrderId, Side, Quantity) { return {}; }
std::vector<Event> OrderBook::cancel(OrderId) { return {}; }
std::vector<Event> OrderBook::modify(OrderId, Price, Quantity) { return {}; }

std::optional<Price> OrderBook::best_bid() const {
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<Price> OrderBook::best_ask() const {
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

std::size_t OrderBook::order_count() const { return lookup_.size(); }

}  // namespace lob