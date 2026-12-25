#pragma once

#define XR_NO_PROTOTYPES
#include "openxr/openxr.h"
#include "OpenXRDiagnostics.hpp"

#include <array>
#include <mutex>

namespace FingerSaberTracking {
    struct Extensions {
        bool hands = false;
        bool interaction = false;
        bool source = false;
        friend constexpr bool operator==(const Extensions&, const Extensions&) = default;
    };

    struct HandSample {
        bool tracked = false;
        bool pinch = false;
        std::array<XrHandJointLocationEXT, XR_HAND_JOINT_COUNT_EXT> joints{};
        bool suppressControllerFallback = false;
    };

    struct TrackingSample {
        // Ready means the backend works, even when neither hand is visible.
        bool ready = false;
        std::array<HandSample, 2> hands{};
        // Captured with joints under the tracking mutex. Lifecycle callbacks
        // own this handle; a Unity input-provider query must not clear it.
        XrSession session = XR_NULL_HANDLE;
    };

    constexpr bool ValidJoint(XrSpaceLocationFlags flags) {
        constexpr auto required = XR_SPACE_LOCATION_POSITION_VALID_BIT |
            XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
        return (flags & required) == required;
    }

    enum class ControllerPose { Native, Hand, Disconnected };

    inline ControllerPose ResolveControllerPose(const TrackingSample& sample, bool right, int joint) {
        if (!sample.ready) return ControllerPose::Native;
        const auto& hand = sample.hands[right ? 1 : 0];
        if (hand.tracked && ValidJoint(hand.joints[joint].locationFlags)) return ControllerPose::Hand;
        return hand.tracked || hand.suppressControllerFallback
            ? ControllerPose::Disconnected : ControllerPose::Native;
    }

    // OpenXR is right handed; Unity is left handed.
    constexpr XrPosef UnityPose(XrPosef pose) {
        return {{-pose.orientation.x, -pose.orientation.y, pose.orientation.z, pose.orientation.w},
                {pose.position.x, pose.position.y, -pose.position.z}};
    }

    // No Unity or Oculus objects are touched here. xrWaitFrame can run on a
    // render thread, while sampling and rendering run on Unity's main thread.
    class OpenXRHandTracking {
    public:
        void SetInstance(XrInstance instance, PFN_xrGetInstanceProcAddr resolver, Extensions extensions);
        void SetSession(XrSession session);
        void SetFrameTime(XrSession session, XrTime time);
        void EndSession(XrSession session);
        void DestroySession(XrSession session);
        void DestroyInstance(XrInstance instance);
        TrackingSample Sample(XrSpace appSpace);

    private:
        void ClearSession();
        bool CreateTrackers();
        template<class T> void Resolve(const char* name, T& function) {
            function = nullptr;
            const auto result = resolver_(instance_, name, reinterpret_cast<PFN_xrVoidFunction*>(&function));
            FSXR_LOG("joints resolve {} instance=0x{:x} result={} ({}) function=0x{:x}", name,
                Diagnostics::Address(instance_), Diagnostics::Result(result), (int)result, Diagnostics::Address(function));
            if (XR_FAILED(result)) function = nullptr;
        }

        std::mutex mutex_;
        XrInstance instance_ = XR_NULL_HANDLE;
        XrSession session_ = XR_NULL_HANDLE;
        PFN_xrGetInstanceProcAddr resolver_ = nullptr;
        PFN_xrCreateHandTrackerEXT create_ = nullptr;
        PFN_xrDestroyHandTrackerEXT destroy_ = nullptr;
        PFN_xrLocateHandJointsEXT locate_ = nullptr;
        Extensions extensions_{};
        std::array<XrHandTrackerEXT, 2> trackers_{};
        XrTime displayTime_ = 0;
        bool attempted_ = false;
    };

    OpenXRHandTracking& NativeHands();
    void InstallOpenXRHooks();
    TrackingSample SampleOpenXRHands();
}
