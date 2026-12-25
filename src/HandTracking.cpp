#include "FingerSaber.hpp"
#include "HandTrackingDriver.hpp"
#include "HandTrackingPolicy.hpp"
#include "ModConfig.hpp"
#include "logging.hpp"
#include "OpenXRDiagnostics.hpp"
#include "math.hpp"

#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/LineRenderer.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Time.hpp"
#if FINGERSABER_OCULUS_HAND_TRACKING
#include "GlobalNamespace/OVRInput.hpp"
#endif

namespace {
    // Palm is not connected to a finger chain. Thumb has four segments;
    // the other fingers have five, each beginning at the wrist.
    constexpr std::array<int, XR_HAND_JOINT_COUNT_EXT> jointParent{
        -1, -1, 1, 2, 3, 4, 1, 6, 7, 8, 9, 1, 11, 12, 13, 14, 1, 16, 17, 18, 19, 1, 21, 22, 23, 24
    };
    int BackendPreference() {
        const int preference = getModConfig().TrackingBackend.GetValue();
#if FINGERSABER_OCULUS_HAND_TRACKING
        const int sanitized = preference >= 0 && preference <= 2 ? preference : 0;
#else
        // Ignore legacy Auto/Oculus selections while the backend is compiled out.
        const int sanitized = 1;
#endif
        FSXR_SAMPLE("configuration TrackingBackend={} effective={} ModEnabled={} HandMode={} handRendering={}",
            preference, sanitized, getModConfig().ModEnabled.GetValue(), getModConfig().HandMode.GetValue(),
            getModConfig().handRendering.GetValue());
        return sanitized;
    }
}

void FingerSaber::_InitializeHands(bool preserveParent) {
    auto parent = preserveParent && handTrackingObjectsParent ? handTrackingObjectsParent->get_transform()->get_parent() : nullptr;
    const bool keepColors = preserveParent && leftHandSkeletonMat && rightHandSkeletonMat;
    const auto leftColor = keepColors ? leftHandSkeletonMat->GetColor("_Color") : UnityEngine::Color{};
    const auto rightColor = keepColors ? rightHandSkeletonMat->GetColor("_Color") : UnityEngine::Color{};
#if FINGERSABER_OCULUS_HAND_TRACKING
    const auto sample = BackendPreference() == 2 ? FingerSaberTracking::TrackingSample{} : FingerSaberTracking::SampleOpenXRHands();
    const bool openXR = BackendPreference() == 1 || (BackendPreference() == 0 && sample.ready);
#else
    const auto sample = FingerSaberTracking::SampleOpenXRHands();
    constexpr bool openXR = true;
#endif
    FSXR_LOG("initialize backend preference={} selected={} ready={} preserveParent={}",
        BackendPreference(), openXR ? "OpenXR" : "Oculus", sample.ready, preserveParent);
    if (openXR) _InitializeOpenXRHands();
#if FINGERSABER_OCULUS_HAND_TRACKING
    else _InitializeOculusHands();
#endif
    if (keepColors) {
        ChangeLeftSkeletonRendererColor(leftColor);
        ChangeRightSkeletonRendererColor(rightColor);
    }
    if (handTrackingObjectsParent) {
        if (parent) handTrackingObjectsParent->get_transform()->SetParent(parent, false);
        handTrackingObjectsParent->AddComponent<FingerSaberTracking::HandTrackingDriver*>();
    }
    _lastTrackingFrame = -1;
}

void FingerSaber::_InitializeOpenXRHands() {
    if (!leftHandSkeletonMat || !rightHandSkeletonMat) createNewSkeletonMaterials();
    _DestroyHands();
    _usingOpenXR = true;
    if (!leftHandSkeletonMat || !rightHandSkeletonMat) return;

    handTrackingObjectsParent = UnityEngine::GameObject::New_ctor("HandTracking_container");
    UnityEngine::GameObject::DontDestroyOnLoad(handTrackingObjectsParent);
    rightHandSkeletonMat->SetColor("_Color", {0.156863f, 0.556863f, 0.823529f, 1.f});
    leftHandSkeletonMat->SetColor("_Color", {0.784314f, 0.078431f, 0.078431f, 1.f});
    for (size_t hand = 0; hand < _xrJoints.size(); ++hand) {
        for (size_t joint = 0; joint < XR_HAND_JOINT_COUNT_EXT; ++joint) {
            auto object = UnityEngine::GameObject::New_ctor("OpenXRHandJoint");
            auto transform = object->get_transform();
            transform->SetParent(handTrackingObjectsParent->get_transform(), false);
            _xrJoints[hand][joint] = transform;
            if (jointParent[joint] < 0) continue;
            auto line = object->AddComponent<UnityEngine::LineRenderer*>();
            line->set_sharedMaterial(hand ? rightHandSkeletonMat : leftHandSkeletonMat);
            line->set_positionCount(2);
            line->set_useWorldSpace(true);
            line->set_enabled(false);
            _xrLines[hand][joint] = line;
        }
    }
    INFO("Initialized OpenXR hand joints and lines (XR_EXT_hand_tracking + XR_EXT_hand_interaction)");
}

void FingerSaber::UpdateOpenXRVisuals(const FingerSaberTracking::TrackingSample& sample) {
    _xrSample = sample;
    _lHandIsTracked = sample.hands[0].tracked && sample.ready;
    _rHandIsTracked = sample.hands[1].tracked && sample.ready;
    _lHandClickRequested = _lHandIsTracked && sample.hands[0].pinch;
    _rHandClickRequested = _rHandIsTracked && sample.hands[1].pinch;
    for (size_t hand = 0; hand < _xrJoints.size(); ++hand) {
        for (size_t joint = 0; joint < XR_HAND_JOINT_COUNT_EXT; ++joint) {
            auto transform = _xrJoints[hand][joint];
            if (!transform) continue;
            const auto& location = sample.hands[hand].joints[joint];
            if (!FingerSaberTracking::ValidJoint(location.locationFlags)) continue;
            const auto pose = FingerSaberTracking::UnityPose(location.pose);
            transform->set_localPosition({pose.position.x, pose.position.y, pose.position.z});
            transform->set_localRotation({pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w});
        }
        for (size_t joint = 0; joint < XR_HAND_JOINT_COUNT_EXT; ++joint) {
            auto line = _xrLines[hand][joint];
            if (!line) continue;
            const auto parent = jointParent[joint];
            const bool visible = sample.ready && sample.hands[hand].tracked && getModConfig().handRendering.GetValue() &&
                FingerSaberTracking::ValidJoint(sample.hands[hand].joints[joint].locationFlags) &&
                FingerSaberTracking::ValidJoint(sample.hands[hand].joints[parent].locationFlags);
            line->set_enabled(visible);
            if (!visible) continue;
            const float width = 0.005f * (is_scene_GameCore && !multiplayerGameFailed &&
                !getModConfig().HandMode.GetValue() && getModConfig().ModEnabled.GetValue() ? 7.5f : 1.f);
            line->set_startWidth(width);
            line->set_endWidth(width);
            line->SetPosition(0, _xrJoints[hand][parent]->get_position());
            line->SetPosition(1, _xrJoints[hand][joint]->get_position());
        }
    }
}

void FingerSaber::UpdateTracking() {
    const int frame = UnityEngine::Time::get_frameCount();
    if (frame == _lastTrackingFrame) return;
    _lastTrackingFrame = frame;
#if FINGERSABER_OCULUS_HAND_TRACKING
    const auto sample = BackendPreference() == 2 ? FingerSaberTracking::TrackingSample{} : FingerSaberTracking::SampleOpenXRHands();
    const bool openXR = BackendPreference() == 1 || (BackendPreference() == 0 && sample.ready);
#else
    const auto sample = FingerSaberTracking::SampleOpenXRHands();
    constexpr bool openXR = true;
#endif
    FSXR_SAMPLE("backend selection preference={} selected={} current={} ready={} parent={} leftTracked={} rightTracked={}",
        BackendPreference(), openXR ? "OpenXR" : "Oculus", _usingOpenXR ? "OpenXR" : "Oculus",
        sample.ready, handTrackingObjectsParent != nullptr, sample.hands[0].tracked, sample.hands[1].tracked);
    if (handTrackingObjectsParent && openXR != _usingOpenXR) {
        // Change providers on the main thread; never treat temporary hand loss
        // as a reason to fall back to a different provider.
        _InitializeHands(true);
        _lastTrackingFrame = frame;
#if FINGERSABER_OCULUS_HAND_TRACKING
        INFO("Tracking backend changed to {}", _usingOpenXR ? "OpenXR" : "Oculus");
#else
        INFO("Tracking backend initialized: OpenXR");
#endif
    } else if (!handTrackingObjectsParent && frame >= _retryInitializationFrame) {
        _retryInitializationFrame = frame + 120;
        _InitializeHands();
        _lastTrackingFrame = frame;
    }
    if (_usingOpenXR) UpdateOpenXRVisuals(sample);
#if FINGERSABER_OCULUS_HAND_TRACKING
    else {
        update_LRHandIsTracked();
        update_LRHandClickRequested();
    }
#endif
    if (_usingOpenXR) UpdateHandActions();
}

bool FingerSaber::TryGetHandPose(bool right, bool wrist, int target,
        UnityEngine::Vector3& position, UnityEngine::Quaternion& rotation) {
    if (!getHandIsTracked(right)) return false;
    UnityEngine::Transform* bone = nullptr;
    if (_usingOpenXR) {
        const int joint = wrist ? XR_HAND_JOINT_WRIST_EXT : FingerSaberTracking::TipBone(target, true);
        const size_t hand = right ? 1 : 0;
        if (!FingerSaberTracking::ValidJoint(_xrSample.hands[hand].joints[joint].locationFlags)) return false;
        bone = _xrJoints[hand][joint];
        if (!bone) return false;
        rotation = bone->get_rotation();
    }
#if FINGERSABER_OCULUS_HAND_TRACKING
    else {
        auto skeleton = right ? rightOVRSkeleton : leftOVRSkeleton;
        const bool xrLayout = skeleton && (skeleton->_skeletonType == GlobalNamespace::OVRSkeleton::SkeletonType::XRHandLeft ||
            skeleton->_skeletonType == GlobalNamespace::OVRSkeleton::SkeletonType::XRHandRight);
        bone = wrist ? GetWristTransform(skeleton) : GetBoneTransform(skeleton, FingerSaberTracking::TipBone(target, xrLayout));
        if (!bone) return false;
        rotation = GetSaberRotation(skeleton, bone);
    }
#else
    else return false;
#endif
    position = bone->get_position();
    return true;
}

void FingerSaber::ApplyGameplayHandPose(bool rightSaber) {
    if (!is_scene_GameCore || is_GamePaused || multiplayerGameFailed || !getModConfig().ModEnabled.GetValue()) return;
    auto controller = rightSaber ? vrcontroller_r : vrcontroller_l;
    if (!controller || !controller->_viewAnchorTransform) return;
    const bool wrist = getModConfig().HandMode.GetValue();
    const bool sourceRight = wrist ? rightSaber :
        (rightSaber ? !rightHand_isTargetHandLeft : leftHand_isTargetHandRight);
    const int target = rightSaber ? getModConfig().RightHandTargetIdx.GetValue() : getModConfig().LeftHandTargetIdx.GetValue();
    UnityEngine::Vector3 position;
    UnityEngine::Quaternion rotation;
    if (!TryGetHandPose(sourceRight, wrist, target, position, rotation)) {
        RestoreControllerOffset(controller);
        return;
    }
    position = position + UnityEngine::Quaternion::op_Multiply(rotation, UnityEngine::Vector3{0.f, 0.f, 1.f}) * (wrist ? 0.15f : -0.15f);
    BeginHandOverride(controller);
    controller->_viewAnchorTransform->set_rotation(rotation);
    controller->_viewAnchorTransform->set_position(position);
}

void FingerSaber::UpdateHandActions() {
    const bool tracked = getEitherHandIsTracked();
    if (pauseController && !tracked && !is_GamePaused && is_scene_GameCore &&
        getModConfig().AutoPause.GetValue() && getModConfig().ModEnabled.GetValue())
        pauseController->Pause();

    // EXT_hand_interaction defines pinch, aim-activate and grasp, but no
    // system-menu button. Native pause controls and auto-pause still work.
#if FINGERSABER_OCULUS_HAND_TRACKING
    if (_usingOpenXR || !tracked) return;
    static int lastPauseFrame = -1;
    const int frame = UnityEngine::Time::get_frameCount();
    if (frame == lastPauseFrame) return;
    lastPauseFrame = frame;
    if (is_scene_GameCore && getModConfig().ModEnabled.GetValue() && pauseController) {
        auto getButton = static_cast<bool (*)(GlobalNamespace::OVRInput::Button, GlobalNamespace::OVRInput::Controller)>(&GlobalNamespace::OVRInput::GetDown);
        if (getButton(GlobalNamespace::OVRInput::Button::Start, GlobalNamespace::OVRInput::Controller::Hands)) {
            if (is_GamePaused) pauseController->Resume();
            else pauseController->Pause();
        }
    }
#endif
}
