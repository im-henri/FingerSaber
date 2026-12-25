#include "OpenXRHandTracking.hpp"
#include "OpenXRHandInteraction.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <unordered_map>

using namespace FingerSaberTracking;

namespace {
    template<class T> T Handle(uintptr_t id) { return reinterpret_cast<T>(id); }
    const auto instance = Handle<XrInstance>(1);
    const auto session = Handle<XrSession>(2);
    const auto space = Handle<XrSpace>(3);
    constexpr auto valid = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
        XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    int created = 0, destroyed = 0, located = 0, actionSetsDestroyed = 0, actionsCreated = 0;
    bool failRight = false, active = true, optical = true, failLocate = false;
    bool emptySourceReport = false, sourceActive = true;
    bool actionActive = true, ready = true, failRead = false, failCreateAction = false, failSuggest = false;
    float pinchValue = 0;
    int singlePinchingHand = -1;
    XrSpaceLocationFlags flags = valid;
    XrTime expectedTime = 100;
    XrPath nextPath = 1;
    std::unordered_map<std::string, XrPath> paths;
    std::array<XrPath, 2> profiles{};

    XrResult XRAPI_PTR CreateTracker(XrSession s, const XrHandTrackerCreateInfoEXT* info, XrHandTrackerEXT* out) {
        assert(s == session);
        assert(info->handJointSet == XR_HAND_JOINT_SET_DEFAULT_EXT);
        if (info->next) {
            const auto source = static_cast<const XrHandTrackingDataSourceInfoEXT*>(info->next);
            assert(source->type == XR_TYPE_HAND_TRACKING_DATA_SOURCE_INFO_EXT);
            assert(source->requestedDataSourceCount == 1);
            assert(source->requestedDataSources[0] == XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT);
        }
        if (failRight && info->hand == XR_HAND_RIGHT_EXT) return XR_ERROR_FEATURE_UNSUPPORTED;
        *out = Handle<XrHandTrackerEXT>(10 + ++created);
        return XR_SUCCESS;
    }
    XrResult XRAPI_PTR DestroyTracker(XrHandTrackerEXT) { ++destroyed; return XR_SUCCESS; }
    XrResult XRAPI_PTR Locate(XrHandTrackerEXT, const XrHandJointsLocateInfoEXT* info, XrHandJointLocationsEXT* out) {
        ++located;
        assert(info->baseSpace == space && info->time == expectedTime);
        assert(out->jointCount == XR_HAND_JOINT_COUNT_EXT);
        if (failLocate) return XR_ERROR_RUNTIME_FAILURE;
        out->isActive = active;
        for (uint32_t i = 0; i < out->jointCount; ++i) {
            out->jointLocations[i].locationFlags = flags;
            out->jointLocations[i].pose = {{0, 0, 0, 1}, {0.1f, 0.2f, -0.3f}};
        }
        if (out->next && !emptySourceReport) {
            auto source = static_cast<XrHandTrackingDataSourceStateEXT*>(out->next);
            source->isActive = sourceActive;
            source->dataSource = optical ? XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT : XR_HAND_TRACKING_DATA_SOURCE_CONTROLLER_EXT;
        }
        return XR_SUCCESS;
    }
    XrResult XRAPI_PTR CreateSet(XrInstance i, const XrActionSetCreateInfo* info, XrActionSet* out) {
        assert(i == instance && std::strcmp(info->actionSetName, "fingersaber") == 0 && info->priority == 0);
        *out = Handle<XrActionSet>(20);
        return XR_SUCCESS;
    }
    XrResult XRAPI_PTR DestroySet(XrActionSet) { ++actionSetsDestroyed; return XR_SUCCESS; }
    XrResult XRAPI_PTR CreateAction(XrActionSet, const XrActionCreateInfo* info, XrAction* out) {
        assert(info->countSubactionPaths == 2 && info->subactionPaths[0] != info->subactionPaths[1]);
        if (failCreateAction) return XR_ERROR_RUNTIME_FAILURE;
        *out = Handle<XrAction>(30 + ++actionsCreated);
        return XR_SUCCESS;
    }
    XrResult XRAPI_PTR ToPath(XrInstance, const char* name, XrPath* out) {
        if (!paths.count(name)) paths[name] = nextPath++;
        *out = paths[name];
        return XR_SUCCESS;
    }
    XrResult XRAPI_PTR CurrentProfile(XrSession s, XrPath path, XrInteractionProfileState* state) {
        assert(s == session && state->type == XR_TYPE_INTERACTION_PROFILE_STATE);
        assert(path == paths.at("/user/hand/left") || path == paths.at("/user/hand/right"));
        state->interactionProfile = profiles[path == paths.at("/user/hand/right")];
        return XR_SUCCESS;
    }
    XrResult XRAPI_PTR GetBoolean(XrSession s, const XrActionStateGetInfo*, XrActionStateBoolean* out) {
        assert(s == session);
        out->isActive = actionActive;
        out->currentState = ready;
        return failRead ? XR_ERROR_RUNTIME_FAILURE : XR_SUCCESS;
    }
    XrResult XRAPI_PTR GetFloat(XrSession s, const XrActionStateGetInfo* info, XrActionStateFloat* out) {
        assert(s == session);
        out->isActive = actionActive;
        out->currentState = singlePinchingHand < 0 ? pinchValue :
            (info->subactionPath == paths.at(singlePinchingHand ? "/user/hand/right" : "/user/hand/left") ? 1.f : 0.f);
        return failRead ? XR_ERROR_RUNTIME_FAILURE : XR_SUCCESS;
    }
    XrResult XRAPI_PTR Suggest(XrInstance i, const XrInteractionProfileSuggestedBinding* info) {
        assert(i == instance && info->countSuggestedBindings == 4);
        assert(info->interactionProfile == paths.at("/interaction_profiles/ext/hand_interaction_ext"));
        return failSuggest ? XR_ERROR_PATH_UNSUPPORTED : XR_SUCCESS;
    }
    XrResult XRAPI_PTR Resolve(XrInstance, const char* name, PFN_xrVoidFunction* out) {
#define FUNCTION(n, f) if (std::strcmp(name, n) == 0) { *out = reinterpret_cast<PFN_xrVoidFunction>(&f); return XR_SUCCESS; }
        FUNCTION("xrCreateHandTrackerEXT", CreateTracker)
        FUNCTION("xrDestroyHandTrackerEXT", DestroyTracker)
        FUNCTION("xrLocateHandJointsEXT", Locate)
        FUNCTION("xrCreateActionSet", CreateSet)
        FUNCTION("xrDestroyActionSet", DestroySet)
        FUNCTION("xrCreateAction", CreateAction)
        FUNCTION("xrStringToPath", ToPath)
        FUNCTION("xrGetCurrentInteractionProfile", CurrentProfile)
        FUNCTION("xrGetActionStateBoolean", GetBoolean)
        FUNCTION("xrGetActionStateFloat", GetFloat)
#undef FUNCTION
        *out = nullptr;
        return XR_ERROR_FUNCTION_UNSUPPORTED;
    }
    XrResult XRAPI_PTR MissingResolver(XrInstance, const char*, PFN_xrVoidFunction* out) {
        *out = nullptr;
        return XR_ERROR_FUNCTION_UNSUPPORTED;
    }
}

int main() {
    constexpr auto converted = UnityPose({{0.1f, 0.2f, 0.3f, 0.9f}, {1, 2, -3}});
    static_assert(converted.position.z == 3 && converted.orientation.x == -0.1f &&
        converted.orientation.y == -0.2f && converted.orientation.z == 0.3f);
    static_assert(ValidJoint(valid));
    static_assert(!ValidJoint(valid & ~XR_SPACE_LOCATION_POSITION_TRACKED_BIT));
    static_assert(!ValidJoint(valid & ~XR_SPACE_LOCATION_ORIENTATION_VALID_BIT));

    OpenXRHandTracking tracking;
    assert(!tracking.Sample(space).ready);
    tracking.SetInstance(instance, Resolve, {true, true, true});
    tracking.SetSession(session);
    auto sample = tracking.Sample(space);
    assert(sample.ready && !sample.hands[0].tracked && located == 0 && created == 2);
    tracking.SetFrameTime(Handle<XrSession>(999), 50);
    assert(!tracking.Sample(space).hands[0].tracked); // Ignore another session's time.
    tracking.SetFrameTime(session, expectedTime);
    sample = tracking.Sample(space);
    assert(sample.ready && sample.hands[0].tracked && sample.hands[1].tracked);
    optical = false;
    assert(!tracking.Sample(space).hands[0].tracked); // Controller-synthesized joints cannot take over.
    optical = true;
    // Replay PICO's active=1, wristFlags=0xf, sourceActive=0/source=0 output.
    emptySourceReport = true;
    sample = tracking.Sample(space);
    assert(sample.hands[0].tracked && sample.hands[1].tracked);
    // Missing optional metadata cannot turn inactive/invalid joints into hands.
    flags = 0;
    assert(!tracking.Sample(space).hands[0].tracked);
    flags = valid;
    active = false;
    assert(!tracking.Sample(space).hands[0].tracked);
    active = true;
    emptySourceReport = false;
    optical = false;
    assert(!tracking.Sample(space).hands[0].tracked); // Later controller report is still rejected.
    optical = true;
    sourceActive = false;
    assert(!tracking.Sample(space).hands[0].tracked); // An explicit inactive report is not an empty report.
    sourceActive = true;
    assert(tracking.Sample(space).hands[0].tracked);
    active = false;
    sample = tracking.Sample(space);
    assert(sample.ready && !sample.hands[0].tracked); // Tracking loss does not change providers.
    active = true;
    flags = 0;
    assert(!tracking.Sample(space).hands[0].tracked);
    flags = valid;
    failLocate = true;
    assert(!tracking.Sample(space).hands[0].tracked);
    failLocate = false;
    tracking.EndSession(session);
    assert(!tracking.Sample(space).hands[0].tracked);
    tracking.SetFrameTime(session, expectedTime);
    assert(tracking.Sample(space).hands[0].tracked);
    tracking.DestroySession(session);
    assert(destroyed == 2 && !tracking.Sample(space).ready);
    tracking.SetSession(session);
    failRight = true;
    assert(!tracking.Sample(space).ready);
    assert(destroyed == 3);
    const int previousCreated = created;
    assert(!tracking.Sample(space).ready && created == previousCreated); // No failure retry storm.
    failRight = false;
    tracking.DestroySession(session);
    tracking.SetSession(session);
    assert(tracking.Sample(space).ready);
    tracking.DestroyInstance(instance);
    assert(destroyed == created && !tracking.Sample(space).ready);
    tracking.SetInstance(instance, MissingResolver, {true, true, true});
    tracking.SetSession(session);
    assert(!tracking.Sample(space).ready);

    OpenXRHandInteraction interaction;
    interaction.SetInstance(instance, Resolve, true);
    assert(interaction.ActionSet() && actionsCreated == 2);
    interaction.SuggestBindings(instance, Suggest);
    const XrActionSuggestedBinding gameBinding{Handle<XrAction>(999), 999};
    XrInteractionProfileSuggestedBinding info{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    info.interactionProfile = paths.at("/interaction_profiles/ext/hand_interaction_ext");
    std::vector<XrActionSuggestedBinding> bindings{gameBinding};
    interaction.MergeBindings(info, bindings);
    assert(bindings.size() == 5 && bindings[0].action == gameBinding.action); // Preserve game's profile.
    interaction.MergeBindings(info, bindings);
    assert(bindings.size() == 5); // Do not duplicate bindings.
    info.interactionProfile = 999;
    bindings = {gameBinding};
    interaction.MergeBindings(info, bindings);
    assert(bindings.size() == 1); // Do not bind other controller profiles.
    sample = {};
    sample.hands[0].tracked = sample.hands[1].tracked = true;
    assert(!interaction.Apply(session, sample));
    assert(!interaction.ActiveActionSet(session));
    interaction.Attached(session);
    assert(interaction.ActiveActionSet(session));
    assert(!interaction.ActiveActionSet(Handle<XrSession>(999)));
    {
        TrackingSample pair{};
        pair.ready = true;
        for (auto& hand : pair.hands) {
            hand.tracked = true;
            hand.joints[XR_HAND_JOINT_WRIST_EXT].locationFlags = valid;
        }
        const auto opticalProfile = paths.at("/interaction_profiles/ext/hand_interaction_ext");
        XrPath touch{};
        ToPath(instance, "/interaction_profiles/oculus/touch_controller", &touch);
        profiles = {opticalProfile, opticalProfile};
        auto update = [&] {
            interaction.ReadActions(session, true);
            assert(interaction.Apply(session, pair));
        };
        auto pose = [&](bool right) { return ResolveControllerPose(pair, right, XR_HAND_JOINT_WRIST_EXT); };
        update();
        assert(pose(false) == ControllerPose::Hand && pose(true) == ControllerPose::Hand);
        // Loss on one side must release its trigger even if the pinch is still held.
        pinchValue = 1;
        pair.hands[0].tracked = false;
        update();
        assert(pose(false) == ControllerPose::Disconnected && pose(true) == ControllerPose::Hand);
        assert(!pair.hands[0].pinch && pair.hands[1].pinch);
        profiles[0] = XR_NULL_PATH;
        pair.hands[1].tracked = false;
        update();
        assert(pose(false) == ControllerPose::Disconnected && pose(true) == ControllerPose::Disconnected);
        profiles[0] = touch;
        pair.hands[1].tracked = true;
        update();
        assert(pose(false) == ControllerPose::Native && pose(true) == ControllerPose::Hand);
        assert(ResolveControllerPose(pair, true, XR_HAND_JOINT_INDEX_TIP_EXT) == ControllerPose::Disconnected);
        pair.hands[1].joints[XR_HAND_JOINT_INDEX_TIP_EXT].locationFlags = valid;
        assert(ResolveControllerPose(pair, true, XR_HAND_JOINT_INDEX_TIP_EXT) == ControllerPose::Hand);
        pair.ready = false;
        assert(pose(true) == ControllerPose::Native);
        profiles = {opticalProfile, opticalProfile};
        pinchValue = 0;
        update();
    }
    auto readPinch = [&] {
        interaction.ReadActions(session, true);
        assert(interaction.Apply(session, sample));
        return sample.hands[0].pinch;
    };
    pinchValue = 0.9f;
    assert(readPinch());
    pinchValue = 0.7f;
    assert(readPinch()); // Hysteresis while held.
    pinchValue = 0.6f;
    assert(!readPinch());
    pinchValue = 0.7f;
    assert(!readPinch());
    pinchValue = 1;
    ready = false;
    assert(!readPinch());
    ready = true;
    actionActive = false;
    assert(!readPinch());
    actionActive = true;
    failRead = true;
    assert(!readPinch());
    failRead = false;
    pinchValue = std::numeric_limits<float>::quiet_NaN();
    assert(!readPinch());
    pinchValue = 1;
    assert(readPinch());
    interaction.ReadActions(session, false);
    interaction.Apply(session, sample);
    assert(!sample.hands[0].pinch); // Sync failure/session focus loss releases clicks.
    assert(readPinch());
    sample.hands[0].tracked = false;
    interaction.Apply(session, sample);
    assert(!sample.hands[0].pinch && sample.hands[1].pinch);
    sample.hands[0].tracked = true;
    singlePinchingHand = 0;
    readPinch();
    assert(sample.hands[0].pinch && !sample.hands[1].pinch);
    singlePinchingHand = 1;
    readPinch();
    assert(!sample.hands[0].pinch && sample.hands[1].pinch);
    singlePinchingHand = -1;
    interaction.EndSession(session);
    interaction.Apply(session, sample);
    assert(!sample.hands[1].pinch);
    interaction.DestroyInstance(instance);
    assert(!interaction.ActionSet() && actionSetsDestroyed == 1);
    failCreateAction = true;
    interaction.SetInstance(instance, Resolve, true);
    assert(!interaction.ActionSet() && actionSetsDestroyed == 2);
    failCreateAction = false;
    interaction.SetInstance(instance, Resolve, true);
    failSuggest = true;
    interaction.SuggestBindings(instance, Suggest);
    assert(!interaction.ActionSet() && actionSetsDestroyed == 3);
    interaction.SetInstance(instance, Resolve, false);
    assert(!interaction.ActionSet());
    failSuggest = false;
    {
        OpenXRHandTracking lifecycleHands;
        OpenXRHandInteraction lifecycleActions;
        lifecycleHands.SetInstance(instance, Resolve, {true, true, true});
        lifecycleHands.SetSession(session); // xrCreateSession / Unity lifecycle event.
        lifecycleHands.SetFrameTime(session, expectedTime);
        lifecycleActions.SetInstance(instance, Resolve, true);
        lifecycleActions.SuggestBindings(instance, Suggest);
        lifecycleActions.Attached(session);
        pinchValue = 1;
        lifecycleActions.ReadActions(session, true);

        // Sampling must keep the native session, matching joints with gestures,
        // without depending on Unity input-provider session query availability.
        auto native = SampleOpenXRBackend(lifecycleHands, lifecycleActions, space, true);
        assert(native.session == session && native.ready);
        assert(native.hands[0].tracked && native.hands[1].tracked);
        assert(native.hands[0].pinch && native.hands[1].pinch);
        const int existingTrackers = created;
        for (int i = 0; i < 3; ++i) {
            lifecycleHands.SetFrameTime(session, expectedTime);
            native = SampleOpenXRBackend(lifecycleHands, lifecycleActions, space, true);
            assert(native.session == session && native.ready && native.hands[0].tracked);
        }
        assert(created == existingTrackers); // Polling cannot clear/recreate trackers.

        native = SampleOpenXRBackend(lifecycleHands, lifecycleActions, space, false);
        assert(native.session == session && native.ready && !native.hands[0].pinch);
        lifecycleActions.ReadActions(session, true);
        assert(SampleOpenXRBackend(lifecycleHands, lifecycleActions, space, true).hands[0].pinch);
        lifecycleHands.EndSession(session);
        lifecycleActions.EndSession(session);
        native = SampleOpenXRBackend(lifecycleHands, lifecycleActions, space, true);
        assert(!native.hands[0].tracked && !native.hands[0].pinch);

        lifecycleHands.DestroySession(session);
        lifecycleActions.Attached(XR_NULL_HANDLE);
        lifecycleHands.SetFrameTime(session, expectedTime); // Late callback cannot revive it.
        native = SampleOpenXRBackend(lifecycleHands, lifecycleActions, space, true);
        assert(native.session == XR_NULL_HANDLE && !native.ready && !native.hands[0].tracked);

        lifecycleHands.SetSession(session);
        lifecycleHands.SetFrameTime(session, expectedTime);
        lifecycleActions.Attached(session);
        lifecycleActions.ReadActions(session, true);
        native = SampleOpenXRBackend(lifecycleHands, lifecycleActions, space, true);
        assert(native.session == session && native.ready && native.hands[1].pinch);
        lifecycleHands.DestroyInstance(instance);
        lifecycleActions.DestroyInstance(instance);
        native = SampleOpenXRBackend(lifecycleHands, lifecycleActions, space, true);
        assert(native.session == XR_NULL_HANDLE && !native.ready);
    }
    std::cout << "OpenXR tracking, lifecycle-session sampling and hand-interaction regression checks passed\n";
}
