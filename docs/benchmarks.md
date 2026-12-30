| Version | Throughput | p50 | p99 | max |
|---|---|---|---|---|
| Baseline (std::map + std::list, vector<Event> per call) | 7.15 M ops/s | ~100 ns | 500 ns | ~22 ms |
| + reserve() on the id lookup | 9.78 M ops/s | 83 ns | 417 ns | 30-48 µs |
| + reusable event buffer (no per-call allocation) | 15.3 M ops/s | 42 ns | 250 ns | 25-46 µs |
| + slab of orders (index-linked, no per-order list node) | 21.7 M ops/s | 42 ns | 167 ns | 17-35 µs |