#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

namespace replay {

/**
 * @brief A bounded single-producer single-consumer lock-free FIFO ring buffer.
 *
 * Thread ownership:
 * - try_push() must be called by exactly one producer thread.
 * - try_pop() must be called by exactly one consumer thread.
 *
 * Handoff:
 * - The producer publishes data via release stores to write_index_.
 * - The consumer observes data via acquire loads of write_index_.
 * - The consumer publishes consumption via release stores to read_index_.
 * - The producer observes consumption via acquire loads of read_index_.
 *
 * @tparam T Element type; must be trivially copyable and default constructible.
 * @tparam N Usable capacity; must be >= 1. Internal storage is N + 1 elements.
 */
template <typename T, std::size_t N>
class SpscRing {
    static_assert(N >= 1, "Capacity N must be at least 1");
    static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");
    static_assert(std::is_default_constructible_v<T>, "T must be default constructible");

    static constexpr std::size_t kCapacity = N + 1;

    alignas(64) std::atomic<std::size_t> write_index_{0};
    alignas(64) std::atomic<std::size_t> read_index_{0};
    std::array<T, kCapacity> buffer_{};

public:
    constexpr SpscRing() = default;

    SpscRing(const SpscRing&) = delete;
    SpscRing& operator=(const SpscRing&) = delete;
    SpscRing(SpscRing&&) = delete;
    SpscRing& operator=(SpscRing&&) = delete;

    /**
     * @brief Pushes a value if space is available.
     * @param value Value to copy into the ring.
     * @return true if pushed, false if full.
     */
    bool try_push(const T& value) noexcept {
        const std::size_t write = write_index_.load(std::memory_order_relaxed);
        const std::size_t read = read_index_.load(std::memory_order_acquire);
        const std::size_t next = (write + 1) % kCapacity;

        if (next == read) {
            return false;
        }

        buffer_[write] = value;
        write_index_.store(next, std::memory_order_release);
        return true;
    }

    /**
     * @brief Pops a value if one is available.
     * @param out Reference to receive the popped value.
     * @return true if popped, false if empty.
     */
    bool try_pop(T& out) noexcept {
        const std::size_t read = read_index_.load(std::memory_order_relaxed);
        const std::size_t write = write_index_.load(std::memory_order_acquire);

        if (read == write) {
            return false;
        }

        out = buffer_[read];
        const std::size_t next = (read + 1) % kCapacity;
        read_index_.store(next, std::memory_order_release);
        return true;
    }
};

} // namespace replay
