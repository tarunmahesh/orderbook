#pragma once
#include "Types.h"
#include "Order.h"
#include <string>
#include <unordered_map>
#include <stdexcept>
#include <sstream>

// Minimal FIX-like tag=value parser
// Example message: "35=D|49=CLIENT1|55=AAPL|54=1|38=100|44=15000|40=2|"
// Tags: 35=MsgType(D=NewOrder,F=Cancel,G=Modify), 49=SenderID,
//       55=Symbol, 54=Side(1=Buy,2=Sell), 38=Qty, 44=Price(cents),
//       40=OrdType(1=Market,2=Limit,3=IOC,4=FOK), 41=OrigOrderId, 37=OrderId

struct FixMessage {
    std::string msgType;   // D, F, G
    std::string senderId;
    std::string symbol;
    Side        side = Side::Buy;
    OrderType   ordType = OrderType::Limit;
    Price       price = 0;
    Quantity    qty   = 0;
    OrderId     origOrderId = 0;  // for cancel/modify

    std::unordered_map<std::string, std::string> fields;
};

class FixParser {
public:
    static FixMessage parse(const std::string& raw, char delim = '|') {
        FixMessage msg;
        std::unordered_map<std::string, std::string> fields;

        std::stringstream ss(raw);
        std::string token;
        while (std::getline(ss, token, delim)) {
            if (token.empty()) continue;
            auto eq = token.find('=');
            if (eq == std::string::npos) continue;
            fields[token.substr(0, eq)] = token.substr(eq + 1);
        }

        msg.fields = fields;

        auto get = [&](const std::string& tag, bool required = true) -> std::string {
            auto it = fields.find(tag);
            if (it == fields.end()) {
                if (required) throw std::runtime_error("Missing FIX tag: " + tag);
                return "";
            }
            return it->second;
        };

        msg.msgType  = get("35");
        msg.senderId = get("49", false);
        msg.symbol   = get("55", msg.msgType != "F");

        if (msg.msgType == "D" || msg.msgType == "G") {
            std::string sideStr = get("54");
            msg.side = (sideStr == "1") ? Side::Buy : Side::Sell;

            std::string ordTypeStr = get("40");
            if      (ordTypeStr == "1") msg.ordType = OrderType::Market;
            else if (ordTypeStr == "2") msg.ordType = OrderType::Limit;
            else if (ordTypeStr == "3") msg.ordType = OrderType::IOC;
            else if (ordTypeStr == "4") msg.ordType = OrderType::FOK;
            else throw std::runtime_error("Unknown OrdType: " + ordTypeStr);

            msg.qty   = static_cast<Quantity>(std::stoul(get("38")));
            std::string priceStr = get("44", false);
            if (!priceStr.empty()) msg.price = static_cast<Price>(std::stol(priceStr));
        }

        if (msg.msgType == "F" || msg.msgType == "G") {
            std::string oid = get("41", false);
            if (!oid.empty()) msg.origOrderId = std::stoull(oid);
        }

        return msg;
    }

    static std::string buildNewOrder(const std::string& sender, const std::string& symbol,
                                     Side side, OrderType type, Price price, Quantity qty) {
        std::string s = "35=D|";
        s += "49=" + sender + "|";
        s += "55=" + symbol + "|";
        s += "54=" + std::string(side == Side::Buy ? "1" : "2") + "|";
        s += "38=" + std::to_string(qty) + "|";
        s += "44=" + std::to_string(price) + "|";
        std::string ot = "2";
        if (type == OrderType::Market) ot = "1";
        else if (type == OrderType::IOC) ot = "3";
        else if (type == OrderType::FOK) ot = "4";
        s += "40=" + ot + "|";
        return s;
    }
};
