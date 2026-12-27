#include "order_book.hpp"

namespace lob {

// Stubs: parameter names are left out on purpose so the compiler
// doesn't warn about unused parameters (we have -Wextra on).
std::vector<Event> OrderBook::limit(OrderId, Side, Price, Quantity) { return {}; }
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