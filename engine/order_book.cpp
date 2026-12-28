#include "order_book.hpp"

#include <algorithm>
#include <iterator>

namespace lob {
namespace {

// Match `incoming` against the opposite side of the book (spec section 3).
template <typename BookSide, typename Lookup>
void match(BookSide& opposite, Lookup& lookup, Order& incoming,
           bool is_market, std::vector<Event>& events) {
    while (incoming.qty > 0 && !opposite.empty()) {
        auto level_it = opposite.begin();            // best price level
        Price level_price = level_it->first;

        if (!is_market) {
            bool crosses = (incoming.side == Side::Buy) ? (level_price <= incoming.price)
                                                         : (level_price >= incoming.price);
            if (!crosses) break;                     // best price no longer acceptable
        }

        auto& queue = level_it->second;
        while (incoming.qty > 0 && !queue.empty()) {
            Order& resting = queue.front();          // oldest order first
            Quantity traded = std::min(incoming.qty, resting.qty);

            OrderId buy_id  = (incoming.side == Side::Buy) ? incoming.id : resting.id;
            OrderId sell_id = (incoming.side == Side::Buy) ? resting.id : incoming.id;
            events.push_back(Trade{buy_id, sell_id, level_price, traded});  // resting price

            incoming.qty -= traded;
            resting.qty  -= traded;
            if (resting.qty == 0) {                  // fully filled: remove it
                lookup.erase(resting.id);
                queue.pop_front();
            }
        }
        if (queue.empty()) opposite.erase(level_it); // no empty price levels
    }
}

}  // namespace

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

    if (side == Side::Buy) match(asks_, lookup_, order, false, events);
    else                   match(bids_, lookup_, order, false, events);

    if (order.qty > 0) rest(order);                  // leftover waits in the book
    return events;
}

void OrderBook::rest(const Order& order) {
    OrderList& queue = (order.side == Side::Buy) ? bids_[order.price]
                                                 : asks_[order.price];
    queue.push_back(order);
    lookup_[order.id] = Location{order.side, order.price, std::prev(queue.end())};
}

std::vector<Event> OrderBook::market(OrderId id, Side side, Quantity qty) {
    std::vector<Event> events;

    if (qty <= 0) {
        events.push_back(Rejected{id, RejectReason::InvalidQty});
        return events;
    }
    if (lookup_.count(id) > 0) {
        events.push_back(Rejected{id, RejectReason::DuplicateId});
        return events;
    }

    Order order{id, side, 0, qty, next_seq_++};      // price 0 = market
    events.push_back(Accepted{id, side, 0, qty});

    if (side == Side::Buy) match(asks_, lookup_, order, true, events);
    else                   match(bids_, lookup_, order, true, events);

    if (order.qty > 0)                                // book ran out: cancel the rest
        events.push_back(Cancelled{id, order.qty});
    return events;
}

// Still stubs: next step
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