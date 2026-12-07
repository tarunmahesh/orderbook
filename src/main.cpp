#include "../include/Exchange.h"
#include <iostream>
#include <sstream>
#include <random>
#include <thread>
#include <chrono>
#include <iomanip>

// ---------------------------------------------------------------------------
// Stress test: flood the engine with random orders
// ---------------------------------------------------------------------------
void runStressTest(Exchange& ex, const std::string& sym, int nOrders = 50000) {
    ex.printTrades = false;
    std::cout << "\n=== Stress Test: " << nOrders << " orders on " << sym << " ===\n";

    std::mt19937 rng(42);
    std::uniform_int_distribution<> priceDist(9900, 10100);  // $99.00 - $101.00
    std::uniform_int_distribution<> qtyDist(1, 500);
    std::uniform_int_distribution<> sideDist(0, 1);
    std::uniform_int_distribution<> typeDist(0, 2);  // limit, ioc, market

    std::vector<OrderId> activeIds;
    activeIds.reserve(nOrders);

    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < nOrders; ++i) {
        Side s      = sideDist(rng) ? Side::Buy : Side::Sell;
        Price px    = priceDist(rng);
        Quantity q  = qtyDist(rng);
        int t       = typeDist(rng);

        OrderType type;
        if      (t == 0) { type = OrderType::Limit;  }
        else if (t == 1) { type = OrderType::IOC;    }
        else             { type = OrderType::Market; px = 0; }

        OrderId id = ex.newOrder(sym, s, type, px, q);
        if (id > 0 && type == OrderType::Limit) activeIds.push_back(id);

        // Randomly cancel 10% of resting orders
        if (!activeIds.empty() && (i % 10 == 0)) {
            size_t idx = rng() % activeIds.size();
            ex.cancel(sym, activeIds[idx]);
            activeIds[idx] = activeIds.back();
            activeIds.pop_back();
        }
    }

    auto end = std::chrono::high_resolution_clock::now();
    double ms = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count() / 1000.0;
    double throughput = nOrders / (ms / 1000.0);

    auto& book = ex.getBook(sym);
    ex.printTrades = true;
    std::cout << std::fixed << std::setprecision(2)
              << "Completed in " << ms << " ms\n"
              << "Throughput: " << (uint64_t)throughput << " orders/sec\n"
              << "Trades executed: " << book.tradeCount() << "\n"
              << "Total volume: " << book.volume() << " shares\n"
              << "VWAP: $" << book.vwap() / 100.0 << "\n";
}

// ---------------------------------------------------------------------------
// Interactive CLI
// ---------------------------------------------------------------------------
void printHelp() {
    std::cout << R"(
Commands:
  buy   <sym> <price_cents> <qty>   Place limit buy
  sell  <sym> <price_cents> <qty>   Place limit sell
  mktbuy  <sym> <qty>               Market buy
  mktsell <sym> <qty>               Market sell
  ioc   <sym> <side> <price> <qty>  IOC order (side: buy/sell)
  fok   <sym> <side> <price> <qty>  FOK order
  cancel <sym> <order_id>           Cancel resting order
  book  <sym> [depth]               Print order book
  fix   <raw_fix_string>            Submit FIX message
  stress <sym> [n_orders]           Run stress test
  stats                             Print latency stats
  help                              This menu
  quit                              Exit
)";
}

void runCLI(Exchange& ex) {
    printHelp();
    std::string line;
    while (std::cout << "\n> " && std::getline(std::cin, line)) {
        if (line.empty()) continue;
        std::istringstream iss(line);
        std::string cmd;
        iss >> cmd;

        try {
            if (cmd == "quit" || cmd == "q") break;

            else if (cmd == "help") printHelp();

            else if (cmd == "buy" || cmd == "sell") {
                std::string sym; Price px; Quantity qty;
                iss >> sym >> px >> qty;
                Side s = (cmd == "buy") ? Side::Buy : Side::Sell;
                OrderId id = ex.newOrder(sym, s, OrderType::Limit, px, qty);
                std::cout << "Order placed: id=" << id << "\n";
            }

            else if (cmd == "mktbuy" || cmd == "mktsell") {
                std::string sym; Quantity qty;
                iss >> sym >> qty;
                Side s = (cmd == "mktbuy") ? Side::Buy : Side::Sell;
                OrderId id = ex.newOrder(sym, s, OrderType::Market, 0, qty);
                std::cout << "Market order: id=" << id << "\n";
            }

            else if (cmd == "ioc" || cmd == "fok") {
                std::string sym, sideStr; Price px; Quantity qty;
                iss >> sym >> sideStr >> px >> qty;
                Side s = (sideStr == "buy") ? Side::Buy : Side::Sell;
                OrderType t = (cmd == "ioc") ? OrderType::IOC : OrderType::FOK;
                OrderId id = ex.newOrder(sym, s, t, px, qty);
                std::cout << "Order id=" << id << "\n";
            }

            else if (cmd == "cancel") {
                std::string sym; OrderId id;
                iss >> sym >> id;
                bool ok = ex.cancel(sym, id);
                std::cout << (ok ? "Cancelled.\n" : "Cancel failed (not found or inactive).\n");
            }

            else if (cmd == "book") {
                std::string sym; int depth = 5;
                iss >> sym;
                if (!(iss >> depth)) depth = 5;
                ex.printBook(sym, depth);
            }

            else if (cmd == "fix") {
                std::string raw; std::getline(iss, raw);
                if (!raw.empty() && raw[0] == ' ') raw = raw.substr(1);
                OrderId id = ex.submitFix(raw);
                if (id) std::cout << "FIX order placed: id=" << id << "\n";
            }

            else if (cmd == "stress") {
                std::string sym; int n = 50000;
                iss >> sym;
                if (!(iss >> n)) n = 50000;
                runStressTest(ex, sym, n);
            }

            else if (cmd == "stats") ex.printStats();

            else std::cout << "Unknown command. Type 'help'.\n";

        } catch (const std::exception& e) {
            std::cout << "Error: " << e.what() << "\n";
        }
    }
}

// ---------------------------------------------------------------------------
// Demo: show a realistic order sequence
// ---------------------------------------------------------------------------
void runDemo(Exchange& ex, const std::string& sym) {
    std::cout << "\n=== Demo: " << sym << " ===\n\n";

    // Build a realistic book
    std::cout << "Building initial book...\n";
    ex.newOrder(sym, Side::Sell, OrderType::Limit, 10050, 200);
    ex.newOrder(sym, Side::Sell, OrderType::Limit, 10025, 150);
    ex.newOrder(sym, Side::Sell, OrderType::Limit, 10010, 100);
    ex.newOrder(sym, Side::Sell, OrderType::Limit, 10005, 75);

    ex.newOrder(sym, Side::Buy,  OrderType::Limit,  9995, 80);
    ex.newOrder(sym, Side::Buy,  OrderType::Limit,  9985, 120);
    ex.newOrder(sym, Side::Buy,  OrderType::Limit,  9970, 200);
    ex.newOrder(sym, Side::Buy,  OrderType::Limit,  9950, 300);

    ex.printBook(sym, 5);

    std::cout << "\nPlacing crossing limit buy (should match)...\n";
    ex.newOrder(sym, Side::Buy, OrderType::Limit, 10015, 180);
    ex.printBook(sym, 5);

    std::cout << "\nPlacing market sell...\n";
    ex.newOrder(sym, Side::Sell, OrderType::Market, 0, 50);

    std::cout << "\nPlacing IOC buy that partially fills...\n";
    ex.newOrder(sym, Side::Buy, OrderType::IOC, 10025, 300);

    std::cout << "\nFinal book:\n";
    ex.printBook(sym, 5);
}

int main() {
    Exchange ex;
    ex.addSymbol("AAPL");
    ex.addSymbol("MSFT");
    ex.addSymbol("NVDA");

    std::cout << "Lock-Free Order Book + Matching Engine\n";
    std::cout << "Symbols: AAPL, MSFT, NVDA\n";
    std::cout << "Prices in cents (e.g. 15000 = $150.00)\n";

    runDemo(ex, "AAPL");

    std::cout << "\n--- Running quick stress test (NVDA, 10000 orders) ---\n";
    runStressTest(ex, "NVDA", 10000);

    ex.printStats();

    std::cout << "\nEntering interactive mode...\n";
    runCLI(ex);

    return 0;
}
