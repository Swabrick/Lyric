#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lyric::core {

/// A fixed-capacity, single-producer/single-consumer, lock-free ring buffer.
///
/// This exists for real-time audio: the producer (the decode thread) and
/// the consumer (the audio output callback) must never block each other,
/// because an audio callback that stalls causes audible clicks and
/// dropouts. push() and pop() use only std::atomic - no mutex - so neither
/// side ever waits on the other.
///
/// IMPORTANT: only ONE thread may call push(), and only ONE (possibly
/// different) thread may call pop(). Calling push() from two threads at
/// once, or pop() from two threads at once, is undefined behavior - this
/// class is SPSC (single-producer, single-consumer), not general-purpose.
template <typename T>
class RingBuffer {
public:
    /// capacity is rounded up to at least 2, so there's always one spare
    /// slot to distinguish "empty" from "full" without a separate counter.
    explicit RingBuffer(std::size_t capacity)
        : buffer_(capacity < 2 ? 2 : capacity), capacity_(buffer_.size()) {}

    /// Attempts to push one item. Returns false (without writing anything)
    /// if the buffer is currently full - the caller decides what to do
    /// (e.g. wait and retry, or drop the sample and log an underrun).
    bool push(const T& value) {
        const std::size_t writeIdx = writeIndex_.load(std::memory_order_relaxed);
        const std::size_t nextWriteIdx = advance(writeIdx);

        if (nextWriteIdx == readIndex_.load(std::memory_order_acquire)) {
            return false; // buffer full
        }

        buffer_[writeIdx] = value;
        writeIndex_.store(nextWriteIdx, std::memory_order_release);
        return true;
    }

    /// Attempts to pop one item into `out`. Returns false (leaving `out`
    /// untouched) if the buffer is currently empty.
    bool pop(T& out) {
        const std::size_t readIdx = readIndex_.load(std::memory_order_relaxed);

        if (readIdx == writeIndex_.load(std::memory_order_acquire)) {
            return false; // buffer empty
        }

        out = buffer_[readIdx];
        readIndex_.store(advance(readIdx), std::memory_order_release);
        // Only the (single) consumer writes this, so a plain load+store is enough.
        poppedTotal_.store(poppedTotal_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
        return true;
    }

    /// Pushes up to `count` items in ONE step (one release store, however many items) and returns how many fit.
    /// Much cheaper than calling push() per item: one atomic pair instead of one per sample, and plain copies
    /// for the data. Same single-producer rule as push().
    std::size_t pushMany(const T* data, std::size_t count) {
        const std::size_t writeIdx = writeIndex_.load(std::memory_order_relaxed);
        const std::size_t readIdx = readIndex_.load(std::memory_order_acquire);
        const std::size_t freeSlots = (readIdx > writeIdx ? readIdx - writeIdx : capacity_ - writeIdx + readIdx) - 1;
        const std::size_t n = std::min(count, freeSlots);
        if (n == 0) {
            return 0;
        }
        const std::size_t firstPart = std::min(n, capacity_ - writeIdx);
        std::copy(data, data + firstPart, buffer_.begin() + static_cast<std::ptrdiff_t>(writeIdx));
        std::copy(data + firstPart, data + n, buffer_.begin());
        const std::size_t next = writeIdx + n;
        writeIndex_.store(next >= capacity_ ? next - capacity_ : next, std::memory_order_release);
        return n;
    }

    /// Pops up to `count` items in one step; returns how many were there. Same single-consumer rule as pop().
    std::size_t popMany(T* out, std::size_t count) {
        const std::size_t readIdx = readIndex_.load(std::memory_order_relaxed);
        const std::size_t writeIdx = writeIndex_.load(std::memory_order_acquire);
        const std::size_t available = writeIdx >= readIdx ? writeIdx - readIdx : capacity_ - readIdx + writeIdx;
        const std::size_t n = std::min(count, available);
        if (n == 0) {
            return 0;
        }
        const std::size_t firstPart = std::min(n, capacity_ - readIdx);
        std::copy(buffer_.begin() + static_cast<std::ptrdiff_t>(readIdx),
                  buffer_.begin() + static_cast<std::ptrdiff_t>(readIdx + firstPart), out);
        std::copy(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(n - firstPart), out + firstPart);
        const std::size_t next = readIdx + n;
        readIndex_.store(next >= capacity_ ? next - capacity_ : next, std::memory_order_release);
        poppedTotal_.store(poppedTotal_.load(std::memory_order_relaxed) + n, std::memory_order_release);
        return n;
    }

    /// How many items have EVER been popped. Unlike size() this is one
    /// atomic number that only ever increases, so another thread can read it
    /// and get a consistent answer: "how much has the consumer taken so far".
    /// (Working that out from "pushed minus size()" instead reads two values at
    /// different instants and can briefly go backwards.)
    std::uint64_t totalPopped() const { return poppedTotal_.load(std::memory_order_acquire); }

    /// Number of items currently available to pop. Exact when called from
    /// the consumer thread; may be slightly stale (but never unsafe) if
    /// called from any other thread, since the indices can move under it.
    std::size_t size() const {
        const std::size_t w = writeIndex_.load(std::memory_order_acquire);
        const std::size_t r = readIndex_.load(std::memory_order_acquire);
        return (w >= r) ? (w - r) : (capacity_ - r + w);
    }

    std::size_t capacity() const { return capacity_; }

    bool empty() const { return size() == 0; }
    bool full() const { return size() == capacity_ - 1; }

private:
    // A compare instead of a modulo: an integer division on every sample was the single most expensive thing
    // in the producer and consumer loops.
    std::size_t advance(std::size_t index) const {
        const std::size_t next = index + 1;
        return next == capacity_ ? 0 : next;
    }

    std::vector<T> buffer_;
    const std::size_t capacity_;
    std::atomic<std::uint64_t> poppedTotal_{0};

    std::atomic<std::size_t> writeIndex_{0};
    std::atomic<std::size_t> readIndex_{0};
};

} // namespace lyric::core
