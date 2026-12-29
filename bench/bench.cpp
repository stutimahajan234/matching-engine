#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "order_book.hpp"

using namespace lob;
using Clock = std::chrono::steady_clock;

namespace {

enum class OpType : std::uint8_t { Limit, Market, Cancel };

struct Op {
    OpType type;
    Side side;
    OrderId id;
    Price price;
    Quantity qty;
};

// Build the whole workload up front, so generating it is not part of the timing.
std::vector<Op> make_workload(std::size_t n, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    auto uni = [&](std::int64_t lo, std::int64_t hi) {
        return std::uniform_int_distribution<std::int64_t>(lo, hi)(rng);
    };

    std::vector<Op> ops;
    ops.reserve(n);
    OrderId next_id = 1;
    const Price mid = 10000;

    for (std::size_t i = 0; i < n; ++i) {
        const std::int64_t roll = uni(0, 99);
        const Side side = uni(0, 1) == 0 ? Side::Buy : Side::Sell;

        if (roll < 55) {                                  // 55% limit orders
            const Price offset = uni(-2, 40);             // negative = crosses the spread a bit
            const Price price = (side == Side::Buy) ? mid - offset : mid + offset;
            ops.push_back({OpType::Limit, side, next_id++, price, uni(1, 100)});
        } else if (roll < 65) {                           // 10% market orders
            ops.push_back({OpType::Market, side, next_id++, 0, uni(1, 100)});
        } else {                                          // 35% cancels of recent orders
            const std::int64_t last = static_cast<std::int64_t>(next_id) - 1;
            const std::int64_t first = last > 5000 ? last - 5000 : 1;
            const OrderId target = static_cast<OrderId>(last >= 1 ? uni(first, last) : 1);
            ops.push_back({OpType::Cancel, side, target, 0, 0});
        }
    }
    return ops;
}

// Run one operation, return how many events it produced.
std::size_t apply(OrderBook& book, const Op& op) {
    switch (op.type) {
        case OpType::Limit:  return book.limit(op.id, op.side, op.price, op.qty).size();
        case OpType::Market: return book.market(op.id, op.side, op.qty).size();
        case OpType::Cancel: return book.cancel(op.id).size();
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::size_t n = 2'000'000;
    if (argc > 1) n = std::stoull(argv[1]);

    std::printf("Generating %zu operations...\n", n);
    const std::vector<Op> ops = make_workload(n, 42);

    // ---- Pass 1: throughput (no per-operation timing, so no timer overhead) ----
    {
        OrderBook warm;                                   // warm-up run, result thrown away
        for (std::size_t i = 0; i < ops.size() / 10; ++i) apply(warm, ops[i]);
    }
    std::size_t events = 0;
    OrderBook book;
    book.reserve(ops.size() / 2);
    const auto t0 = Clock::now();
    for (const Op& op : ops) events += apply(book, op);
    const auto t1 = Clock::now();

    const double secs = std::chrono::duration<double>(t1 - t0).count();
    std::printf("\n== Throughput ==\n");
    std::printf("operations:      %zu\n", ops.size());
    std::printf("time:            %.3f s\n", secs);
    std::printf("throughput:      %.2f M ops/s\n", static_cast<double>(ops.size()) / secs / 1e6);
    std::printf("events emitted:  %zu\n", events);
    std::printf("resting orders:  %zu at the end\n", book.order_count());

    // ---- Pass 2: latency per operation ----
    OrderBook book2;
    book2.reserve(ops.size() / 2);
    std::vector<std::uint32_t> lat;
    lat.reserve(ops.size());

    std::uint32_t max_ns = 0;
    std::size_t max_index = 0;
    std::size_t slow_ops = 0;                         // operations slower than 100 microseconds
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const auto a = Clock::now();
        apply(book2, ops[i]);
        const auto b = Clock::now();
        const auto ns = static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count());
        lat.push_back(ns);
        if (ns > max_ns) { max_ns = ns; max_index = i; }
        if (ns > 100000) ++slow_ops;
    }
    std::sort(lat.begin(), lat.end());
    auto pct = [&](double p) {
        return lat[static_cast<std::size_t>(p * static_cast<double>(lat.size() - 1))];
    };
    std::printf("\n== Latency per operation (ns) ==\n");
    std::printf("p50:    %u\n", pct(0.50));
    std::printf("p90:    %u\n", pct(0.90));
    std::printf("p99:    %u\n", pct(0.99));
    std::printf("p99.9:  %u\n", pct(0.999));
    std::printf("max:    %u\n", lat.back());
    std::printf("slowest op was #%zu of %zu; ops slower than 100 us: %zu\n",
        max_index, ops.size(), slow_ops);
    return 0;
}