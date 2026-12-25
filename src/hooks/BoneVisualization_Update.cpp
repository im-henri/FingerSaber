#include "FingerSaber.hpp"

#if FINGERSABER_OCULUS_HAND_TRACKING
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

    modManager.ApplyGameplayHandPose(self == modManager.rightOVRSkeleton);
}

void FingerSaber::_Hook_BoneVisualization_Update()
{
    INSTALL_HOOK(Logger, BoneVisualization_Update);
    INSTALL_HOOK(Logger, OVRSkeleton_UpdateSkeleton);
    INSTALL_HOOK(Logger, OVRSkeletonRenderer_Update);
}
#endif
