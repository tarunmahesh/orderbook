# Order Book + Matching Engine

A central limit order book (CLOB) and matching engine written in C++20.

**2.7M orders/sec, 167 ns p50 / 667 ns p99 order latency** on 1M randomized orders (Release build, Apple M4). Benchmark details are [below](#benchmark).

## Features

- **Price-time priority (FIFO) matching** for limit, market, IOC (immediate-or-cancel) and FOK (fill-or-kill) orders
- **O(1) cancels** through an order-ID-to-iterator index, so no linear scans
- **Integer-cent prices** (`int64_t`) to avoid floating-point error
- **FIX-style parser** for `tag=value` order messages
- **Multi-symbol exchange** layer with per-operation latency tracking
- **Latency stats**: min / mean / p50 / p90 / p99 / p99.9 / max
- **Market data**: best bid/ask, midpoint, spread, VWAP, bid/ask ladder
- **Interactive CLI** for manual order entry and stress testing

## Build

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release    # -O3 -march=native
make -j
./orderbook
```

Debug build with AddressSanitizer and UBSan:

```bash
cmake .. -DCMAKE_BUILD_TYPE=Debug
```

## Architecture

```
Exchange
├── OrderBook[AAPL]   (one per symbol)
│   ├── bids_: map<Price, PriceLevel, greater>   O(log N) price level lookup
│   ├── asks_: map<Price, PriceLevel, less>
│   ├── orderStore_: unordered_map<OrderId, Order>
│   └── orderPos_:   unordered_map<OrderId, list::iterator>   O(1) cancel
├── OrderBook[MSFT]
└── LatencyTracker
```

Each price level is a FIFO queue of resting orders. `orderPos_` stores each order's position in its queue, so a cancel removes it directly without searching.

### Matching rules

1. **Limit**: crosses the book up to its limit price; any remainder rests.
2. **Market**: sweeps the opposite side; any remainder is cancelled.
3. **IOC**: matches like a limit order; any remainder is cancelled immediately.
4. **FOK**: checks available liquidity first and fills completely or not at all.

### Prices

Prices are `int64_t` cents: `15000` = $150.00. Display functions divide by 100.

### Concurrency

Each `OrderBook` guards its state with a `std::shared_mutex`: exclusive for add, cancel and modify, shared for reads like best bid/ask. Matching is almost all writes, so the lock mostly serializes access. A production design would run one matching thread per symbol fed by a queue (see [Next steps](#next-steps)).

## Benchmark

| Metric | Value |
|---|---|
| Throughput | **2,703,287 orders/sec** (1M orders in 369.9 ms) |
| Order latency, mean | 222 ns |
| Order latency, p50 | **167 ns** |
| Order latency, p90 | 333 ns |
| Order latency, p99 | **667 ns** |
| Order latency, p99.9 | 3.1 µs |
| Cancel latency, p50 / p99 | 542 ns / 2.4 µs |

**Hardware:** Apple M4, Release build (`-O3 -march=native`), single thread.

**Workload** (`stress` command, fixed seed 42):
- 1,000,000 orders on one symbol, buy or sell with equal probability
- Prices uniform in $99.00 to $101.00, quantities uniform in 1 to 500
- One third each limit, IOC and market orders
- Every 10th order also cancels a random resting limit order
- About 519K trades executed

**How it's measured:**
- **Order latency** wraps each `Exchange::newOrder` call: book lookup, locking and matching.
- **Throughput** is 1M divided by the wall time of the whole loop, so it also counts random order generation and the cancels. That's why 1 / throughput (~370 ns) sits above the mean order latency (222 ns).
- Timings use `std::chrono::high_resolution_clock`, which ticks about every 41.7 ns on the M4 (a 24 MHz timer), so latencies are rounded to that step.
- Trade logging is off during the benchmark.

**Note:** an earlier version measured about 270K orders/sec. Two things in the test harness caused it. Every fill was printed to stdout inside the timed path, and random cancels used `vector::erase`, which is O(n). Removing the print and switching to swap-and-pop gave a 10x speedup without touching the matching engine.

**Reproduce:**

```
./orderbook
> stress NVDA 1000000
> stats
```

Run one stress test per launch, because `stats` covers every order since the program started. Numbers vary a few percent between runs and by machine.

## CLI commands

```
buy   AAPL 15000 100        # limit buy 100 @ $150.00
sell  AAPL 15010 50         # limit sell 50 @ $150.10
mktbuy  AAPL 100            # market buy 100
mktsell AAPL 50             # market sell 50
ioc   AAPL buy 15000 200    # IOC buy
fok   AAPL sell 15010 100   # FOK sell
cancel AAPL 7               # cancel order id 7
book  AAPL 10               # print top 10 levels
fix   <raw_fix_string>      # submit a FIX message
stress NVDA 1000000         # stress test
stats                       # latency report
```

## FIX message format

```
35=D|49=CLIENT1|55=AAPL|54=1|38=100|44=15000|40=2|
```

| Tag | Field |
|---|---|
| 35 | MsgType |
| 49 | Sender |
| 55 | Symbol |
| 54 | Side (1 = buy, 2 = sell) |
| 38 | Quantity |
| 44 | Price (cents) |
| 40 | OrdType (1 = market, 2 = limit, 3 = IOC, 4 = FOK) |
| 41 | OrigOrderId (cancel/modify) |

This is a simplified `tag=value` format, not a full FIX session layer.

## Next steps

- **Single-threaded matching per symbol**, fed by a single-producer queue instead of a reader-writer lock
- **Cache-friendly price levels**: a tick-indexed array instead of `std::map` for the bounded price range
- **Market data feed**: publish through the `onTrade` / `onOrderUpdate` callbacks
- **Persistence**: serialize `orderStore_` to disk
- **Network gateway**: put `Exchange::submitFix()` behind a TCP acceptor
