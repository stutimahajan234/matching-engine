#include "order_book.hpp"

#include <algorithm>

namespace lob {

// ---------------- slab helpers ----------------

std::uint32_t OrderBook::alloc_node(const Order& order) {
    if (free_head_ != kNil) {                        // reuse a free slot
        const std::uint32_t idx = free_head_;
        free_head_ = nodes_[idx].next;
        nodes_[idx] = Node{order, kNil, kNil};
        return idx;
    }
    nodes_.push_back(Node{order, kNil, kNil});       // slab grows (rare once reserved)
    return static_cast<std::uint32_t>(nodes_.size() - 1);
}

void OrderBook::free_node(std::uint32_t idx) {
    nodes_[idx].next = free_head_;
    free_head_ = idx;
}

void OrderBook::append(Level& level, std::uint32_t idx) {
    Node& n = nodes_[idx];
    n.prev = level.tail;
    n.next = kNil;
    if (level.tail != kNil) nodes_[level.tail].next = idx;
    else                    level.head = idx;
    level.tail = idx;
}

void OrderBook::unlink(Level& level, std::uint32_t idx) {
    const Node& n = nodes_[idx];
    if (n.prev != kNil) nodes_[n.prev].next = n.next;
    else                level.head = n.next;
    if (n.next != kNil) nodes_[n.next].prev = n.prev;
    else                level.tail = n.prev;
}

void OrderBook::rest(const Order& order) {
    const std::uint32_t idx = alloc_node(order);     // may grow the slab: hold no references across this
    Level& level = (order.side == Side::Buy) ? bids_[order.price] : asks_[order.price];
    append(level, idx);
    lookup_.insert(order.id, idx);
}

// ---------------- matching and removal ----------------

// Match `incoming` against the opposite side of the book (spec section 3).
template <typename BookSide>
void OrderBook::match(BookSide& opposite, Order& incoming, bool is_market,
                      std::vector<Event>& events) {
    while (incoming.qty > 0 && !opposite.empty()) {
        auto level_it = opposite.begin();            // best price level
        const Price level_price = level_it->first;

        if (!is_market) {
            const bool crosses = (incoming.side == Side::Buy) ? (level_price <= incoming.price)
                                                              : (level_price >= incoming.price);
            if (!crosses) break;                     // best price no longer acceptable
        }

        Level& level = level_it->second;
        while (incoming.qty > 0 && level.head != kNil) {
            const std::uint32_t idx = level.head;    // oldest order first
            Order& resting = nodes_[idx].order;
            const Quantity traded = std::min(incoming.qty, resting.qty);

            const OrderId buy_id  = (incoming.side == Side::Buy) ? incoming.id : resting.id;
            const OrderId sell_id = (incoming.side == Side::Buy) ? resting.id : incoming.id;
            events.push_back(Trade{buy_id, sell_id, level_price, traded});  // resting price

            incoming.qty -= traded;
            resting.qty  -= traded;
            if (resting.qty == 0) {                  // fully filled: remove it
                lookup_.erase(resting.id);
                unlink(level, idx);
                free_node(idx);
            }
        }
        if (level.head == kNil) opposite.erase(level_it);   // no empty price levels
    }
}

// Remove one resting order from its price level; drop the level if it becomes empty.
template <typename BookSide>
void OrderBook::remove_resting(BookSide& side, std::uint32_t idx) {
    const Price price = nodes_[idx].order.price;
    auto level_it = side.find(price);
    unlink(level_it->second, idx);
    if (level_it->second.head == kNil) side.erase(level_it);
    free_node(idx);
}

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
    if (lookup_.contains(id)) {
        out.push_back(Rejected{id, RejectReason::DuplicateId});
        return;
    }

    Order order{id, side, price, qty, next_seq_++};
    out.push_back(Accepted{id, side, price, qty});

    if (side == Side::Buy) match(asks_, order, false, out);
    else                   match(bids_, order, false, out);

    if (order.qty > 0) rest(order);                  // leftover waits in the book
}

void OrderBook::market(OrderId id, Side side, Quantity qty, std::vector<Event>& out) {
    if (qty <= 0) {
        out.push_back(Rejected{id, RejectReason::InvalidQty});
        return;
    }
    if (lookup_.contains(id)) {
        out.push_back(Rejected{id, RejectReason::DuplicateId});
        return;
    }

    Order order{id, side, 0, qty, next_seq_++};      // price 0 = market
    out.push_back(Accepted{id, side, 0, qty});

    if (side == Side::Buy) match(asks_, order, true, out);
    else                   match(bids_, order, true, out);

    if (order.qty > 0)                                // book ran out: cancel the rest
        out.push_back(Cancelled{id, order.qty});
}

void OrderBook::cancel(OrderId id, std::vector<Event>& out) {
    const std::uint32_t idx = lookup_.find(id);
    if (idx == IdTable::kEmpty) {                     // unknown or already filled
        out.push_back(Rejected{id, RejectReason::UnknownId});
        return;
    }

    const Quantity remaining = nodes_[idx].order.qty;
    const Side side = nodes_[idx].order.side;

    lookup_.erase(id);
    if (side == Side::Buy) remove_resting(bids_, idx);
    else                   remove_resting(asks_, idx);

    out.push_back(Cancelled{id, remaining});
}

void OrderBook::modify(OrderId id, Price new_price, Quantity new_qty,
                       std::vector<Event>& out) {
    const std::uint32_t idx = lookup_.find(id);
    if (idx == IdTable::kEmpty) {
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

    Order& order = nodes_[idx].order;

    // Same price and quantity not increased: change in place, keep queue position.
    if (new_price == order.price && new_qty <= order.qty) {
        order.qty = new_qty;
        out.push_back(Modified{id, new_qty});
        return;
    }

    // Otherwise: cancel + new order (loses priority; may even match right away).
    const Side side = order.side;
    const Quantity old_qty = order.qty;
    lookup_.erase(id);
    if (side == Side::Buy) remove_resting(bids_, idx);
    else                   remove_resting(asks_, idx);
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
    std::size_t live = 0;

    auto check_side = [&](const auto& side_map, Side side) {
        for (const auto& [price, level] : side_map) {
            if (level.head == kNil || level.tail == kNil) return false;   // no empty levels
            std::uint32_t prev = kNil;
            SeqNum prev_seq = 0;
            for (std::uint32_t idx = level.head; idx != kNil; idx = nodes_[idx].next) {
                if (idx >= nodes_.size()) return false;
                const Node& n = nodes_[idx];
                const Order& o = n.order;
                if (n.prev != prev) return false;                         // links agree both ways
                if (o.qty <= 0) return false;                             // no empty orders
                if (o.price != price || o.side != side) return false;
                if (o.seq <= prev_seq) return false;                      // oldest first
                prev_seq = o.seq;

                if (lookup_.find(o.id) != idx) return false;              // lookup points here

                prev = idx;
                if (++live > nodes_.size()) return false;                 // guards against loops
            }
            if (level.tail != prev) return false;
        }
        return true;
    };

    if (!check_side(bids_, Side::Buy)) return false;
    if (!check_side(asks_, Side::Sell)) return false;
    if (live != lookup_.size()) return false;                 // nothing extra in the lookup

    // every slab slot is either in use or on the free list
    std::size_t free_count = 0;
    for (std::uint32_t idx = free_head_; idx != kNil; idx = nodes_[idx].next) {
        if (idx >= nodes_.size()) return false;
        if (++free_count > nodes_.size()) return false;
    }
    if (live + free_count != nodes_.size()) return false;

    if (!bids_.empty() && !asks_.empty() &&
        bids_.begin()->first >= asks_.begin()->first)
        return false;                                         // book never crossed
    return true;
}

void OrderBook::clear() {
    nodes_.clear();          // keeps its capacity
    free_head_ = kNil;
    bids_.clear();
    asks_.clear();
    lookup_.clear();
    next_seq_ = 1;
}

void OrderBook::reserve(std::size_t expected_orders) {
    lookup_.reserve(expected_orders);
    nodes_.reserve(expected_orders);
}

std::size_t OrderBook::order_count() const { return lookup_.size(); }

}  // namespace lob