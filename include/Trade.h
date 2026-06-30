#pragma once
#include "Types.h"
#include <string>

struct Trade {
    uint64_t   tradeId;
    std::string symbol;
    OrderId    buyOrderId;
    OrderId    sellOrderId;
    Price      price;
    Quantity   quantity;
    Timestamp  timestamp;

    Trade(uint64_t tid, std::string sym, OrderId bid, OrderId sid,
          Price px, Quantity qty)
        : tradeId(tid), symbol(std::move(sym)), buyOrderId(bid),
          sellOrderId(sid), price(px), quantity(qty), timestamp(now()) {}

    double priceAsDouble() const { return static_cast<double>(price) / 100.0; }
};
