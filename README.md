# Lock-Free Order Book + Matching Engine

A production-grade central limit order book (CLOB) written in C++20.

## Features

- **Price-time priority FIFO matching** for all order types
- **Order types**: Limit, Market, IOC (Immediate-or-Cancel), FOK (Fill-or-Kill)
- **O(1) cancel** via iterator map — no linear scans
- **FIX-lite parser** for tag=value message submission
- **Multi-symbol Exchange** layer with per-book latency tracking
- **Latency stats**: min / mean / p50 / p90 / p99 / p99.9 / max
- **Market data**: best bid/ask, midpoint, spread, VWAP, bid/ask ladder
- **Interactive CLI** for manual order entry

## Build

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
./orderbook
```

For debug + ASAN:
```bash
cmake .. -DCMAKE_BUILD_TYPE=Debug
```

## Architecture

```
Exchange
├── OrderBook[AAPL]   (one per symbol)
│   ├── bids_: map<Price, PriceLevel, greater>   O(log N) insert/lookup
│   ├── asks_: map<Price, PriceLevel, less>
│   ├── orderStore_: unordered_map<OrderId, Order>
│   └── orderPos_:   unordered_map<OrderId, list::iterator>  <- O(1) cancel
├── OrderBook[MSFT]
└── LatencyTracker
```

### Matching Rules

1. **Limit**: crosses book until price boundary; remainder rests
2. **Market**: sweeps entire side; remainder cancelled
3. **IOC**: matches like limit; remainder immediately cancelled
4. **FOK**: pre-checks available liquidity; all-or-nothing

### Price Representation

Prices are stored as `int64_t` in **cents** to avoid floating-point issues.
`15000` = $150.00. All display functions divide by 100.

## CLI Commands

```
buy   AAPL 15000 100        # Limit buy 100 shares @ $150.00
sell  AAPL 15010 50         # Limit sell 50 shares @ $150.10
mktbuy  AAPL 100            # Market buy 100
mktsell AAPL 50             # Market sell 50
ioc   AAPL buy 15000 200    # IOC buy
fok   AAPL sell 15010 100   # FOK sell
cancel AAPL 7               # Cancel order id=7
book  AAPL 10               # Print top 10 levels
stress NVDA 100000          # Stress test
stats                       # Print latency report
```

## FIX Message Format

```
35=D|49=CLIENT1|55=AAPL|54=1|38=100|44=15000|40=2|
```

Tags: `35`=MsgType, `49`=Sender, `55`=Symbol, `54`=Side(1=Buy,2=Sell),
`38`=Qty, `44`=Price(cents), `40`=OrdType(1=Mkt,2=Lmt,3=IOC,4=FOK),
`41`=OrigOrderId (cancel/modify)

## Extending

- **Multicast market data**: hook `onTrade` / `onOrderUpdate` callbacks
- **Persistence**: serialize `orderStore_` to disk via flatbuffers
- **Network gateway**: wrap `Exchange::submitFix()` behind a TCP acceptor
- **Lock-free**: replace `shared_mutex` with a seqlock for the hot path
