#pragma once

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace turdpolish
{
// One audio reader per processor. Writers and ordinary readers run off the audio thread.
// The hazard protects a published object until the audio block has finished using it.
template <typename T>
class RealtimeSessionStore
{
public:
    class AudioRead
    {
    public:
        explicit AudioRead (const RealtimeSessionStore& owner) noexcept : store (owner)
        {
            do
            {
                value = store.audioValue.load();
                store.hazard.store (value);
            }
            while (value != store.audioValue.load());
        }
        ~AudioRead() { store.hazard.store (nullptr); }
        AudioRead (const AudioRead&) = delete;
        AudioRead& operator= (const AudioRead&) = delete;
        const T* get() const noexcept { return value; }
        const T* operator->() const noexcept { return value; }
        explicit operator bool() const noexcept { return value != nullptr; }
    private:
        const RealtimeSessionStore& store;
        const T* value = nullptr;
    };

    AudioRead readForAudio() const noexcept { return AudioRead (*this); }
    std::shared_ptr<const T> load() const { return std::atomic_load (&current); }

    void publish (std::shared_ptr<const T> next)
    {
        const std::lock_guard<std::mutex> lock (writer);
        auto previous = std::atomic_load (&current);
        if (previous != nullptr)
            retired.push_back (previous);
        std::atomic_store (&current, next);
        audioValue.store (next.get());
        collectLocked();
    }

    // Call on a non-audio thread after a publication, and again if readers were active.
    bool collect()
    {
        const std::lock_guard<std::mutex> lock (writer);
        collectLocked();
        return retired.empty();
    }

private:
    void collectLocked()
    {
        const auto* protectedValue = hazard.load();
        retired.erase (std::remove_if (retired.begin(), retired.end(),
            [protectedValue] (const auto& item) { return item.get() != protectedValue; }), retired.end());
    }

    static_assert (std::atomic<const T*>::is_always_lock_free, "Audio pointer must be lock-free");
    std::shared_ptr<const T> current;
    std::atomic<const T*> audioValue { nullptr };
    mutable std::atomic<const T*> hazard { nullptr };
    std::mutex writer;
    std::vector<std::shared_ptr<const T>> retired;
};
}
