#include "OpenXRHandTracking.hpp"

#include <cmath>

namespace FingerSaberTracking {
    void OpenXRHandTracking::ClearSession() {
        for (auto& tracker : trackers_) {
            if (tracker && destroy_) {
                const auto result = destroy_(tracker);
                FSXR_LOG("destroy tracker=0x{:x} result={} ({})", Diagnostics::Address(tracker), Diagnostics::Result(result), (int)result);
            }
            tracker = XR_NULL_HANDLE;
        }
        session_ = XR_NULL_HANDLE;
        displayTime_ = 0;
        attempted_ = false;
    }

    void OpenXRHandTracking::SetInstance(XrInstance instance, PFN_xrGetInstanceProcAddr resolver, Extensions extensions) {
        std::lock_guard lock(mutex_);
        if (instance == instance_ && resolver == resolver_ && extensions == extensions_) return;
        FSXR_LOG("joints instance old=0x{:x} new=0x{:x} resolver=0x{:x} extensions tracking={} interaction={} source={}",
            Diagnostics::Address(instance_), Diagnostics::Address(instance), Diagnostics::Address(resolver),
            extensions.hands, extensions.interaction, extensions.source);
        ClearSession();
        instance_ = instance;
        resolver_ = resolver;
        extensions_ = extensions;
        create_ = nullptr;
        destroy_ = nullptr;
        locate_ = nullptr;
        if (instance_ && resolver_ && extensions_.hands) {
            Resolve("xrCreateHandTrackerEXT", create_);
            Resolve("xrDestroyHandTrackerEXT", destroy_);
            Resolve("xrLocateHandJointsEXT", locate_);
        }
    }

    void OpenXRHandTracking::SetSession(XrSession session) {
        std::lock_guard lock(mutex_);
        if (session == session_) return;
        FSXR_LOG("joints session old=0x{:x} new=0x{:x}", Diagnostics::Address(session_), Diagnostics::Address(session));
        ClearSession();
        session_ = session;
    }

    void OpenXRHandTracking::SetFrameTime(XrSession session, XrTime time) {
        std::lock_guard lock(mutex_);
        if (session == session_) displayTime_ = time;
        FSXR_SAMPLE("frame time incomingSession=0x{:x} trackingSession=0x{:x} accepted={} predicted={}",
            Diagnostics::Address(session), Diagnostics::Address(session_), session == session_, (int64_t)time);
    }

    void OpenXRHandTracking::EndSession(XrSession session) {
        std::lock_guard lock(mutex_);
        if (session == session_) {
            displayTime_ = 0;
        }
    }

    void OpenXRHandTracking::DestroySession(XrSession session) {
        std::lock_guard lock(mutex_);
        if (session == session_) ClearSession();
    }

    void OpenXRHandTracking::DestroyInstance(XrInstance instance) {
        std::lock_guard lock(mutex_);
        if (instance != instance_) return;
        ClearSession();
        instance_ = XR_NULL_HANDLE;
        resolver_ = nullptr;
        create_ = nullptr;
        destroy_ = nullptr;
        locate_ = nullptr;
        extensions_ = {};
    }

    bool OpenXRHandTracking::CreateTrackers() {
        if (trackers_[0] && trackers_[1]) return true;
        if (attempted_ || !instance_ || !session_ || !create_ || !destroy_ || !locate_) return false;
        attempted_ = true;
        XrHandTrackingDataSourceEXT optical = XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT;
        XrHandTrackingDataSourceInfoEXT source{XR_TYPE_HAND_TRACKING_DATA_SOURCE_INFO_EXT};
        source.requestedDataSourceCount = 1;
        source.requestedDataSources = &optical;
        for (size_t i = 0; i < trackers_.size(); ++i) {
            XrHandTrackerCreateInfoEXT info{XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT};
            info.hand = i ? XR_HAND_RIGHT_EXT : XR_HAND_LEFT_EXT;
            info.handJointSet = XR_HAND_JOINT_SET_DEFAULT_EXT;
            if (extensions_.source) info.next = &source;
            const auto result = create_(session_, &info, &trackers_[i]);
            FSXR_LOG("create tracker hand={} instance=0x{:x} session=0x{:x} opticalSource={} result={} ({}) tracker=0x{:x}",
                i ? "right" : "left", Diagnostics::Address(instance_), Diagnostics::Address(session_), extensions_.source,
                Diagnostics::Result(result), (int)result, Diagnostics::Address(trackers_[i]));
            if (XR_FAILED(result) || !trackers_[i]) {
                // Release a partially created pair without retrying every frame.
                for (auto& tracker : trackers_) {
                    if (tracker) {
                        const auto cleanup = destroy_(tracker);
                        FSXR_LOG("partial tracker cleanup tracker=0x{:x} result={} ({})",
                            Diagnostics::Address(tracker), Diagnostics::Result(cleanup), (int)cleanup);
                    }
                    tracker = XR_NULL_HANDLE;
                }
                return false;
            }
        }
        return true;
    }

    TrackingSample OpenXRHandTracking::Sample(XrSpace appSpace) {
        std::lock_guard lock(mutex_);
        TrackingSample sample;
        sample.session = session_;
        sample.ready = CreateTrackers();
        FSXR_SAMPLE("joints sample instance=0x{:x} session=0x{:x} space=0x{:x} predicted={} trackersReady={} reason={}",
            Diagnostics::Address(instance_), Diagnostics::Address(session_), Diagnostics::Address(appSpace), (int64_t)displayTime_,
            sample.ready, !instance_ ? "no-instance" : !extensions_.hands ? "tracking-disabled" :
                !session_ ? "no-session" : (!create_ || !destroy_ || !locate_) ? "missing-functions" :
                !sample.ready ? "tracker-create-failed" : !appSpace ? "no-app-space" :
                displayTime_ <= 0 ? "no-frame-time" : "locating");
        if (!sample.ready || !appSpace || displayTime_ <= 0) return sample;
        const XrHandJointsLocateInfoEXT info{XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT, nullptr, appSpace, displayTime_};
        for (size_t i = 0; i < trackers_.size(); ++i) {
            auto& hand = sample.hands[i];
            XrHandTrackingDataSourceStateEXT source{XR_TYPE_HAND_TRACKING_DATA_SOURCE_STATE_EXT};
            XrHandJointLocationsEXT locations{XR_TYPE_HAND_JOINT_LOCATIONS_EXT};
            locations.jointCount = XR_HAND_JOINT_COUNT_EXT;
            locations.jointLocations = hand.joints.data();
            if (extensions_.source) {
                source.next = locations.next;
                locations.next = &source;
            }
            const XrResult result = locate_(trackers_[i], &info, &locations);
            const bool jointsValid = XR_SUCCEEDED(result) && locations.isActive &&
                ValidJoint(hand.joints[XR_HAND_JOINT_WRIST_EXT].locationFlags);
            // Some PICO runtimes advertise data-source reporting but leave this
            // optional output entirely zero, even with active, valid joints.
            // The tracker still requested only UNOBSTRUCTED input. Treat only
            // this empty report as unavailable; keep rejecting explicit
            // controller and inactive reports, and recheck every frame.
            const bool missingSourceReport = extensions_.source && source.isActive == XR_FALSE &&
                static_cast<int>(source.dataSource) == 0;
            const bool sourceAccepted = !extensions_.source || missingSourceReport ||
                (source.isActive && source.dataSource == XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT);
            hand.tracked = jointsValid && sourceAccepted;
            if (jointsValid && missingSourceReport) {
                FSXR_SAMPLE("runtime omitted optional data-source report for valid active joints; accepting joints from optical-requested tracker");
            }
            // Log raw runtime output before untracked joints are cleared.
            // Keep separate gates for left/right so a busy hand cannot hide the other.
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
            static std::array<Diagnostics::SampleGate, 2> gates;
            if (gates[i].Take()) {
                unsigned valid = 0;
                for (const auto& joint : hand.joints) if (ValidJoint(joint.locationFlags)) ++valid;
                FSXR_LOG("locate hand={} result={} ({}) active={} wristFlags=0x{:x} validJoints={} sourceRequested={} sourceActive={} source={} sourceReportMissing={} accepted={}",
                    i ? "right" : "left", Diagnostics::Result(result), (int)result, locations.isActive,
                    (uint64_t)hand.joints[XR_HAND_JOINT_WRIST_EXT].locationFlags, valid, extensions_.source,
                    source.isActive, (int)source.dataSource, missingSourceReport, hand.tracked);
            }
#endif
            if (!hand.tracked) {
                hand = {};
                continue;
            }

        }
        return sample;
    }
}
