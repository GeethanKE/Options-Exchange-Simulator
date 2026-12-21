#include "engine/order_book.hpp"
#include "engine/spsc_ring.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory_resource>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <tuple>
#include <vector>

namespace {
using namespace engine;
using Clock = std::chrono::steady_clock;
enum class Kind { Add, Cancel, Amend, Market };
struct Message {
    Kind kind;
    Side side;
    Price price;
    Quantity qty;
    OrderId id;
};

Price level(int slot) { return slot % 2 ? 10010 + slot / 2 : 9990 - slot / 2; }
Side maker(int slot) { return slot % 2 ? Side::Sell : Side::Buy; }

// One order per seeded level. Rotate through all levels, then trade a fresh
// two-order FIFO inside the spread. IDs include every market submission.
std::vector<Message> generate(int depth, int rounds) {
    std::vector<Message> tape;
    std::vector<OrderId> live(2 * depth);
    OrderId id = 0;
    for (auto& entry : live) entry = ++id;
    for (int i = 0; i < rounds; ++i) {
        const int slot = (i * 73) % (2 * depth);
        const auto side = maker(slot);
        const Price p = side == Side::Buy ? 9999 : 10001;
        tape.push_back({Kind::Cancel, side, 0, 0, live[slot]});
        tape.push_back({Kind::Add, side, level(slot), 20, live[slot] = ++id});
        const auto a = ++id;
        const auto b = ++id;
        tape.push_back({Kind::Add, side, p, 10, a});
        tape.push_back({Kind::Add, side, p, 10, b});
        const bool grow = (i / 2) % 2;
        tape.push_back({Kind::Amend, side, p, grow ? 12 : 8, a});
        tape.push_back({Kind::Market, maker(slot ^ 1), 0, 13, ++id});
        tape.push_back({Kind::Cancel, side, 0, 0, grow ? a : b});
    }
    return tape;
}

bool apply(OrderBook& book, const Message& m) {
    switch (m.kind) {
        case Kind::Add: {
            const auto r = book.add_limit_order(m.side, m.price, m.qty);
            return r.order_id == m.id && r.resting && r.remaining_quantity == m.qty;
        }
        case Kind::Cancel: return book.cancel_order(m.id);
        case Kind::Amend: {
            const auto r = book.modify_order(m.id, m.price, m.qty);
            return r && r->resting && r->remaining_quantity == m.qty;
        }
        case Kind::Market: {
            const auto r = book.add_market_order(m.side, m.qty);
            return r.order_id == m.id && r.filled_quantity == m.qty;
        }
    }
    return false;
}

struct Mode { const char* name; bool queue; bool pool; };
constexpr Mode modes[] = {{"direct",false,false}, {"pooled",false,true},
                          {"queue",true,false}, {"queue_pool",true,true}};
struct Result {
    std::vector<Fill> fills;
    long long rate;
    long long p99;
};

Result run(Mode mode, int depth, const std::vector<Message>& tape) {
    std::pmr::unsynchronized_pool_resource pool;
    OrderBook book("SIM", mode.pool ? &pool : std::pmr::new_delete_resource());
    for (int i = 0; i < 2 * depth; ++i)
        book.add_limit_order(maker(i), level(i), 20);

    std::vector<Fill> fills;
    fills.reserve(tape.size() / 7 * 2);
    book.set_trade_callback([&](const Fill& f) { fills.push_back(f); });
    std::vector<long long> latency(tape.size());
    bool ok = true;
    auto process = [&](size_t i, const Message& m, Clock::time_point start) {
        ok &= apply(book, m);
        latency[i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - start).count();
    };
    struct Item { Message msg; Clock::time_point enqueued; };
    replay::SpscRing<Item, 64> ring;
    auto begin = Clock::now();
    if (mode.queue) {
        // One writer owns the book. The producer only reads the tape.
        std::thread producer([&] {
            for (const auto& m : tape) {
                Item item{m, Clock::now()};
                while (!ring.try_push(item)) {}
            }
        });
        for (size_t i = 0; i < tape.size(); ++i) {
            Item item;
            while (!ring.try_pop(item)) {}
            process(i, item.msg, item.enqueued);
        }
        producer.join();
    } else {
        for (size_t i = 0; i < tape.size(); ++i) process(i, tape[i], Clock::now());
    }
    double seconds = std::chrono::duration<double>(Clock::now() - begin).count();
    for (int i = 0; i < 2 * depth; ++i)
        ok &= book.quantity_at(maker(i), level(i)) == 20;
    if (!ok || book.order_count() != size_t(2 * depth) || fills.size() != tape.size()/7*2)
        throw std::runtime_error("unexpected execution or final depth");
    std::sort(latency.begin(), latency.end());
    return {std::move(fills), static_cast<long long>(tape.size() / seconds),
            latency[(99 * latency.size() - 1) / 100]};
}

void verify(const Result& ref, const Result& other) {
    auto fields = [](const Fill& f) {
        return std::tie(f.maker_order_id, f.taker_order_id, f.price, f.quantity,
                        f.taker_side, f.sequence);
    };
    if (!std::equal(ref.fills.begin(), ref.fills.end(), other.fills.begin(), other.fills.end(),
                    [&](const Fill& a, const Fill& b) { return fields(a) == fields(b); }))
        throw std::runtime_error("ordered fills differ");
}
} // namespace

int main(int argc, char** argv) {
    const bool check = argc == 2 && std::string_view(argv[1]) == "--check";
    if (!check) std::cout << "depth,mode,run,messages,fills,messages_s,p99_ns\n";
    for (int depth : {1, 64, 1024}) {
        const auto tape = generate(depth, check ? 4096 : 50000);
        const auto reference = run(modes[0], depth, tape);
        for (const auto& mode : modes) verify(reference, run(mode, depth, tape));
        if (check) continue;
        for (int trial = 1; trial <= 5; ++trial) {
            for (int j = 0; j < 4; ++j) {
                const auto mode = modes[(trial + j) % 4];
                const auto result = run(mode, depth, tape);
                verify(reference, result);
                std::cout << depth << ',' << mode.name << ',' << trial << ',' << tape.size()
                          << ',' << result.fills.size() << ',' << result.rate << ',' << result.p99 << '\n';
            }
        }
    }
}
