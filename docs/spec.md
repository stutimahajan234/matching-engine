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