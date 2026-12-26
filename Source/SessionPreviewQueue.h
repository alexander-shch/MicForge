#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace turdpolish
{

/**
    Preallocated single-producer/single-consumer queue for private preview audio.

    The processor audio thread is the sole writer. The standalone playback-device
    callback is the sole reader. A full queue drops the newest frames and a short
    read leaves the caller responsible for clearing its remaining output samples.
    Both operations are bounded and perform no allocation or locking.
*/
class SessionPreviewQueue
{
public:
    static constexpr std::size_t capacityFrames = 8192;

    /** Writes up to numFrames. Returns the number accepted. Null channels are zeroed. */
    std::size_t write (const float* left, const float* right, std::size_t numFrames) noexcept
    {
        const auto writeIndex = written.load (std::memory_order_relaxed);
        const auto readIndex = read.load (std::memory_order_acquire);
        const auto freeFrames = capacityFrames - static_cast<std::size_t> (writeIndex - readIndex);
        const auto accepted = (std::min) (numFrames, freeFrames);

        for (std::size_t i = 0; i < accepted; ++i)
        {
            auto& frame = frames[(writeIndex + i) & frameMask];
            frame.left = left != nullptr ? left[i] : 0.0f;
            frame.right = right != nullptr ? right[i] : frame.left;
        }

        written.store (writeIndex + accepted, std::memory_order_release);
        return accepted;
    }

    /** Discards frames already published when the flush is requested. */
    void requestFlush() noexcept
    {
        flushThrough.store (written.load (std::memory_order_acquire), std::memory_order_release);
    }

    /** Reads up to numFrames. Returns the available frame count, possibly zero. */
    std::size_t readFrames (float* left, float* right, std::size_t numFrames) noexcept
    {
        const auto readIndex = (std::max) (read.load (std::memory_order_relaxed),
                                          flushThrough.load (std::memory_order_acquire));
        const auto writeIndex = written.load (std::memory_order_acquire);
        const auto available = static_cast<std::size_t> (writeIndex - readIndex);
        const auto count = (std::min) (numFrames, available);

        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& frame = frames[(readIndex + i) & frameMask];
            if (left != nullptr) left[i] = frame.left;
            if (right != nullptr) right[i] = frame.right;
        }

        read.store (readIndex + count, std::memory_order_release);
        return count;
    }

private:
    struct Frame
    {
        float left = 0.0f;
        float right = 0.0f;
    };

    static constexpr std::size_t frameMask = capacityFrames - 1;
    static_assert ((capacityFrames & frameMask) == 0, "Queue capacity must be a power of two");

    std::array<Frame, capacityFrames> frames {};
    std::atomic<std::uint64_t> written { 0 };
    std::atomic<std::uint64_t> read { 0 };
    std::atomic<std::uint64_t> flushThrough { 0 };
};

} // namespace turdpolish
