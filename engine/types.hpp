#pragma once
#include <cstdint>
#include <variant>

namespace lob {

using OrderId  = std::uint64_t;
using Price    = std::int64_t;   // in ticks
using Quantity = std::int64_t;   // signed on purpose, so qty <= 0 can be detected and rejected
using SeqNum   = std::uint64_t;

enum class Side { Buy, Sell };

struct Order {
    OrderId  id;
    Side     side;
    Price    price;
    Quantity qty;     // remaining quantity
    SeqNum   seq;     // arrival order, decides time priority
};

enum class RejectReason { InvalidQty, InvalidPrice, DuplicateId, UnknownId };

// Events the engine reports (spec section 4)
struct Accepted  { OrderId id; Side side; Price price; Quantity qty; };  // market orders: price = 0
struct Trade     { OrderId buy_id; OrderId sell_id; Price price; Quantity qty; };
struct Cancelled { OrderId id; Quantity remaining_qty; };
struct Modified  { OrderId id; Quantity new_qty; };
struct Rejected  { OrderId id; RejectReason reason; };

using Event = std::variant<Accepted, Trade, Cancelled, Modified, Rejected>;

}  // namespace lob