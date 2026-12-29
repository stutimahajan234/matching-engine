#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <variant>
#include <vector>

#include "order_book.hpp"

using namespace lob;

namespace {

// ---- helpers: check one event / the book state ----

template <typename T>
const T& as(const Event& e) {
    const T* p = std::get_if<T>(&e);
    REQUIRE(p != nullptr);   // fails the test if the event is a different kind
    return *p;
}

void check_accepted(const Event& e, OrderId id, Side side, Price price, Quantity qty) {
    const auto& a = as<Accepted>(e);
    CHECK(a.id == id);
    CHECK(a.side == side);
    CHECK(a.price == price);
    CHECK(a.qty == qty);
}

void check_trade(const Event& e, OrderId buy, OrderId sell, Price price, Quantity qty) {
    const auto& t = as<Trade>(e);
    CHECK(t.buy_id == buy);
    CHECK(t.sell_id == sell);
    CHECK(t.price == price);
    CHECK(t.qty == qty);
}

void check_cancelled(const Event& e, OrderId id, Quantity remaining) {
    const auto& c = as<Cancelled>(e);
    CHECK(c.id == id);
    CHECK(c.remaining_qty == remaining);
}

void check_modified(const Event& e, OrderId id, Quantity new_qty) {
    const auto& m = as<Modified>(e);
    CHECK(m.id == id);
    CHECK(m.new_qty == new_qty);
}

void check_rejected(const Event& e, OrderId id, RejectReason reason) {
    const auto& r = as<Rejected>(e);
    CHECK(r.id == id);
    CHECK(r.reason == reason);
}

void check_book(const OrderBook& b, std::size_t orders,
                std::optional<Price> bid, std::optional<Price> ask) {
    CHECK(b.order_count() == orders);
    CHECK(b.best_bid() == bid);
    CHECK(b.best_ask() == ask);
}

// Starting book from spec section 7
void fill_spec_book(OrderBook& b) {
    b.limit(1, Side::Sell, 102, 5);
    b.limit(2, Side::Sell, 101, 3);
    b.limit(3, Side::Sell, 101, 2);
    b.limit(4, Side::Buy, 100, 4);
    b.limit(5, Side::Buy, 99, 6);
}

}  // namespace

// ---------------- spec examples ----------------

TEST_CASE("Spec example 1: buy crosses the spread, leftover rests") {
    OrderBook b;
    fill_spec_book(b);

    auto ev = b.limit(6, Side::Buy, 101, 7);
    REQUIRE(ev.size() == 3u);
    check_accepted(ev[0], 6, Side::Buy, 101, 7);
    check_trade(ev[1], 6, 2, 101, 3);   // id2 before id3: time priority
    check_trade(ev[2], 6, 3, 101, 2);
    check_book(b, 4, 101, 102);
}

TEST_CASE("Spec example 2: market sell sweeps levels, last order partly filled") {
    OrderBook b;
    fill_spec_book(b);
    b.limit(6, Side::Buy, 101, 7);

    auto ev = b.market(7, Side::Sell, 9);
    REQUIRE(ev.size() == 4u);
    check_accepted(ev[0], 7, Side::Sell, 0, 9);
    check_trade(ev[1], 6, 7, 101, 2);
    check_trade(ev[2], 4, 7, 100, 4);
    check_trade(ev[3], 5, 7, 99, 3);    // id5 keeps its remaining 3
    check_book(b, 2, 99, 102);
}

TEST_CASE("Spec example 3: cancel mid-queue, market buy empties a side, rejection") {
    OrderBook b;
    fill_spec_book(b);
    b.limit(6, Side::Buy, 101, 7);
    b.market(7, Side::Sell, 9);

    auto ev = b.limit(8, Side::Sell, 102, 4);
    REQUIRE(ev.size() == 1u);
    check_accepted(ev[0], 8, Side::Sell, 102, 4);

    ev = b.limit(9, Side::Sell, 102, 1);
    REQUIRE(ev.size() == 1u);
    check_accepted(ev[0], 9, Side::Sell, 102, 1);

    ev = b.cancel(8);
    REQUIRE(ev.size() == 1u);
    check_cancelled(ev[0], 8, 4);

    ev = b.market(10, Side::Buy, 6);
    REQUIRE(ev.size() == 3u);
    check_accepted(ev[0], 10, Side::Buy, 0, 6);
    check_trade(ev[1], 10, 1, 102, 5);
    check_trade(ev[2], 10, 9, 102, 1);

    ev = b.cancel(42);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 42, RejectReason::UnknownId);

    check_book(b, 1, 99, std::nullopt);
}

// ---------------- validation ----------------

TEST_CASE("Invalid orders are rejected and leave the book untouched") {
    OrderBook b;

    auto ev = b.limit(1, Side::Buy, 100, 0);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 1, RejectReason::InvalidQty);

    ev = b.limit(2, Side::Buy, 0, 5);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 2, RejectReason::InvalidPrice);

    ev = b.market(3, Side::Buy, -1);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 3, RejectReason::InvalidQty);

    b.limit(4, Side::Buy, 100, 5);

    ev = b.limit(4, Side::Sell, 101, 5);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 4, RejectReason::DuplicateId);

    ev = b.market(4, Side::Sell, 1);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 4, RejectReason::DuplicateId);

    check_book(b, 1, 100, std::nullopt);
}

// ---------------- matching details ----------------

TEST_CASE("A limit order that does not cross just rests") {
    OrderBook b;
    b.limit(1, Side::Buy, 100, 5);
    auto ev = b.limit(2, Side::Sell, 101, 5);
    REQUIRE(ev.size() == 1u);
    check_accepted(ev[0], 2, Side::Sell, 101, 5);
    check_book(b, 2, 100, 101);
}

TEST_CASE("Trades happen at the resting order's price") {
    OrderBook b;
    b.limit(1, Side::Sell, 101, 5);
    auto ev = b.limit(2, Side::Buy, 105, 5);
    REQUIRE(ev.size() == 2u);
    check_trade(ev[1], 2, 1, 101, 5);   // 101, not 105
    check_book(b, 0, std::nullopt, std::nullopt);
}

TEST_CASE("A partly filled resting order keeps its place in the queue") {
    OrderBook b;
    b.limit(1, Side::Sell, 101, 5);
    b.limit(2, Side::Sell, 101, 5);

    auto ev = b.limit(3, Side::Buy, 101, 3);
    REQUIRE(ev.size() == 2u);
    check_trade(ev[1], 3, 1, 101, 3);
    check_book(b, 2, std::nullopt, 101);

    ev = b.limit(4, Side::Buy, 101, 4);
    REQUIRE(ev.size() == 3u);
    check_trade(ev[1], 4, 1, 101, 2);   // id1's remaining 2 go first
    check_trade(ev[2], 4, 2, 101, 2);
}

TEST_CASE("Market order on an empty book is fully cancelled") {
    OrderBook b;
    auto ev = b.market(1, Side::Buy, 5);
    REQUIRE(ev.size() == 2u);
    check_accepted(ev[0], 1, Side::Buy, 0, 5);
    check_cancelled(ev[1], 1, 5);
    check_book(b, 0, std::nullopt, std::nullopt);
}

TEST_CASE("Market order leftover is cancelled, never rests") {
    OrderBook b;
    b.limit(1, Side::Buy, 100, 3);
    auto ev = b.market(2, Side::Sell, 5);
    REQUIRE(ev.size() == 3u);
    check_trade(ev[1], 1, 2, 100, 3);
    check_cancelled(ev[2], 2, 2);
    check_book(b, 0, std::nullopt, std::nullopt);
}

// ---------------- cancel ----------------

TEST_CASE("Cancelling an already filled order is rejected") {
    OrderBook b;
    b.limit(1, Side::Sell, 100, 2);
    b.limit(2, Side::Buy, 100, 2);
    auto ev = b.cancel(1);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 1, RejectReason::UnknownId);
}

// ---------------- modify ----------------

TEST_CASE("Modify: quantity decrease keeps queue priority") {
    OrderBook b;
    b.limit(1, Side::Buy, 100, 5);
    b.limit(2, Side::Buy, 100, 5);

    auto ev = b.modify(1, 100, 3);
    REQUIRE(ev.size() == 1u);
    check_modified(ev[0], 1, 3);

    ev = b.limit(3, Side::Sell, 100, 4);
    REQUIRE(ev.size() == 3u);
    check_trade(ev[1], 1, 3, 100, 3);   // id1 still first
    check_trade(ev[2], 2, 3, 100, 1);
}

TEST_CASE("Modify: quantity increase loses queue priority") {
    OrderBook b;
    b.limit(1, Side::Buy, 100, 5);
    b.limit(2, Side::Buy, 100, 5);

    auto ev = b.modify(1, 100, 8);
    REQUIRE(ev.size() == 2u);
    check_cancelled(ev[0], 1, 5);
    check_accepted(ev[1], 1, Side::Buy, 100, 8);

    ev = b.limit(3, Side::Sell, 100, 4);
    REQUIRE(ev.size() == 2u);
    check_trade(ev[1], 2, 3, 100, 4);   // id2 is now first
}

TEST_CASE("Modify: a price change that crosses trades immediately") {
    OrderBook b;
    b.limit(1, Side::Sell, 105, 4);
    b.limit(2, Side::Buy, 99, 4);

    auto ev = b.modify(1, 99, 4);
    REQUIRE(ev.size() == 3u);
    check_cancelled(ev[0], 1, 4);
    check_accepted(ev[1], 1, Side::Sell, 99, 4);
    check_trade(ev[2], 2, 1, 99, 4);
    check_book(b, 0, std::nullopt, std::nullopt);
}

TEST_CASE("Modify: invalid requests are rejected and change nothing") {
    OrderBook b;
    b.limit(1, Side::Buy, 100, 5);

    auto ev = b.modify(42, 100, 5);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 42, RejectReason::UnknownId);

    ev = b.modify(1, 100, 0);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 1, RejectReason::InvalidQty);

    ev = b.modify(1, 0, 5);
    REQUIRE(ev.size() == 1u);
    check_rejected(ev[0], 1, RejectReason::InvalidPrice);

    check_book(b, 1, 100, std::nullopt);
}