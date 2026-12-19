#pragma once

#include <deque>
#include <optional>
#include <utility>

namespace Fluggegecheimen
{
    // Spreads breaking over frames: an explosion or a big fight can break dozens of objects at once, and each one
    // costs mesh cutting, new buffers and new Havok bodies. Main thread only.
    template <class Job>
    class BreakQueue
    {
    public:
        // limit: objects per frame, 0 = no limit
        void BeginFrame(int limit)
        {
            limit_ = limit;
            started_ = 0;
            broken_ = 0;
        }

        void Push(Job job) { jobs_.push_back(std::move(job)); }
        // Goes next: what a broken object held up, or a job whose mesh arrived when the frame was already full
        void PushFront(Job job) { jobs_.push_front(std::move(job)); }

        // The next job to start, or nothing when the queue is empty or the frame is full
        [[nodiscard]] std::optional<Job> TakeNext()
        {
            if (jobs_.empty() || IsFull(started_) || IsFull(broken_)) {
                return std::nullopt;
            }
            ++started_;
            std::optional<Job> job{ std::move(jobs_.front()) };
            jobs_.pop_front();
            return job;
        }

        // Asked right before an object is broken. Meshes read back from the GPU can arrive several at a time.
        [[nodiscard]] bool TryBreak()
        {
            if (IsFull(broken_)) {
                return false;
            }
            ++broken_;
            return true;
        }

        void                      Clear() { jobs_.clear(); }
        [[nodiscard]] std::size_t Size() const { return jobs_.size(); }

    private:
        [[nodiscard]] bool IsFull(int count) const { return limit_ > 0 && count >= limit_; }

        std::deque<Job> jobs_;
        int             limit_{ 0 };
        int             started_{ 0 };
        int             broken_{ 0 };
    };
}
