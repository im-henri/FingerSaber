#include "OpenXRHandInteraction.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <string>

namespace FingerSaberTracking {
    void OpenXRHandInteraction::Clear() {
        if (set_ && destroy_) {
            const auto result = destroy_(set_);
            FSXR_LOG("destroy action set=0x{:x} result={} ({})", Diagnostics::Address(set_), Diagnostics::Result(result), (int)result);
        }
        instance_ = XR_NULL_HANDLE;
        session_ = XR_NULL_HANDLE;
        resolver_ = nullptr;
        set_ = XR_NULL_HANDLE;
        pinch_ = ready_ = XR_NULL_HANDLE;
        profile_ = XR_NULL_PATH;
        hands_ = {};
        pinching_ = {};
        suppressFallback_ = {};
        bindings_.clear();
        suggested_ = false;
        destroy_ = nullptr;
        getBoolean_ = nullptr;
        getFloat_ = nullptr;
        getProfile_ = nullptr;
    }

    void OpenXRHandInteraction::SetInstance(XrInstance instance, PFN_xrGetInstanceProcAddr resolver, bool enabled) {
        std::lock_guard lock(mutex_);
        // Unity may report an instance already observed by xrCreateInstance.
        if (instance == instance_ && set_) return;
        FSXR_LOG("actions instance old=0x{:x} new=0x{:x} resolver=0x{:x} enabled={}",
            Diagnostics::Address(instance_), Diagnostics::Address(instance), Diagnostics::Address(resolver), enabled);
        Clear();
        if (!enabled || !instance || !resolver) return;
        instance_ = instance;
        resolver_ = resolver;
        PFN_xrCreateActionSet createSet = nullptr;
        PFN_xrCreateAction createAction = nullptr;
        PFN_xrStringToPath toPath = nullptr;
        if (!Resolve("xrCreateActionSet", createSet) || !Resolve("xrDestroyActionSet", destroy_) ||
            !Resolve("xrCreateAction", createAction) || !Resolve("xrStringToPath", toPath) ||
            !Resolve("xrGetActionStateBoolean", getBoolean_) || !Resolve("xrGetActionStateFloat", getFloat_)) {
            Clear();
            return;
        }
        Resolve("xrGetCurrentInteractionProfile", getProfile_);
        auto path = [&](const char* name, XrPath* output) {
            const auto result = toPath(instance_, name, output);
            FSXR_LOG("path {} result={} ({}) path={}", name, Diagnostics::Result(result), (int)result, (uint64_t)*output);
            return XR_SUCCEEDED(result);
        };
        if (!path("/user/hand/left", &hands_[0]) ||
            !path("/user/hand/right", &hands_[1]) ||
            !path("/interaction_profiles/ext/hand_interaction_ext", &profile_)) {
            Clear();
            return;
        }
        XrActionSetCreateInfo setInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
        std::snprintf(setInfo.actionSetName, sizeof(setInfo.actionSetName), "%s", "fingersaber");
        std::snprintf(setInfo.localizedActionSetName, sizeof(setInfo.localizedActionSetName), "%s", "FingerSaber");
        // Match ordinary application sets; do not suppress the game's actions.
        setInfo.priority = 0;
        const auto setResult = createSet(instance_, &setInfo, &set_);
        FSXR_LOG("create action set instance=0x{:x} result={} ({}) set=0x{:x}", Diagnostics::Address(instance_),
            Diagnostics::Result(setResult), (int)setResult, Diagnostics::Address(set_));
        if (XR_FAILED(setResult)) { Clear(); return; }
        auto create = [&](const char* name, const char* label, XrActionType type, XrAction* action) {
            XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
            std::snprintf(info.actionName, sizeof(info.actionName), "%s", name);
            std::snprintf(info.localizedActionName, sizeof(info.localizedActionName), "%s", label);
            info.actionType = type;
            info.countSubactionPaths = static_cast<uint32_t>(hands_.size());
            info.subactionPaths = hands_.data();
            const auto result = createAction(set_, &info, action);
            FSXR_LOG("create action {} type={} result={} ({}) action=0x{:x}", name, (int)type,
                Diagnostics::Result(result), (int)result, Diagnostics::Address(*action));
            return XR_SUCCEEDED(result);
        };
        if (!create("pinch", "Pinch", XR_ACTION_TYPE_FLOAT_INPUT, &pinch_) ||
            !create("pinch_ready", "Pinch ready", XR_ACTION_TYPE_BOOLEAN_INPUT, &ready_)) {
            Clear();
            return;
        }
        for (const auto hand : {"/user/hand/left", "/user/hand/right"}) {
            for (const auto& component : {std::pair{"/input/pinch_ext/value", pinch_},
                                          std::pair{"/input/pinch_ext/ready_ext", ready_}}) {
                XrPath path = XR_NULL_PATH;
                const auto name = std::string(hand) + component.first;
                const auto result = toPath(instance_, name.c_str(), &path);
                FSXR_LOG("binding path {} result={} ({}) path={}", name, Diagnostics::Result(result), (int)result, (uint64_t)path);
                if (XR_FAILED(result)) { Clear(); return; }
                bindings_.push_back({component.second, path});
            }
        }
    }

    void OpenXRHandInteraction::DestroyInstance(XrInstance instance) {
        std::lock_guard lock(mutex_);
        if (instance == instance_) Clear();
    }

    XrActionSet OpenXRHandInteraction::ActionSet() {
        std::lock_guard lock(mutex_);
        return set_;
    }

    XrActionSet OpenXRHandInteraction::ActiveActionSet(XrSession session) {
        std::lock_guard lock(mutex_);
        return session_ && session == session_ ? set_ : XR_NULL_HANDLE;
    }

    void OpenXRHandInteraction::SuggestBindings(XrInstance instance, PFN_xrSuggestInteractionProfileBindings suggest) {
        std::lock_guard lock(mutex_);
        if (!set_ || suggested_ || instance != instance_) {
            FSXR_LOG("skip initial bindings set=0x{:x} alreadySuggested={} requestedInstance=0x{:x} actionsInstance=0x{:x}",
                Diagnostics::Address(set_), suggested_, Diagnostics::Address(instance), Diagnostics::Address(instance_));
            return;
        }
        XrInteractionProfileSuggestedBinding info{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        info.interactionProfile = profile_;
        info.countSuggestedBindings = static_cast<uint32_t>(bindings_.size());
        info.suggestedBindings = bindings_.data();
        const auto result = suggest(instance_, &info);
        FSXR_LOG("suggest hand bindings instance=0x{:x} profile={} count={} result={} ({})",
            Diagnostics::Address(instance_), (uint64_t)profile_, info.countSuggestedBindings, Diagnostics::Result(result), (int)result);
        if (XR_FAILED(result)) { Clear(); return; }
        suggested_ = true;
    }

    void OpenXRHandInteraction::MergeBindings(const XrInteractionProfileSuggestedBinding& info,
            std::vector<XrActionSuggestedBinding>& bindings) {
        std::lock_guard lock(mutex_);
        if (!set_ || info.interactionProfile != profile_) return;
        for (const auto& binding : bindings_) {
            if (std::none_of(bindings.begin(), bindings.end(), [&](const auto& current) {
                return current.action == binding.action && current.binding == binding.binding;
            })) bindings.push_back(binding);
        }
    }

    void OpenXRHandInteraction::Attached(XrSession session) {
        std::lock_guard lock(mutex_);
        FSXR_LOG("actions attached oldSession=0x{:x} newSession=0x{:x} set=0x{:x}",
            Diagnostics::Address(session_), Diagnostics::Address(session), Diagnostics::Address(set_));
        session_ = session;
        pinching_ = {};
        suppressFallback_ = {};
    }

    void OpenXRHandInteraction::ReadActions(XrSession session, bool synced) {
        std::lock_guard lock(mutex_);
        if (session != session_) {
            FSXR_SAMPLE("skip action reads incomingSession=0x{:x} attachedSession=0x{:x}",
                Diagnostics::Address(session), Diagnostics::Address(session_));
            return;
        }
        for (size_t i = 0; i < hands_.size(); ++i) {
            XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
            info.subactionPath = hands_[i];
            info.action = ready_;
            XrActionStateBoolean ready{XR_TYPE_ACTION_STATE_BOOLEAN};
            info.action = pinch_;
            XrActionStateFloat pinch{XR_TYPE_ACTION_STATE_FLOAT};
            const auto valueResult = synced ? getFloat_(session, &info, &pinch) : XR_SESSION_NOT_FOCUSED;
            const bool valueValid = synced && XR_SUCCEEDED(valueResult);
            info.action = ready_;
            const auto readyResult = synced ? getBoolean_(session, &info, &ready) : XR_SESSION_NOT_FOCUSED;
            const bool readyValid = synced && XR_SUCCEEDED(readyResult);
            // The optical tracker can go inactive before the runtime changes
            // profiles. Only a real controller profile should take over then.
            XrInteractionProfileState profile{XR_TYPE_INTERACTION_PROFILE_STATE};
            if (synced && getProfile_ && getProfile_(session, hands_[i], &profile) == XR_SUCCESS) {
                suppressFallback_[i] = profile.interactionProfile == profile_ || profile.interactionProfile == XR_NULL_PATH;
            } else if (synced) {
                suppressFallback_[i] = (valueValid && pinch.isActive) || (readyValid && ready.isActive);
            }
            const float threshold = pinching_[i] ? 0.65f : 0.8f;
            pinching_[i] = valueValid && readyValid && ready.isActive && ready.currentState &&
                pinch.isActive && std::isfinite(pinch.currentState) && pinch.currentState >= threshold;
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
            static std::array<Diagnostics::SampleGate, 2> gates;
            if (gates[i].Take()) FSXR_LOG("pinch hand={} session=0x{:x} readAttempted={} valueResult={} ({}) active={} value={} readyResult={} ({}) readyActive={} ready={} pressed={}",
                i ? "right" : "left", Diagnostics::Address(session), synced,
                synced ? Diagnostics::Result(valueResult) : "not-called", (int)valueResult, pinch.isActive, pinch.currentState,
                synced ? Diagnostics::Result(readyResult) : "not-called", (int)readyResult, ready.isActive, ready.currentState, pinching_[i]);
#endif
        }
    }

    void OpenXRHandInteraction::EndSession(XrSession session) {
        std::lock_guard lock(mutex_);
        if (session == session_) {
            pinching_ = {};
            suppressFallback_ = {};
        }
    }

    TrackingSample SampleOpenXRBackend(OpenXRHandTracking& hands, OpenXRHandInteraction& interaction,
            XrSpace appSpace, bool focused) {
        auto sample = hands.Sample(appSpace);
        if (!focused) interaction.EndSession(sample.session);
        const bool jointsReady = sample.ready;
        const bool actionsAttached = interaction.Apply(sample.session, sample);
        sample.ready = jointsReady && actionsAttached;
        FSXR_SAMPLE("native readiness session=0x{:x} space=0x{:x} focused={} jointsReady={} actionsAttached={} ready={} leftTracked={} rightTracked={} leftPinch={} rightPinch={}",
            Diagnostics::Address(sample.session), Diagnostics::Address(appSpace), focused, jointsReady, actionsAttached, sample.ready,
            sample.hands[0].tracked, sample.hands[1].tracked, sample.hands[0].pinch, sample.hands[1].pinch);
        return sample;
    }

    bool OpenXRHandInteraction::Apply(XrSession session, TrackingSample& sample) {
        std::lock_guard lock(mutex_);
        const bool attached = set_ && session_ && session == session_;
        FSXR_SAMPLE("apply actions set=0x{:x} attachedSession=0x{:x} sampledSession=0x{:x} attached={} heldLeft={} heldRight={}",
            Diagnostics::Address(set_), Diagnostics::Address(session_), Diagnostics::Address(session), attached, pinching_[0], pinching_[1]);
        for (size_t i = 0; i < pinching_.size(); ++i) {
            sample.hands[i].pinch = attached && sample.hands[i].tracked && pinching_[i];
            sample.hands[i].suppressControllerFallback = attached && suppressFallback_[i];
        }
        return attached;
    }
}
