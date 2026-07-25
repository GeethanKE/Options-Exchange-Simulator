#pragma once

#include <cstdint>
#include <string>

namespace engine {

enum class Side { Buy, Sell };

struct Order {
    std::uint64_t id;
    Side side;
    double price;
    double quantity;
};

// Minimal placeholder order book. Real matching logic to be filled in;
// this exists to prove out the library/test/CI wiring end to end.
class OrderBook {
public:
    explicit OrderBook(std::string symbol);

    const std::string& symbol() const noexcept;
    std::size_t order_count() const noexcept;

    void add_order(const Order& order);

private:
    std::string symbol_;
    std::size_t order_count_ = 0;
};

}  // namespace engine
