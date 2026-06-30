#include "../include/OrderBook.h"
#include <iostream>
#include <iomanip>
#include <cassert>
#include <stdexcept>
#include <mutex>

OrderBook::OrderBook(std::string symbol) : symbol_(std::move(symbol)) {}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

OrderId OrderBook::addOrder(Side side, OrderType type, Price price, Quantity qty) {
    if (qty == 0) throw std::invalid_argument("Order quantity must be > 0");
    if (type == OrderType::Limit && price <= 0)
        throw std::invalid_argument("Limit order price must be > 0");

    std::unique_lock<std::shared_mutex> lock(mutex_);

    OrderId id = nextOrderId_++;
    orderCount_++;

    auto [it, ok] = orderStore_.emplace(
        std::piecewise_construct,
        std::forward_as_tuple(id),
        std::forward_as_tuple(id, symbol_, side, type, price, qty)
    );
    Order* order = &it->second;

    if (orderCallback_) orderCallback_(*order);

    matchOrder(order);

    if (order->isActive()) {
        if (type == OrderType::Limit) {
            insertResting(order);
        } else {
            order->status = OrderStatus::Cancelled;
            if (orderCallback_) orderCallback_(*order);
        }
    }

    return id;
}

bool OrderBook::cancelOrder(OrderId id) {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    auto it = orderStore_.find(id);
    if (it == orderStore_.end()) return false;

    Order& o = it->second;
    if (!o.isActive()) return false;

    removeFromLevel(&o);
    o.status = OrderStatus::Cancelled;
    if (orderCallback_) orderCallback_(o);
    return true;
}

bool OrderBook::modifyOrder(OrderId id, Price newPrice, Quantity newQty) {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    auto it = orderStore_.find(id);
    if (it == orderStore_.end()) return false;

    Order& o = it->second;
    if (!o.isActive() || o.type != OrderType::Limit) return false;
    if (newQty <= o.filledQty) return false;

    removeFromLevel(&o);
    o.price    = newPrice;
    o.quantity = newQty;
    o.timestamp = now();

    matchLimit(&o);

    if (o.isActive()) insertResting(&o);
    return true;
}

// ---------------------------------------------------------------------------
// Market data
// ---------------------------------------------------------------------------

std::optional<Price> OrderBook::bestBid() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<Price> OrderBook::bestAsk() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

std::optional<double> OrderBook::midpoint() const {
    auto bid = bestBid();
    auto ask = bestAsk();
    if (!bid || !ask) return std::nullopt;
    return (static_cast<double>(*bid) + static_cast<double>(*ask)) / 2.0 / 100.0;
}

double OrderBook::spread() const {
    auto bid = bestBid();
    auto ask = bestAsk();
    if (!bid || !ask) return 0.0;
    return static_cast<double>(*ask - *bid) / 100.0;
}

double OrderBook::vwap() const {
    uint64_t denom = vwapDenom_.load();
    if (denom == 0) return 0.0;
    return vwapNumer_.load() / static_cast<double>(denom);
}

std::vector<std::pair<Price, Quantity>> OrderBook::bidLadder(int depth) const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    std::vector<std::pair<Price, Quantity>> result;
    int n = 0;
    for (auto& [px, lvl] : bids_) {
        if (n++ >= depth) break;
        result.emplace_back(px, lvl.totalQty);
    }
    return result;
}

std::vector<std::pair<Price, Quantity>> OrderBook::askLadder(int depth) const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    std::vector<std::pair<Price, Quantity>> result;
    int n = 0;
    for (auto& [px, lvl] : asks_) {
        if (n++ >= depth) break;
        result.emplace_back(px, lvl.totalQty);
    }
    return result;
}

void OrderBook::printBook(int depth) const {
    std::shared_lock<std::shared_mutex> lock(mutex_);

    // Collect asks (ascending) then display in reverse
    std::vector<std::pair<Price, Quantity>> asks, bids;
    int n = 0;
    for (auto& [px, lvl] : asks_) { if (n++ >= depth) break; asks.emplace_back(px, lvl.totalQty); }
    n = 0;
    for (auto& [px, lvl] : bids_) { if (n++ >= depth) break; bids.emplace_back(px, lvl.totalQty); }

    std::cout << "\n====== Order Book: " << symbol_ << " ======\n";
    std::cout << std::setw(12) << "ASK QTY"
              << std::setw(12) << "PRICE"
              << std::setw(12) << "BID QTY" << "\n";
    std::cout << std::string(36, '-') << "\n";

    for (int i = (int)asks.size() - 1; i >= 0; --i) {
        std::cout << std::setw(12) << asks[i].second
                  << std::setw(12) << std::fixed << std::setprecision(2)
                  << asks[i].first / 100.0
                  << std::setw(12) << "" << "\n";
    }

    if (!bids_.empty() && !asks_.empty()) {
        double sp = static_cast<double>(asks_.begin()->first - bids_.begin()->first) / 100.0;
        std::ostringstream ss; ss << std::fixed << std::setprecision(2) << sp;
        std::cout << std::string(12, ' ')
                  << std::setw(12) << "-- " + ss.str() + " --"
                  << "\n";
    }

    for (auto& [px, qty] : bids) {
        std::cout << std::setw(12) << ""
                  << std::setw(12) << std::fixed << std::setprecision(2) << px / 100.0
                  << std::setw(12) << qty << "\n";
    }

    std::cout << "Orders: " << orderCount_.load()
              << "  Trades: " << tradeCount_.load()
              << "  Volume: " << volume_.load()
              << "  VWAP: $" << std::fixed << std::setprecision(2) << vwap() / 100.0
              << "\n\n";
}

// ---------------------------------------------------------------------------
// Matching helpers: avoid ternary between two different map types
// ---------------------------------------------------------------------------

// Sweep the opposing side until price boundary or qty exhausted
void OrderBook::sweepSide(Order* aggressor, bool isMarket) {
    if (aggressor->side == Side::Buy) {
        while (!asks_.empty() && aggressor->remaining() > 0) {
            auto levelIt = asks_.begin();
            Price restingPrice = levelIt->first;
            if (!isMarket && aggressor->price < restingPrice) break;

            PriceLevel& level = levelIt->second;
            while (!level.orders.empty() && aggressor->remaining() > 0) {
                Order* resting = level.orders.front();
                Quantity fillQty = std::min(aggressor->remaining(), resting->remaining());
                executeFill(aggressor, resting, fillQty);

                if (resting->isFilled()) {
                    resting->status = OrderStatus::Filled;
                    level.orders.pop_front();
                    orderPos_.erase(resting->id);
                    if (orderCallback_) orderCallback_(*resting);
                } else {
                    resting->status = OrderStatus::PartiallyFilled;
                    level.totalQty -= fillQty;
                    if (orderCallback_) orderCallback_(*resting);
                }
            }
            if (level.empty()) asks_.erase(levelIt);
        }
    } else {
        while (!bids_.empty() && aggressor->remaining() > 0) {
            auto levelIt = bids_.begin();
            Price restingPrice = levelIt->first;
            if (!isMarket && aggressor->price > restingPrice) break;

            PriceLevel& level = levelIt->second;
            while (!level.orders.empty() && aggressor->remaining() > 0) {
                Order* resting = level.orders.front();
                Quantity fillQty = std::min(aggressor->remaining(), resting->remaining());
                executeFill(aggressor, resting, fillQty);

                if (resting->isFilled()) {
                    resting->status = OrderStatus::Filled;
                    level.orders.pop_front();
                    orderPos_.erase(resting->id);
                    if (orderCallback_) orderCallback_(*resting);
                } else {
                    resting->status = OrderStatus::PartiallyFilled;
                    level.totalQty -= fillQty;
                    if (orderCallback_) orderCallback_(*resting);
                }
            }
            if (level.empty()) bids_.erase(levelIt);
        }
    }
}

Quantity OrderBook::availableLiquidity(const Order* aggressor) const {
    Quantity total = 0;
    if (aggressor->side == Side::Buy) {
        for (auto& [px, lvl] : asks_) {
            if (aggressor->price < px) break;
            total += lvl.totalQty;
            if (total >= aggressor->quantity) break;
        }
    } else {
        for (auto& [px, lvl] : bids_) {
            if (aggressor->price > px) break;
            total += lvl.totalQty;
            if (total >= aggressor->quantity) break;
        }
    }
    return total;
}

void OrderBook::matchOrder(Order* o) {
    switch (o->type) {
        case OrderType::Limit:  matchLimit(o);  break;
        case OrderType::Market: matchMarket(o); break;
        case OrderType::IOC:    matchIOC(o);    break;
        case OrderType::FOK:    matchFOK(o);    break;
    }
}

void OrderBook::matchLimit(Order* aggressor) {
    sweepSide(aggressor, false);
    if (aggressor->isFilled())         aggressor->status = OrderStatus::Filled;
    else if (aggressor->filledQty > 0) aggressor->status = OrderStatus::PartiallyFilled;
    if (orderCallback_) orderCallback_(*aggressor);
}

void OrderBook::matchMarket(Order* aggressor) {
    sweepSide(aggressor, true);
    if (aggressor->isFilled())         aggressor->status = OrderStatus::Filled;
    else if (aggressor->filledQty > 0) aggressor->status = OrderStatus::PartiallyFilled;
    if (orderCallback_) orderCallback_(*aggressor);
}

void OrderBook::matchIOC(Order* aggressor) {
    matchLimit(aggressor);
    if (aggressor->isActive()) {
        aggressor->status = OrderStatus::Cancelled;
        if (orderCallback_) orderCallback_(*aggressor);
    }
}

void OrderBook::matchFOK(Order* aggressor) {
    if (availableLiquidity(aggressor) < aggressor->quantity) {
        aggressor->status = OrderStatus::Cancelled;
        if (orderCallback_) orderCallback_(*aggressor);
        return;
    }
    matchLimit(aggressor);
}

Trade OrderBook::executeFill(Order* aggressor, Order* resting, Quantity qty) {
    Price fillPrice = resting->price;

    aggressor->filledQty += qty;
    resting->filledQty   += qty;

    Order* buyer  = (aggressor->side == Side::Buy)  ? aggressor : resting;
    Order* seller = (aggressor->side == Side::Sell) ? aggressor : resting;

    Trade t(nextTradeId_++, symbol_, buyer->id, seller->id, fillPrice, qty);

    tradeCount_++;
    volume_ += qty;

    double prev = vwapNumer_.load();
    vwapNumer_.store(prev + static_cast<double>(fillPrice) * qty);
    vwapDenom_ += qty;

    if (tradeCallback_) tradeCallback_(t);
    return t;
}

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

void OrderBook::insertResting(Order* o) {
    if (o->side == Side::Buy) {
        auto it = bids_.find(o->price);
        if (it == bids_.end()) {
            auto [ins, ok] = bids_.emplace(o->price, PriceLevel(o->price));
            it = ins;
        }
        it->second.add(o);
        orderPos_[o->id] = std::prev(it->second.orders.end());
    } else {
        auto it = asks_.find(o->price);
        if (it == asks_.end()) {
            auto [ins, ok] = asks_.emplace(o->price, PriceLevel(o->price));
            it = ins;
        }
        it->second.add(o);
        orderPos_[o->id] = std::prev(it->second.orders.end());
    }
}

void OrderBook::removeFromLevel(Order* o) {
    auto posIt = orderPos_.find(o->id);
    if (posIt == orderPos_.end()) return;

    if (o->side == Side::Buy) {
        auto levelIt = bids_.find(o->price);
        if (levelIt == bids_.end()) return;
        PriceLevel& level = levelIt->second;
        level.totalQty -= o->remaining();
        level.orders.erase(posIt->second);
        orderPos_.erase(posIt);
        if (level.empty()) bids_.erase(levelIt);
    } else {
        auto levelIt = asks_.find(o->price);
        if (levelIt == asks_.end()) return;
        PriceLevel& level = levelIt->second;
        level.totalQty -= o->remaining();
        level.orders.erase(posIt->second);
        orderPos_.erase(posIt);
        if (level.empty()) asks_.erase(levelIt);
    }
}
