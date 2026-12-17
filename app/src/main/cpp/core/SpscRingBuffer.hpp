#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <type_traits>

namespace neon {

/// Lock-free Single-Producer Single-Consumer ring buffer with fixed power-of-2 capacity.
/// Zero heap allocations after construction; safe across Oboe audio and render/DSP threads.
template <typename T, std::size_t CapacityPow2>
class SpscRingBuffer {
    static_assert(std::is_trivially_copyable_v<T>, "SpscRingBuffer requires trivially copyable T");
    static_assert(CapacityPow2 >= 2 && (CapacityPow2 & (CapacityPow2 - 1)) == 0,
                  "CapacityPow2 must be a power of 2 >= 2");

public:
    static constexpr std::size_t kCapacity = CapacityPow2;
    static constexpr std::size_t kMask = CapacityPow2 - 1;

    SpscRingBuffer() noexcept = default;

    static constexpr std::size_t capacity() noexcept { return CapacityPow2; }

    /// Returns true if the buffer currently has no items to read.
    bool empty() const noexcept {
        return writeIndex_.load(std::memory_order_acquire) ==
               readIndex_.load(std::memory_order_acquire);
    }

    /// Returns true if the buffer is currently full.
    bool full() const noexcept {
        const std::size_t w = writeIndex_.load(std::memory_order_acquire);
        const std::size_t r = readIndex_.load(std::memory_order_acquire);
        return (w - r) >= CapacityPow2;
    }

    /// Returns number of items currently available to read (consumer side).
    std::size_t availableRead() const noexcept {
        const std::size_t w = writeIndex_.load(std::memory_order_acquire);
        const std::size_t r = readIndex_.load(std::memory_order_relaxed);
        return w - r;
    }

    /// Returns free slots available to write (producer side).
    std::size_t availableWrite() const noexcept {
        const std::size_t w = writeIndex_.load(std::memory_order_relaxed);
        const std::size_t r = readIndex_.load(std::memory_order_acquire);
        return CapacityPow2 - (w - r);
    }

    /// Pushes one element; returns false if full.
    bool push(const T& item) noexcept {
        const std::size_t w = writeIndex_.load(std::memory_order_relaxed);
        const std::size_t r = readIndex_.load(std::memory_order_acquire);
        if ((w - r) >= CapacityPow2) {
            return false;
        }
        buffer_[w & kMask] = item;
        writeIndex_.store(w + 1, std::memory_order_release);
        return true;
    }

    /// Pushes up to `count` elements; returns actual number written.
    std::size_t pushBatch(const T* items, std::size_t count) noexcept {
        if (!items || count == 0) {
            return 0;
        }
        const std::size_t w = writeIndex_.load(std::memory_order_relaxed);
        const std::size_t r = readIndex_.load(std::memory_order_acquire);
        const std::size_t freeSlots = CapacityPow2 - (w - r);
        const std::size_t toWrite = (count < freeSlots) ? count : freeSlots;
        if (toWrite == 0) {
            return 0;
        }

        const std::size_t firstIdx = w & kMask;
        const std::size_t firstChunk = std::min(toWrite, CapacityPow2 - firstIdx);
        std::memcpy(&buffer_[firstIdx], items, firstChunk * sizeof(T));
        const std::size_t secondChunk = toWrite - firstChunk;
        if (secondChunk > 0) {
            std::memcpy(&buffer_[0], items + firstChunk, secondChunk * sizeof(T));
        }

        writeIndex_.store(w + toWrite, std::memory_order_release);
        return toWrite;
    }

    /// Pops one element; returns false if empty.
    bool pop(T& out) noexcept {
        const std::size_t r = readIndex_.load(std::memory_order_relaxed);
        const std::size_t w = writeIndex_.load(std::memory_order_acquire);
        if (r == w) {
            return false;
        }
        out = buffer_[r & kMask];
        readIndex_.store(r + 1, std::memory_order_release);
        return true;
    }

    /// Pops up to `count` elements; returns actual number read.
    std::size_t popBatch(T* out, std::size_t count) noexcept {
        if (!out || count == 0) {
            return 0;
        }
        const std::size_t r = readIndex_.load(std::memory_order_relaxed);
        const std::size_t w = writeIndex_.load(std::memory_order_acquire);
        const std::size_t avail = w - r;
        const std::size_t toRead = (count < avail) ? count : avail;
        if (toRead == 0) {
            return 0;
        }

        const std::size_t firstIdx = r & kMask;
        const std::size_t firstChunk = std::min(toRead, CapacityPow2 - firstIdx);
        std::memcpy(out, &buffer_[firstIdx], firstChunk * sizeof(T));
        const std::size_t secondChunk = toRead - firstChunk;
        if (secondChunk > 0) {
            std::memcpy(out + firstChunk, &buffer_[0], secondChunk * sizeof(T));
        }

        readIndex_.store(r + toRead, std::memory_order_release);
        return toRead;
    }

    /// Discards all buffered items (call only when producer/consumer are quiesced).
    void clear() noexcept {
        readIndex_.store(0, std::memory_order_relaxed);
        writeIndex_.store(0, std::memory_order_relaxed);
    }

private:
    alignas(64) std::atomic<std::size_t> writeIndex_{0};
    alignas(64) std::atomic<std::size_t> readIndex_{0};
    std::array<T, CapacityPow2> buffer_{};
};

}  // namespace neon
