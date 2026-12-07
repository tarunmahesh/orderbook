#pragma once
#include "OrderBook.h"
#include "FixParser.h"
#include "LatencyTracker.h"
#include <unordered_map>
#include <memory>
#include <mutex>
#include <iostream>

class Exchange {
public:
    Exchange() : orderLatency_("Order Roundtrip"), cancelLatency_("Cancel") {}
public:
    bool printTrades = true;

    // Register a trading symbol
    void addSymbol(const std::string& sym) {
        std::lock_guard lock(mu_);
        if (books_.count(sym)) return;
        auto book = std::make_unique<OrderBook>(sym);

        book->onTrade([this](const Trade& t) {
            if (!printTrades) return;
            std::cout << "[TRADE] " << t.symbol
                      << " | qty=" << t.quantity
                      << " @ $" << std::fixed << std::setprecision(2) << t.priceAsDouble()
                      << " | bid=" << t.buyOrderId << " ask=" << t.sellOrderId
                      << "\n";
        });

        book->onOrderUpdate([](const Order& o) {
            // Uncomment for verbose order updates:
            // std::cout << "[ORDER] id=" << o.id << " " << sideStr(o.side)
            //           << " " << statusStr(o.status)
            //           << " filled=" << o.filledQty << "/" << o.quantity << "\n";
        });

        books_[sym] = std::move(book);
    }

    // Submit via FIX message string
    OrderId submitFix(const std::string& raw) {
        FixMessage msg = FixParser::parse(raw);
        return dispatchFix(msg);
    }

    // Direct API
    OrderId newOrder(const std::string& sym, Side side, OrderType type,
                     Price price, Quantity qty) {
        auto& book = getBook(sym);
        auto timer = orderLatency_.measure();
        return book.addOrder(side, type, price, qty);
    }

    bool cancel(const std::string& sym, OrderId id) {
        auto& book = getBook(sym);
        auto timer = cancelLatency_.measure();
        return book.cancelOrder(id);
    }

    bool modify(const std::string& sym, OrderId id, Price newPx, Quantity newQty) {
        return getBook(sym).modifyOrder(id, newPx, newQty);
    }

    void printBook(const std::string& sym, int depth = 5) {
        getBook(sym).printBook(depth);
    }

    void printStats() const {
        orderLatency_.report();
        cancelLatency_.report();
    }

    OrderBook& getBook(const std::string& sym) {
        std::lock_guard lock(mu_);
        auto it = books_.find(sym);
        if (it == books_.end()) throw std::runtime_error("Unknown symbol: " + sym);
        return *it->second;
    }

private:
    OrderId dispatchFix(const FixMessage& msg) {
        if (msg.msgType == "D") {
            return newOrder(msg.symbol, msg.side, msg.ordType, msg.price, msg.qty);
        } else if (msg.msgType == "F") {
            cancel(msg.symbol, msg.origOrderId);
            return 0;
        } else if (msg.msgType == "G") {
            modify(msg.symbol, msg.origOrderId, msg.price, msg.qty);
            return 0;
        }
        throw std::runtime_error("Unknown msgType: " + msg.msgType);
    }

    std::unordered_map<std::string, std::unique_ptr<OrderBook>> books_;
    mutable std::mutex mu_;
    LatencyTracker orderLatency_;
    LatencyTracker cancelLatency_;
};
