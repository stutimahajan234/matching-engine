# Matching Engine Specification

## 1. Representations
- Price: int64 ticks (tick size 0.01; price 10025 = 100.25)
- Quantity: positive integer
- Order ID: unique caller-supplied integer; duplicate IDs are rejected
- Sequence number: engine-assigned, strictly increasing; decides time priority
- Side: Buy | Sell
- Scope: one instrument per engine instance

## 2. Order types
- Limit(id, side, price, qty): matches immediately against crossing orders; any remainder rests in the book.
- Market(id, side, qty): matches against best available prices; any unfilled remainder is cancelled (never rests).
- Cancel(id): removes a resting order; rejected if the id is unknown or already filled.
- Modify(id, new_price, new_qty):
  - qty decrease at the same price keeps queue priority
  - price change or qty increase = cancel + new order (loses priority)
- Rejected: qty <= 0, limit price <= 0, duplicate id.

## 3. Matching rules
- A buy matches if price >= best ask; a sell matches if price <= best bid. Market orders always try to match.
- Price priority: best price first (lowest ask / highest bid).
- Time priority: at equal price, earlier sequence number first (FIFO).
- Trade price = the resting order's price, not the incoming order's.
- An incoming order sweeps level by level until it is filled, its limit price is reached, or the book is empty.
- Self-trade prevention is out of scope.

## 4. Partial fills and events
- Incoming larger than resting: resting order is fully filled and removed; incoming continues to the next order.
- Incoming smaller than resting: incoming is fully filled; resting order keeps its remaining qty and its queue position.
- Leftover of an incoming limit order rests in the book; leftover of a market order is cancelled.

Events:
- Accepted(id, side, price, qty)
- Trade(buy_id, sell_id, price, qty)
- Cancelled(id, remaining_qty)
- Modified(id, new_qty)
- Rejected(id, reason): InvalidQty | InvalidPrice | DuplicateId | UnknownId

Events are emitted in the order they occur: Accepted, then Trades in match order, then Cancelled (market-order leftover only).
- A modify that loses priority (price change or qty increase) emits Cancelled, then the events of a new limit order for the same id (Accepted, then any Trades).

## 5. Invariants (must hold after every operation)
1. The book is never crossed: best bid < best ask.
2. Every resting order has qty > 0.
3. No empty price levels exist.
4. Each order id appears at most once in the book.
5. Within a price level, orders are ordered by increasing sequence number.
6. For every order: filled + resting + cancelled = original qty.
7. Every trade price lies between the seller's limit and the buyer's limit (inclusive).
8. The id lookup table and the book contain exactly the same resting orders.

## 6. Out of scope
- Multiple instruments / symbols (one book only)
- Stop, iceberg, and other advanced order types
- Time-in-force variants (IOC, FOK); possible later extension
- Self-trade prevention
- Opening/closing auctions
- Fees, rebates, and risk checks
- Networking, protocols (FIX), and persistence to disk

## 7. Worked examples

All examples start from this book (orders arrived in the order id1 to id5):

```
ASKS                              BIDS
 102 | id1 (qty 5)                 100 | id4 (qty 4)
 101 | id2 (qty 3), id3 (qty 2)     99 | id5 (qty 6)
```

### Example 1: buy crosses the spread, leftover rests
Input: Limit(id=6, Buy, price=101, qty=7)

Events:
- Accepted(6, Buy, 101, 7)
- Trade(buy=6, sell=2, price=101, qty=3)
- Trade(buy=6, sell=3, price=101, qty=2)

Book after:
- Asks: 102: id1(5)
- Bids: 101: id6(2) | 100: id4(4) | 99: id5(6)

Tests: crossing, trade at resting price, time priority (id2 before id3), leftover rests.

### Example 2: market sell sweeps levels, last order partly filled
Input (on the book after Example 1): Market(id=7, Sell, qty=9)

Events:
- Accepted(7, Sell, market, 9)
- Trade(buy=6, sell=7, price=101, qty=2)
- Trade(buy=4, sell=7, price=100, qty=4)
- Trade(buy=5, sell=7, price=99, qty=3)

Book after:
- Asks: 102: id1(5)
- Bids: 99: id5(3)

Tests: sweeping several levels, partial fill of a resting order (id5 keeps its remaining 3).

### Example 3: cancel mid-queue, market buy empties a side, rejection
Start from the book after Example 2.

1. Limit(id=8, Sell, 102, qty=4)  -> Accepted(8, Sell, 102, 4)
2. Limit(id=9, Sell, 102, qty=1)  -> Accepted(9, Sell, 102, 1)
   Queue at 102 is now: id1, id8, id9.
3. Cancel(id=8)  -> Cancelled(8, 4)
   Queue at 102 is now: id1, id9.
4. Market(id=10, Buy, qty=6):
   - Accepted(10, Buy, market, 6)
   - Trade(buy=10, sell=1, price=102, qty=5)
   - Trade(buy=10, sell=9, price=102, qty=1)
   Asks side is now empty.
5. Cancel(id=42)  -> Rejected(42, UnknownId)

Book after:
- Asks: (empty)
- Bids: 99: id5(3)

Tests: cancel from the middle of a queue, no skipped or duplicated orders, empty side, unknown-id rejection.