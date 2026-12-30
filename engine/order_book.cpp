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

// Remove one resting order from its price level; drop the level if it becomes empty.
template <typename BookSide, typename Loc>
void erase_from_book(BookSide& side, const Loc& loc) {
    auto level = side.find(loc.price);
    level->second.erase(loc.it);
    if (level->second.empty()) side.erase(level);
}

}  // namespace

// ---------------- fast API: events appended to `out` ----------------

void OrderBook::limit(OrderId id, Side side, Price price, Quantity qty,
                      std::vector<Event>& out) {
    // Validation (spec section 2)
    if (qty <= 0) {
        out.push_back(Rejected{id, RejectReason::InvalidQty});
        return;
    }
    if (price <= 0) {
        out.push_back(Rejected{id, RejectReason::InvalidPrice});
        return;
    }
    if (lookup_.count(id) > 0) {
        out.push_back(Rejected{id, RejectReason::DuplicateId});
        return;
    }

    Order order{id, side, price, qty, next_seq_++};
    out.push_back(Accepted{id, side, price, qty});

    if (side == Side::Buy) match(asks_, lookup_, order, false, out);
    else                   match(bids_, lookup_, order, false, out);

    if (order.qty > 0) rest(order);                  // leftover waits in the book
}

void OrderBook::rest(const Order& order) {
    OrderList& queue = (order.side == Side::Buy) ? bids_[order.price]
                                                 : asks_[order.price];
    queue.push_back(order);
    lookup_[order.id] = Location{order.side, order.price, std::prev(queue.end())};
}

void OrderBook::market(OrderId id, Side side, Quantity qty, std::vector<Event>& out) {
    if (qty <= 0) {
        out.push_back(Rejected{id, RejectReason::InvalidQty});
        return;
    }
    if (lookup_.count(id) > 0) {
        out.push_back(Rejected{id, RejectReason::DuplicateId});
        return;
    }

    Order order{id, side, 0, qty, next_seq_++};      // price 0 = market
    out.push_back(Accepted{id, side, 0, qty});

    if (side == Side::Buy) match(asks_, lookup_, order, true, out);
    else                   match(bids_, lookup_, order, true, out);

    if (order.qty > 0)                                // book ran out: cancel the rest
        out.push_back(Cancelled{id, order.qty});
}

void OrderBook::cancel(OrderId id, std::vector<Event>& out) {
    auto found = lookup_.find(id);
    if (found == lookup_.end()) {                     // unknown or already filled
        out.push_back(Rejected{id, RejectReason::UnknownId});
        return;
    }

    Location loc = found->second;
    Quantity remaining = loc.it->qty;

    if (loc.side == Side::Buy) erase_from_book(bids_, loc);
    else                       erase_from_book(asks_, loc);
    lookup_.erase(found);

    out.push_back(Cancelled{id, remaining});
}

void OrderBook::modify(OrderId id, Price new_price, Quantity new_qty,
                       std::vector<Event>& out) {
    auto found = lookup_.find(id);
    if (found == lookup_.end()) {
        out.push_back(Rejected{id, RejectReason::UnknownId});
        return;
    }
    if (new_qty <= 0) {
        out.push_back(Rejected{id, RejectReason::InvalidQty});
        return;
    }
    if (new_price <= 0) {
        out.push_back(Rejected{id, RejectReason::InvalidPrice});
        return;
    }

    Location loc = found->second;
    Order& order = *loc.it;

    // Same price and quantity not increased: change in place, keep queue position.
    if (new_price == loc.price && new_qty <= order.qty) {
        order.qty = new_qty;
        out.push_back(Modified{id, new_qty});
        return;
    }

    // Otherwise: cancel + new order (loses priority; may even match right away).
    Side side = loc.side;
    Quantity old_qty = order.qty;
    if (side == Side::Buy) erase_from_book(bids_, loc);
    else                   erase_from_book(asks_, loc);
    lookup_.erase(found);
    out.push_back(Cancelled{id, old_qty});

    limit(id, side, new_price, new_qty, out);
}

// ---------------- convenience API: returns a fresh vector ----------------

std::vector<Event> OrderBook::limit(OrderId id, Side side, Price price, Quantity qty) {
    std::vector<Event> out;
    limit(id, side, price, qty, out);
    return out;
}

std::vector<Event> OrderBook::market(OrderId id, Side side, Quantity qty) {
    std::vector<Event> out;
    market(id, side, qty, out);
    return out;
}

std::vector<Event> OrderBook::cancel(OrderId id) {
    std::vector<Event> out;
    cancel(id, out);
    return out;
}

std::vector<Event> OrderBook::modify(OrderId id, Price new_price, Quantity new_qty) {
    std::vector<Event> out;
    modify(id, new_price, new_qty, out);
    return out;
}

// ---------------- read-only helpers ----------------

std::optional<Price> OrderBook::best_bid() const {
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<Price> OrderBook::best_ask() const {
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

bool OrderBook::check_invariants() const {
    std::size_t total = 0;

    auto check_side = [&](const auto& side_map, Side side) {
        for (const auto& [price, queue] : side_map) {
            if (queue.empty()) return false;                  // no empty price levels
            SeqNum prev_seq = 0;
            for (auto it = queue.begin(); it != queue.end(); ++it) {
                const Order& o = *it;
                if (o.qty <= 0) return false;                 // no empty orders
                if (o.price != price || o.side != side) return false;
                if (o.seq <= prev_seq) return false;          // oldest first
                prev_seq = o.seq;

                auto found = lookup_.find(o.id);              // lookup must know this order
                if (found == lookup_.end()) return false;
                const Location& loc = found->second;
                if (loc.side != side || loc.price != price) return false;
                if (&*loc.it != &o) return false;             // and point at this exact order
                ++total;
            }
        }
        return true;
    };

    if (!check_side(bids_, Side::Buy)) return false;
    if (!check_side(asks_, Side::Sell)) return false;
    if (total != lookup_.size()) return false;                // nothing extra in the lookup
    if (!bids_.empty() && !asks_.empty() &&
        bids_.begin()->first >= asks_.begin()->first)
        return false;                                         // book never crossed
    return true;
}

void OrderBook::reserve(std::size_t expected_orders) { lookup_.reserve(expected_orders); }

std::size_t OrderBook::order_count() const { return lookup_.size(); }

}  // namespace lob