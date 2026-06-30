#pragma once
#include "Types.h"
#include <string>

struct Order {
    OrderId    id;
    std::string symbol;
    Side       side;
    OrderType  type;
    Price      price;        // 0 for market orders
    Quantity   quantity;
    Quantity   filledQty;
    OrderStatus status;
    Timestamp  timestamp;

    Order(OrderId id, std::string symbol, Side side, OrderType type,
          Price price, Quantity qty)
        : id(id), symbol(std::move(symbol)), side(side), type(type),
          price(price), quantity(qty), filledQty(0),
          status(OrderStatus::New), timestamp(now()) {}

    Quantity remaining() const { return quantity - filledQty; }
    bool     isFilled()  const { return filledQty == quantity; }
    bool     isActive()  const {
        return status == OrderStatus::New || status == OrderStatus::PartiallyFilled;
    }

    double priceAsDouble() const { return static_cast<double>(price) / 100.0; }
};
