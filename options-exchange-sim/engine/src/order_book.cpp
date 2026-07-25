#include "engine/order_book.hpp"

#include <utility>

namespace engine {

OrderBook::OrderBook(std::string symbol) : symbol_(std::move(symbol)) {}

const std::string& OrderBook::symbol() const noexcept { return symbol_; }

std::size_t OrderBook::order_count() const noexcept { return order_count_; }

void OrderBook::add_order(const Order& /*order*/) { ++order_count_; }

}  // namespace engine
