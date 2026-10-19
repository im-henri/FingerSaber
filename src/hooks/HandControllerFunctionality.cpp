#include "FingerSaber.hpp"
#include "main.hpp"

#include "ModConfig.hpp"
#include "logging.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/UnityXRHelper.hpp"
#include "GlobalNamespace/IVRPlatformHelper.hpp"

#include "UnityEngine/XR/XRNode.hpp"
#include "GlobalNamespace/VRController.hpp"

#include "UnityEngine/Vector3.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Transform.hpp"
#include "GlobalNamespace/IVRPlatformHelper.hpp"
#include "GlobalNamespace/VRControllerTransformOffset.hpp"

#include "GlobalNamespace/IVRPlatformHelper.hpp"
#include "GlobalNamespace/IGamePause.hpp"
#include "GlobalNamespace/VRControllerTransformOffset.hpp"
#include "UnityEngine/Time.hpp"
#include "math.hpp"

#include <unordered_set>

namespace {
    std::unordered_set<GlobalNamespace::VRController*> overriddenControllers;
}

bool FingerSaber::BeginHandOverride(GlobalNamespace::VRController* controller) {
    return overriddenControllers.insert(controller).second;
}

void FingerSaber::RestoreControllerOffset(GlobalNamespace::VRController* controller) {
    if (overriddenControllers.erase(controller) && controller->_viewAnchorTransform) {
        // Normal Update moves the controller root, not this offset child.
        // Recompute the user's current offset instead of retaining the hand pose.
        controller->UpdateAnchorOffsetPose();
    }
}

MAKE_HOOK_MATCH(VRController_OnDisable, &GlobalNamespace::VRController::OnDisable,
    void, GlobalNamespace::VRController* self) {
    FingerSaber::RestoreControllerOffset(self);
    if (modManager.vrcontroller_l == self) modManager.vrcontroller_l = nullptr;
    if (modManager.vrcontroller_r == self) modManager.vrcontroller_r = nullptr;
    VRController_OnDisable(self);
}

MAKE_HOOK_MATCH(
    VRController_Update,
    &GlobalNamespace::VRController::Update,
    void,
    GlobalNamespace::VRController *self)
{
    const bool right = self->node == UnityEngine::XR::XRNode::RightHand;
    const bool left = self->node == UnityEngine::XR::XRNode::LeftHand;
    const bool gameplay = modManager.is_scene_GameCore && !modManager.is_GamePaused && !modManager.multiplayerGameFailed;
    const bool sourceRight = gameplay && !getModConfig().HandMode.GetValue()
        ? (right ? !modManager.rightHand_isTargetHandLeft : modManager.leftHand_isTargetHandRight)
        : right;
    if ((!right && !left) || !modManager.getHandIsTracked(sourceRight) ||
        (modManager.is_scene_GameCore && !getModConfig().ModEnabled.GetValue())) {
        FingerSaber::RestoreControllerOffset(self);
        VRController_Update(self);
        return;
    }

    if (right && !modManager.vrcontroller_r) modManager.vrcontroller_r = self;
    if (left && !modManager.vrcontroller_l) modManager.vrcontroller_l = self;
    if (gameplay) return; // Skeleton updates apply the fingertip pose.

    auto skeleton = self->node == UnityEngine::XR::XRNode::RightHand
        ? modManager.rightOVRSkeleton : modManager.leftOVRSkeleton;
    auto hand = self->node == UnityEngine::XR::XRNode::RightHand
        ? modManager.rightOVRHand : modManager.leftOVRHand;
    auto hand_bone_transform = FingerSaber::GetWristTransform(skeleton);
    if (!hand || !hand->IsTracked || !hand->IsDataValid ||
        !hand_bone_transform || !self->_viewAnchorTransform) {
        FingerSaber::RestoreControllerOffset(self);
        VRController_Update(self);
        return;
    }
    auto targ_rot = FingerSaber::GetSaberRotation(skeleton, hand_bone_transform);
    auto targ_pos = hand_bone_transform->get_position() +
        UnityEngine::Quaternion::op_Multiply(targ_rot, UnityEngine::Vector3{0.f, 0.f, 1.f}) * 0.175f;

    if (FingerSaber::BeginHandOverride(self)) {
        if (right) { modManager.menu_r_quaternion = targ_rot; modManager.menu_r_vector3 = targ_pos; }
        else { modManager.menu_l_quaternion = targ_rot; modManager.menu_l_vector3 = targ_pos; }
    }
    // Apply transform
    if (getModConfig().SmoothedMenuHands.GetValue()) // Smoothed in menu
    {
        UnityEngine::Quaternion *oldRot;
        UnityEngine::Vector3 *oldPos;
        if (self->node == UnityEngine::XR::XRNode::LeftHand)
        {
            oldRot = &modManager.menu_l_quaternion;
            oldPos = &modManager.menu_l_vector3;
        }
        else
        {
            oldRot = &modManager.menu_r_quaternion;
            oldPos = &modManager.menu_r_vector3;
        }
        // Smooth angles
        float anglediff = UnityEngine::Quaternion::Angle(*oldRot, targ_rot) / 40.0f;
        *oldRot = UnityEngine::Quaternion::Lerp(*oldRot, targ_rot, UnityEngine::Time::get_unscaledDeltaTime() * 10.0f * anglediff);
        self->_viewAnchorTransform->set_rotation(*oldRot);
        // Smooth position
        *oldPos = Vector3_Lerp(*oldPos, targ_pos, UnityEngine::Time::get_unscaledDeltaTime() * 35.0f);
        self->_viewAnchorTransform->set_position(*oldPos);
    }
    else // Apply normally
    {
        self->_viewAnchorTransform->set_rotation(targ_rot);
        self->_viewAnchorTransform->set_position(targ_pos);
    }
}

MAKE_HOOK_MATCH(
    OVRHand_Update,
    &GlobalNamespace::OVRHand::Update,
    void,
    GlobalNamespace::OVRHand* self)
{
    OVRHand_Update(self);
    if (self != modManager.rightOVRHand && self != modManager.leftOVRHand)
        return;

    // Read the hand components directly; the game now uses UnityXR for controllers.
    if (modManager.rightOVRHand && modManager.leftOVRHand)
    {
        modManager.update_LRHandIsTracked();
        modManager.update_LRHandClickRequested();
    }

    bool isEitherHandTracked = modManager.getEitherHandIsTracked();

    // Autopause on lost hands
    if ((modManager.pauseController != nullptr) &&
        // Hands not found
        (isEitherHandTracked == false) &&
        // Not yet paused
        (modManager.is_GamePaused == false) &&
        // In-game
        (modManager.is_scene_GameCore == true) &&
        // Autopause enabled
        (getModConfig().AutoPause.GetValue() == true) &&
        getModConfig().ModEnabled.GetValue())
    {
        modManager.pauseController->Pause();
    }

    // Checking any of the hand is tracked.
    if (isEitherHandTracked == false)
        return;

    // Both hand components update each frame. Process the pause edge only once.
    static int lastPauseFrame = -1;
    const int frame = UnityEngine::Time::get_frameCount();
    if (frame == lastPauseFrame)
        return;
    lastPauseFrame = frame;
    if (modManager.is_scene_GameCore && getModConfig().ModEnabled.GetValue())
    {
        auto getButton = static_cast<bool (*)(GlobalNamespace::OVRInput::Button, GlobalNamespace::OVRInput::Controller)>(&GlobalNamespace::OVRInput::GetDown);
        if (getButton(GlobalNamespace::OVRInput::Button::Start, GlobalNamespace::OVRInput::Controller::Hands))
        {
            if (modManager.pauseController)
            {
                if (modManager.is_GamePaused)
                    modManager.pauseController->Resume();
                else
                    modManager.pauseController->Pause();
            }
        }
    }
}

MAKE_HOOK_MATCH(
    UnityXRHelper_GetTriggerValue,
    &GlobalNamespace::UnityXRHelper::GetTriggerValue,
    float,
    GlobalNamespace::UnityXRHelper* self, UnityEngine::XR::XRNode node)
{
    const float nativeTrigger = UnityXRHelper_GetTriggerValue(self, node);
    const bool menuInput = !modManager.is_scene_GameCore || modManager.is_GamePaused || modManager.multiplayerGameFailed;
    const bool right = node == UnityEngine::XR::XRNode::RightHand;
    const bool left = node == UnityEngine::XR::XRNode::LeftHand;
    if (!menuInput || (!right && !left) || !modManager.getHandIsTracked(right))
        return nativeTrigger;

    const bool sourceRight = getModConfig().OtherHandClicks.GetValue() ? !right : right;
    const bool pinch = sourceRight ? modManager.getRHandClickRequested() : modManager.getLHandClickRequested();
    // Replace UnityXR's optical pinch, including its release. Keeping the native
    // value would press both hands when the other-hand option swaps the click,
    // allowing VRPointer.LateUpdate to select the pinching hand as well.
    return pinch ? 1.f : 0.f;
}

void FingerSaber::_Hook_menu_saber_functionality()
{
    INSTALL_HOOK(Logger, VRController_OnDisable);
    INSTALL_HOOK(Logger, UnityXRHelper_GetTriggerValue);
    INSTALL_HOOK_ORIG(Logger, VRController_Update);
    INSTALL_HOOK(Logger, OVRHand_Update);
}
