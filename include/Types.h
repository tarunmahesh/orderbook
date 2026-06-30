#pragma once
#include <cstdint>
#include <string>
#include <chrono>

using OrderId   = uint64_t;
using Price     = int64_t;   // fixed-point: actual price * 100 (cents)
using Quantity  = uint32_t;
using Timestamp = std::chrono::nanoseconds;

enum class Side : uint8_t { Buy, Sell };
enum class OrderType : uint8_t { Limit, Market, IOC, FOK };
enum class OrderStatus : uint8_t { New, PartiallyFilled, Filled, Cancelled, Rejected };

inline std::string sideStr(Side s)   { return s == Side::Buy ? "BUY" : "SELL"; }
inline std::string statusStr(OrderStatus s) {
    switch (s) {
        case OrderStatus::New:             return "NEW";
        case OrderStatus::PartiallyFilled: return "PARTIAL";
        case OrderStatus::Filled:          return "FILLED";
        case OrderStatus::Cancelled:       return "CANCELLED";
        case OrderStatus::Rejected:        return "REJECTED";
    }
    return "UNKNOWN";
}

inline Timestamp now() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::high_resolution_clock::now().time_since_epoch()
    );
}
