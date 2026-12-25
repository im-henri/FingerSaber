#pragma once

// Compile out diagnostics (and the Paper dependency) for ordinary builds and
// the standalone native backend tests.
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
#include "logging.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>

namespace FingerSaberTracking::Diagnostics {
    template<class T> uint64_t Address(T value) {
        return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(value));
    }

    inline const char* Result(XrResult result) {
        switch (result) {
#define FSXR_RESULT(name) case name: return #name
            FSXR_RESULT(XR_SUCCESS);
            FSXR_RESULT(XR_SESSION_NOT_FOCUSED);
            FSXR_RESULT(XR_ERROR_VALIDATION_FAILURE);
            FSXR_RESULT(XR_ERROR_RUNTIME_FAILURE);
            FSXR_RESULT(XR_ERROR_FUNCTION_UNSUPPORTED);
            FSXR_RESULT(XR_ERROR_FEATURE_UNSUPPORTED);
            FSXR_RESULT(XR_ERROR_EXTENSION_NOT_PRESENT);
            FSXR_RESULT(XR_ERROR_HANDLE_INVALID);
            FSXR_RESULT(XR_ERROR_INSTANCE_LOST);
            FSXR_RESULT(XR_ERROR_SESSION_LOST);
            FSXR_RESULT(XR_ERROR_SESSION_NOT_RUNNING);
            FSXR_RESULT(XR_ERROR_TIME_INVALID);
            FSXR_RESULT(XR_ERROR_PATH_UNSUPPORTED);
            FSXR_RESULT(XR_ERROR_ACTION_TYPE_MISMATCH);
            FSXR_RESULT(XR_ERROR_ACTIONSET_NOT_ATTACHED);
            FSXR_RESULT(XR_ERROR_ACTIONSETS_ALREADY_ATTACHED);
            FSXR_RESULT(XR_ERROR_PERMISSION_INSUFFICIENT);
#undef FSXR_RESULT
            default: return "XR_RESULT_OTHER";
        }
    }

    // Per call site: at most one sample every two seconds, then every ten.
    // Stop after 120 records; lifecycle/setup results are always recorded.
    // Atomic state also covers callbacks arriving from different XR threads.
    class SampleGate {
    public:
        bool Take() {
            const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            if (count_.load(std::memory_order_relaxed) >= 120) return false;
            auto next = next_.load(std::memory_order_relaxed);
            if (now < next) return false;
            const auto delay = count_.load(std::memory_order_relaxed) < 15 ? 2000 : 10000;
            if (!next_.compare_exchange_strong(next, now + delay, std::memory_order_relaxed)) return false;
            count_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
    private:
        std::atomic<int64_t> next_{0};
        std::atomic<unsigned> count_{0};
    };
}
#define FSXR_LOG(format, ...) INFO("[FSXR] " format __VA_OPT__(,) __VA_ARGS__)
#define FSXR_SAMPLE(format, ...) do { \
    static FingerSaberTracking::Diagnostics::SampleGate gate; \
    if (gate.Take()) FSXR_LOG(format __VA_OPT__(,) __VA_ARGS__); \
} while (false)
#else
#define FSXR_LOG(...) ((void)0)
#define FSXR_SAMPLE(...) ((void)0)
#endif
