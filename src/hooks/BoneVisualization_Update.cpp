#include "FingerSaber.hpp"
#include "main.hpp"
#include "logging.hpp"

#include "GlobalNamespace/OVRSkeleton.hpp"
#include "GlobalNamespace/OVRSkeletonRenderer.hpp"
#include "GlobalNamespace/VRControllerTransformOffset.hpp"

#include "UnityEngine/Time.hpp"

#include "ModConfig.hpp"
#include "math.hpp"
MAKE_HOOK_MATCH(
    BoneVisualization_Update,
    &GlobalNamespace::OVRSkeletonRenderer::BoneVisualization::Update,
    void,
    GlobalNamespace::OVRSkeletonRenderer::BoneVisualization *self,

    float scale,
    bool shouldRender,
    bool shouldUseSystemGestureMaterial,
    GlobalNamespace::OVRSkeletonRenderer::ConfidenceBehavior confidenceBehavior,
    GlobalNamespace::OVRSkeletonRenderer::SystemGestureBehavior systemGestureBehavior)
{

    // Restore the original miniature-mode width for our skeletons only.
    UnityEngine::Material* material = self->RenderMaterial;
    float scale_in;
    if (material &&
        (material == modManager.leftHandSkeletonMat || material == modManager.rightHandSkeletonMat) &&
        modManager.is_scene_GameCore == true &&
        modManager.multiplayerGameFailed == false &&
        getModConfig().HandMode.GetValue() == false &&
        getModConfig().ModEnabled.GetValue() == true)
    {
        scale_in = 7.5f;
    }
    else
    {
        scale_in = scale;
    }

    BoneVisualization_Update(
        self,
        scale_in,
        shouldRender,
        shouldUseSystemGestureMaterial,
        confidenceBehavior,
        systemGestureBehavior);
}

MAKE_HOOK_MATCH(
    OVRSkeletonRenderer_Update,
    &GlobalNamespace::OVRSkeletonRenderer::Update,
    void,
    GlobalNamespace::OVRSkeletonRenderer *self)

{

    // Keep SDK confidence visibility current. Only hide our own renderers.
    OVRSkeletonRenderer_Update(self);
    const bool right = self == modManager.rightOVRSkeletonRenderer;
    if ((right || self == modManager.leftOVRSkeletonRenderer) &&
        (!getModConfig().handRendering.GetValue() || !modManager.getHandIsTracked(right))) {
        modManager.disable_skeletonRender_lines(self);
    }
}

MAKE_HOOK_MATCH(
    OVRSkeleton_UpdateSkeleton,
    &GlobalNamespace::OVRSkeleton::UpdateSkeleton,
    void,
    GlobalNamespace::OVRSkeleton *self)
{

    OVRSkeleton_UpdateSkeleton(self);

    if (self != modManager.rightOVRSkeleton && self != modManager.leftOVRSkeleton)
        return;

    // Dont move controllers in game when mod disabled
    if (getModConfig().ModEnabled.GetValue() == false)
        return;

    // ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    // ~~~~~~~~~~~~~~~~~~~~~~~~~~ In game ~~~~~~~~~~~~~~~~~~~~~~~~~~
    // ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    if ( // Check if we are in game
        (modManager.is_scene_GameCore == false) ||
        (modManager.is_GamePaused == true) ||
        (modManager.multiplayerGameFailed == true) ||
        // Check whether the vrcontroller pointers are valid.
        // They get invalidated after a scene change.
        (modManager.vrcontroller_l == nullptr) ||
        (modManager.vrcontroller_r == nullptr) ||
        !modManager.vrcontroller_l->_viewAnchorTransform ||
        !modManager.vrcontroller_r->_viewAnchorTransform)
    {
        return;
    }

    const bool rightSaber = modManager.rightOVRSkeleton == self;
    auto vrcntrl = rightSaber ? modManager.vrcontroller_r : modManager.vrcontroller_l;
    const bool handMode = getModConfig().HandMode.GetValue();
    const bool sourceRight = handMode ? rightSaber :
        (rightSaber ? !modManager.rightHand_isTargetHandLeft : modManager.leftHand_isTargetHandRight);
    auto skeleton = sourceRight ? modManager.rightOVRSkeleton : modManager.leftOVRSkeleton;
    auto hand = sourceRight ? modManager.rightOVRHand : modManager.leftOVRHand;
    if (!hand || !modManager.getHandIsTracked(sourceRight)) return;
    auto bone = handMode ? FingerSaber::GetWristTransform(skeleton) :
        FingerSaber::GetBoneTransform(skeleton, (int)(rightSaber ? modManager.rightTargetBone : modManager.leftTargetBone));
    if (!bone) return;
    auto targ_rot = FingerSaber::GetSaberRotation(skeleton, bone);
    auto targ_pos = bone->get_position() +
        UnityEngine::Quaternion::op_Multiply(targ_rot, UnityEngine::Vector3{0.f, 0.f, 1.f}) * (handMode ? 0.15f : -0.15f);
    FingerSaber::BeginHandOverride(vrcntrl);
    // Apply transform
    vrcntrl->_viewAnchorTransform->set_rotation(targ_rot);
    vrcntrl->_viewAnchorTransform->set_position(targ_pos);
}

void FingerSaber::_Hook_BoneVisualization_Update()
{
    INSTALL_HOOK(Logger, BoneVisualization_Update);
    INSTALL_HOOK(Logger, OVRSkeleton_UpdateSkeleton);
    INSTALL_HOOK(Logger, OVRSkeletonRenderer_Update);
}