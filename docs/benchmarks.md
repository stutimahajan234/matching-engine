| Version | Throughput | p50 | p99 | p99.9 |
|---|---|---|---|---|
| Baseline (std::map + std::list, vector<Event> per call) | 7.15 M ops/s | ~100 ns | 500 ns | ~1.1 µs |
| + reserve() on the id lookup (removed a 22 ms stall) | 9.78 M ops/s | 83 ns | 417 ns | ~1.0 µs |
| + reusable event buffer | 15.3 M ops/s | 42 ns | 250 ns | ~0.9 µs |
| + slab of orders (no per-order list node) | 21.7 M ops/s | 42 ns | 167 ns | ~0.6 µs |
| + flat hash table for the id lookup | 21.9 M ops/s | 42 ns | 167 ns | ~0.35 µs |
| + reusable book in the benchmark (clean measurement) | ~22 M ops/s | 42 ns | 167 ns | ~250-600 ns |

Measured on a MacBook Air 13" (Apple M3, 2024, 8 GB), macOS 14.3, Apple clang 15 (-O3),
single thread, 2M operations (55% limit, 10% market, 35% cancel; fixed seed).
p50 is limited by the 42 ns timer tick.
Method: benchmark, then profile (macOS `sample`), then fix the biggest cost, repeated.
Baseline to final: 3x throughput, 3x lower p99, 22 ms stall removed.