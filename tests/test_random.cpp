#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "order_book.hpp"

using namespace lob;

namespace {

// Turn an event into text so two event lists can be compared and printed.
std::string describe(const Event& e) {
    static const char* reasons[] = {"InvalidQty", "InvalidPrice", "DuplicateId", "UnknownId"};
    std::ostringstream os;
    std::visit([&os](const auto& x) {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, Accepted>) {
            os << "Accepted(" << x.id << "," << (x.side == Side::Buy ? "Buy" : "Sell")
               << "," << x.price << "," << x.qty << ")";
        } else if constexpr (std::is_same_v<T, Trade>) {
            os << "Trade(" << x.buy_id << "," << x.sell_id << "," << x.price << "," << x.qty << ")";
        } else if constexpr (std::is_same_v<T, Cancelled>) {
            os << "Cancelled(" << x.id << "," << x.remaining_qty << ")";
        } else if constexpr (std::is_same_v<T, Modified>) {
            os << "Modified(" << x.id << "," << x.new_qty << ")";
        } else {
            os << "Rejected(" << x.id << "," << reasons[static_cast<int>(x.reason)] << ")";
        }
    }, e);
    return os.str();
}

std::vector<std::string> describe_all(const std::vector<Event>& events) {
    std::vector<std::string> out;
    for (const auto& e : events) out.push_back(describe(e));
    return out;
}

// A slow, simple reference book: one plain list, scanned in full for every order.
class RefBook {
public:
    std::vector<Event> limit(OrderId id, Side side, Price price, Quantity qty) {
        std::vector<Event> ev;
        if (qty <= 0)   { ev.push_back(Rejected{id, RejectReason::InvalidQty});   return ev; }
        if (price <= 0) { ev.push_back(Rejected{id, RejectReason::InvalidPrice}); return ev; }
        if (find(id) != orders_.end()) {
            ev.push_back(Rejected{id, RejectReason::DuplicateId});
            return ev;
        }
        Order o{id, side, price, qty, next_seq_++};
        ev.push_back(Accepted{id, side, price, qty});
        match(o, false, ev);
        if (o.qty > 0) orders_.push_back(o);
        return ev;
    }

    std::vector<Event> market(OrderId id, Side side, Quantity qty) {
        std::vector<Event> ev;
        if (qty <= 0) { ev.push_back(Rejected{id, RejectReason::InvalidQty}); return ev; }
        if (find(id) != orders_.end()) {
            ev.push_back(Rejected{id, RejectReason::DuplicateId});
            return ev;
        }
        Order o{id, side, 0, qty, next_seq_++};
        ev.push_back(Accepted{id, side, 0, qty});
        match(o, true, ev);
        if (o.qty > 0) ev.push_back(Cancelled{id, o.qty});
        return ev;
    }

    std::vector<Event> cancel(OrderId id) {
        std::vector<Event> ev;
        auto it = find(id);
        if (it == orders_.end()) {
            ev.push_back(Rejected{id, RejectReason::UnknownId});
            return ev;
        }
        ev.push_back(Cancelled{id, it->qty});
        orders_.erase(it);
        return ev;
    }

    std::vector<Event> modify(OrderId id, Price new_price, Quantity new_qty) {
        std::vector<Event> ev;
        auto it = find(id);
        if (it == orders_.end()) { ev.push_back(Rejected{id, RejectReason::UnknownId});   return ev; }
        if (new_qty <= 0)        { ev.push_back(Rejected{id, RejectReason::InvalidQty});   return ev; }
        if (new_price <= 0)      { ev.push_back(Rejected{id, RejectReason::InvalidPrice}); return ev; }

        if (new_price == it->price && new_qty <= it->qty) {   // in place, keeps priority
            it->qty = new_qty;
            ev.push_back(Modified{id, new_qty});
            return ev;
        }
        Side side = it->side;
        ev.push_back(Cancelled{id, it->qty});
        orders_.erase(it);
        auto more = limit(id, side, new_price, new_qty);
        ev.insert(ev.end(), more.begin(), more.end());
        return ev;
    }

    std::size_t count() const { return orders_.size(); }

    std::optional<Price> best_bid() const {
        std::optional<Price> best;
        for (const auto& o : orders_)
            if (o.side == Side::Buy && (!best || o.price > *best)) best = o.price;
        return best;
    }

    std::optional<Price> best_ask() const {
        std::optional<Price> best;
        for (const auto& o : orders_)
            if (o.side == Side::Sell && (!best || o.price < *best)) best = o.price;
        return best;
    }

    const Order* peek(OrderId id) const {
        auto it = std::find_if(orders_.begin(), orders_.end(),
                               [id](const Order& o) { return o.id == id; });
        return it == orders_.end() ? nullptr : &*it;
    }

private:
    std::vector<Order> orders_;   // resting orders
    SeqNum next_seq_ = 1;

    std::vector<Order>::iterator find(OrderId id) {
        return std::find_if(orders_.begin(), orders_.end(),
                            [id](const Order& o) { return o.id == id; });
    }

    // Is resting order a better to match than b? (same side)
    static bool better(const Order& a, const Order& b) {
        if (a.price != b.price)
            return a.side == Side::Sell ? a.price < b.price : a.price > b.price;
        return a.seq < b.seq;
    }

    void match(Order& in, bool is_market, std::vector<Event>& ev) {
        while (in.qty > 0) {
            auto best = orders_.end();
            for (auto it = orders_.begin(); it != orders_.end(); ++it) {
                if (it->side == in.side) continue;
                if (!is_market) {
                    bool crosses = (in.side == Side::Buy) ? it->price <= in.price
                                                          : it->price >= in.price;
                    if (!crosses) continue;
                }
                if (best == orders_.end() || better(*it, *best)) best = it;
            }
            if (best == orders_.end()) break;

            Quantity traded = std::min(in.qty, best->qty);
            OrderId buy  = (in.side == Side::Buy) ? in.id : best->id;
            OrderId sell = (in.side == Side::Buy) ? best->id : in.id;
            ev.push_back(Trade{buy, sell, best->price, traded});
            in.qty -= traded;
            best->qty -= traded;
            if (best->qty == 0) orders_.erase(best);
        }
    }
};

}  // namespace

TEST_CASE("Randomized: engine agrees with the reference book and keeps every invariant") {
    const int seed = GENERATE(1, 2, 3, 4, 5);
    std::mt19937_64 rng(static_cast<std::uint64_t>(seed));

    auto uniform = [&](std::int64_t lo, std::int64_t hi) {
        return std::uniform_int_distribution<std::int64_t>(lo, hi)(rng);
    };
    auto rand_side  = [&]() { return uniform(0, 1) == 0 ? Side::Buy : Side::Sell; };
    auto rand_price = [&]() -> Price    { return uniform(0, 99) < 2 ? 0 : uniform(95, 105); };
    auto rand_qty   = [&]() -> Quantity { return uniform(0, 99) < 3 ? -uniform(0, 3) : uniform(1, 10); };

    OrderBook real;
    RefBook model;
    OrderId next_id = 1;

    for (int step = 0; step < 20000; ++step) {
        std::ostringstream op;
        std::vector<Event> got, want;
        const std::int64_t roll = uniform(0, 99);

        if (roll < 50) {                                   // limit order
            OrderId id = (uniform(0, 99) < 3) ? static_cast<OrderId>(uniform(1, static_cast<std::int64_t>(next_id)))
                                              : next_id++;  // sometimes reuse an id
            Side side = rand_side();
            Price price = rand_price();
            Quantity qty = rand_qty();
            op << "limit(" << id << ", " << (side == Side::Buy ? "Buy" : "Sell")
               << ", " << price << ", " << qty << ")";
            got  = real.limit(id, side, price, qty);
            want = model.limit(id, side, price, qty);
        } else if (roll < 60) {                            // market order
            OrderId id = next_id++;
            Side side = rand_side();
            Quantity qty = rand_qty();
            op << "market(" << id << ", " << (side == Side::Buy ? "Buy" : "Sell")
               << ", " << qty << ")";
            got  = real.market(id, side, qty);
            want = model.market(id, side, qty);
        } else if (roll < 80) {                            // cancel (maybe unknown or filled)
            OrderId id = static_cast<OrderId>(uniform(1, static_cast<std::int64_t>(next_id)));
            op << "cancel(" << id << ")";
            got  = real.cancel(id);
            want = model.cancel(id);
        } else {                                           // modify
            OrderId id = static_cast<OrderId>(uniform(1, static_cast<std::int64_t>(next_id)));
            Price price = rand_price();
            Quantity qty = rand_qty();
            if (const Order* o = model.peek(id)) {
                if (uniform(0, 1) == 0) {                  // often: same price, smaller qty
                    price = o->price;
                    qty = uniform(1, o->qty);
                }
            }
            op << "modify(" << id << ", " << price << ", " << qty << ")";
            got  = real.modify(id, price, qty);
            want = model.modify(id, price, qty);
        }

        INFO("seed " << seed << ", step " << step << ": " << op.str());
        REQUIRE(describe_all(got) == describe_all(want));
        REQUIRE(real.check_invariants());
        REQUIRE(real.order_count() == model.count());
        REQUIRE(real.best_bid() == model.best_bid());
        REQUIRE(real.best_ask() == model.best_ask());
    }
}