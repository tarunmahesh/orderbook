#pragma once
#include "Order.h"
#include "Trade.h"
#include <map>
#include <list>
#include <unordered_map>
#include <vector>
#include <functional>
#include <optional>
#include <shared_mutex>
#include <atomic>
#include <sstream>

// Price level: holds a queue of orders at the same price (FIFO priority)
struct PriceLevel {
    Price              price;
    std::list<Order*>  orders;   // raw pointers into orderStore_
    Quantity           totalQty = 0;

    explicit PriceLevel(Price p) : price(p) {}
    void add(Order* o)    { orders.push_back(o);  totalQty += o->remaining(); }
    bool empty()   const  { return orders.empty(); }
};

// Callbacks fired by the matching engine
using TradeCallback  = std::function<void(const Trade&)>;
using OrderCallback  = std::function<void(const Order&)>;

class OrderBook {
public:
    explicit OrderBook(std::string symbol);

    // Core API
    OrderId addOrder(Side side, OrderType type, Price price, Quantity qty);
    bool    cancelOrder(OrderId id);
    bool    modifyOrder(OrderId id, Price newPrice, Quantity newQty);

    // Callbacks
    void onTrade(TradeCallback cb)   { tradeCallback_  = std::move(cb); }
    void onOrderUpdate(OrderCallback cb) { orderCallback_ = std::move(cb); }

    // Market data queries
    std::optional<Price> bestBid()  const;
    std::optional<Price> bestAsk()  const;
    std::optional<double> midpoint() const;
    double spread() const;

    // Ladder snapshot: price -> total qty
    std::vector<std::pair<Price, Quantity>> bidLadder(int depth = 10) const;
    std::vector<std::pair<Price, Quantity>> askLadder(int depth = 10) const;

    // Stats
    uint64_t tradeCount()  const { return tradeCount_.load(); }
    uint64_t orderCount()  const { return orderCount_.load(); }
    uint64_t volume()      const { return volume_.load(); }
    double   vwap()        const;

    void printBook(int depth = 5) const;

private:
    void matchOrder(Order* incoming);
    void matchLimit(Order* incoming);
    void matchMarket(Order* incoming);
    void matchIOC(Order* incoming);
    void matchFOK(Order* incoming);

    // Sweep the opposing side; isMarket=true ignores price boundary
    void     sweepSide(Order* aggressor, bool isMarket);
    Quantity availableLiquidity(const Order* aggressor) const;

    Trade executeFill(Order* aggressor, Order* resting, Quantity qty);

    void insertResting(Order* o);
    void removeFromLevel(Order* o);

    // -- Data --
    std::string symbol_;

    // Bids: descending price (highest first)
    std::map<Price, PriceLevel, std::greater<Price>> bids_;
    // Asks: ascending price (lowest first)
    std::map<Price, PriceLevel, std::less<Price>>    asks_;

    // All live orders by ID
    std::unordered_map<OrderId, Order>               orderStore_;
    // Map order ID -> iterator in its price level list (for O(1) cancel)
    std::unordered_map<OrderId, std::list<Order*>::iterator> orderPos_;

    mutable std::shared_mutex mutex_;

    std::atomic<uint64_t> nextOrderId_{ 1 };
    std::atomic<uint64_t> nextTradeId_{ 1 };
    std::atomic<uint64_t> tradeCount_{ 0 };
    std::atomic<uint64_t> orderCount_{ 0 };
    std::atomic<uint64_t> volume_{ 0 };

    // VWAP tracking
    std::atomic<double>   vwapNumer_{ 0.0 };  // sum(price * qty)
    std::atomic<uint64_t> vwapDenom_{ 0 };    // sum(qty)

    TradeCallback  tradeCallback_;
    OrderCallback  orderCallback_;
};
