#pragma once

#include <chrono>
#include <future>

namespace knockthru {

// True when `job` has a result to take, so get() returns without waiting.
template <typename T> bool ready(const std::future<T>& job) {
    return job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

} // namespace knockthru
