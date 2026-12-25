#include "FingerSaber.hpp"

#include "ModConfig.hpp"
#include "HandTrackingPolicy.hpp"

#if FINGERSABER_OCULUS_HAND_TRACKING
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/OVRManager.hpp"
#endif

#include "UnityEngine/Transform.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Component.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/PrimitiveType.hpp"

#include "GlobalNamespace/ColorScheme.hpp"
#include "GlobalNamespace/ColorManager.hpp"
#include "GlobalNamespace/ColorManagerInstaller.hpp"
#include "GlobalNamespace/ColorSchemeSO.hpp"
#include "GlobalNamespace/PlayerData.hpp"

#include "GlobalNamespace/SaberType.hpp"
#include "GlobalNamespace/ColorSchemesSettings.hpp"
#include "System/Collections/Generic/Dictionary_2.hpp"

#include <sstream>
#include <string>

#if FINGERSABER_OCULUS_HAND_TRACKING
#include "GlobalNamespace/OVRPlugin.hpp"
#include "GlobalNamespace/OVRHand.hpp"
#endif

#include "GlobalNamespace/FirstPersonFlyingController.hpp"
#include "GlobalNamespace/VRController.hpp"
#if FINGERSABER_OCULUS_HAND_TRACKING
#include "GlobalNamespace/OVRCameraRig.hpp"
#endif

#if FINGERSABER_OCULUS_HAND_TRACKING
#include "GlobalNamespace/OVRSkeleton.hpp"
#include "GlobalNamespace/OVRSkeletonRenderer.hpp"
#include "GlobalNamespace/OVRBone.hpp"
#endif

#include "UnityEngine/EventSystems/PointerInputModule.hpp"
#include "VRUIControls/VRInputModule.hpp"
#include "GlobalNamespace/TimeHelper.hpp"

#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Time.hpp"

#include "System/Collections/Generic/List_1.hpp"
#include "System/Collections/Generic/IList_1.hpp"
#include "System/Collections/ObjectModel/ReadOnlyCollection_1.hpp"

#include "UnityEngine/LineRenderer.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Color.hpp"

#include "UnityEngine/Resources.hpp"

#include "UnityEngine/RenderSettings.hpp"
#include "UnityEngine/Shader.hpp"

#include "logging.hpp"

#include "metacore-bs/game.hpp"

FingerSaber modManager;
extern modloader::ModInfo modInfo;

void FingerSaber::InstallHooks()
{
    _Hook_SceneManager_SetActiveScene();
    _Hook_MultiplayerSpectatorController_SwitchToSpectatingSpot();
    _Hook_SaberModelController_Init();
    _Hook_GamePause_Pause();
    _Hook_GamePause_WillResume();
    _Hook_MultiplayerLocalActivePlayerGameplayManager_PerformPlayerFail();
#if FINGERSABER_OCULUS_HAND_TRACKING
    _Hook_BoneVisualization_Update();
#endif

    _Hook_menu_saber_functionality();
}

#if FINGERSABER_OCULUS_HAND_TRACKING
const UnityEngine::Color defaultRightColor{0.156863, 0.556863, 0.823529, 1.000000};
const UnityEngine::Color defaultLeftColor{0.784314, 0.078431, 0.078431, 1.000000};

#endif

void FingerSaber::update_scoreSubmission()
{
    MetaCore::Game::SetScoreSubmission(modInfo.id, !getModConfig().ModEnabled.GetValue());
}

void FingerSaber::_DestroyHands()
{
    if (vrcontroller_r) RestoreControllerOffset(vrcontroller_r);
    if (vrcontroller_l) RestoreControllerOffset(vrcontroller_l);
    auto old_HandTracking_container = UnityEngine::GameObject::Find("HandTracking_container");
    if (old_HandTracking_container)
    {
        UnityEngine::GameObject::Destroy(old_HandTracking_container);
    }

    // Regardless if destroy was initiated or not, we can assure that the handTrackingObject is nullptr,
    // as HandTracking_container is created with DontDestroyOnLoad option -> If they exists they must either exists in scene.
    _xrJoints = {};
    _xrLines = {};
    _xrSample = {};
    handTrackingObjectsParent = nullptr;
#if FINGERSABER_OCULUS_HAND_TRACKING
    rightOVRHand = nullptr;
    leftOVRHand = nullptr;
    rightOVRSkeleton = nullptr;
    leftOVRSkeleton = nullptr;
    rightOVRSkeletonRenderer = nullptr;
    leftOVRSkeletonRenderer = nullptr;
#endif

    _rHandIsTracked = _lHandIsTracked = false;
    _rHandClickRequested = _lHandClickRequested = false;
}

#if FINGERSABER_OCULUS_HAND_TRACKING
void FingerSaber::_InitializeOculusHands()
{
    _usingOpenXR = false;
    INFO("Initializing Oculus hand tracking");

    // Only create the material if it did not exist yet
    if (leftHandSkeletonMat == nullptr || rightHandSkeletonMat == nullptr)
    {
        createNewSkeletonMaterials();
    }

    this->_DestroyHands();
    if (!leftHandSkeletonMat || !rightHandSkeletonMat)
        return;

    // Beat Saber uses UnityXR and may never configure OVRManager's hand format.
    // OVRHand rejects otherwise valid samples when the native format differs
    // from OVRRuntimeSettings. Negotiate that format through the SDK first.
    const auto skeletonVersion = GlobalNamespace::OVRHand::get_GlobalHandSkeletonVersion();
    const auto pluginVersion = GlobalNamespace::OVRPlugin::get_HandSkeletonVersion();
    if (pluginVersion != skeletonVersion) {
        const bool configured = GlobalNamespace::OVRPlugin::SetHandSkeletonVersion(skeletonVersion);
        INFO("Hand skeleton format: native={} requested={} configured={}",
             (int)pluginVersion, (int)skeletonVersion, configured);
        if (!configured) return;
    }

    handTrackingObjectsParent = UnityEngine::GameObject::New_ctor(("HandTracking_container"));
    UnityEngine::GameObject::DontDestroyOnLoad(handTrackingObjectsParent);

    // ---

    auto rightHandAnchor = UnityEngine::GameObject::New_ctor(("rightHandAnchor"));
    rightHandAnchor->get_transform()->set_parent(handTrackingObjectsParent->get_transform());

    auto rightHandTrackingGo = UnityEngine::GameObject::New_ctor(("rightHandTracking"));
    rightHandTrackingGo->get_transform()->set_parent(rightHandAnchor->get_transform());

    rightHandTrackingGo->SetActive(false);
    rightOVRHand = rightHandTrackingGo->AddComponent<GlobalNamespace::OVRHand *>();
    rightOVRHand->HandType = GlobalNamespace::OVRHand::Hand::HandRight;

    rightOVRSkeleton = rightHandTrackingGo->AddComponent<GlobalNamespace::OVRSkeleton *>();
    rightOVRSkeleton->_skeletonType = rightOVRHand->OVRSkeleton_IOVRSkeletonDataProvider_GetSkeletonType();
    rightOVRSkeleton->_updateRootPose = true;

    this->rightOVRSkeletonRenderer = rightHandTrackingGo->AddComponent<GlobalNamespace::OVRSkeletonRenderer *>();
    rightHandSkeletonMat->SetColor("_Color", defaultRightColor);
    rightOVRSkeletonRenderer->_skeletonMaterial = rightHandSkeletonMat;
    rightOVRSkeletonRenderer->_systemGestureMaterial = rightHandSkeletonMat;
    rightHandTrackingGo->SetActive(true);

    INFO("Right Handtracking stuff initialized");

    // ---

    UnityEngine::GameObject *leftHandAnchor = UnityEngine::GameObject::New_ctor(("leftHandAnchor"));
    leftHandAnchor->get_transform()->set_parent(handTrackingObjectsParent->get_transform());

    auto leftHandTrackingGo = UnityEngine::GameObject::New_ctor(("leftHandTracking"));
    leftHandTrackingGo->get_transform()->set_parent(leftHandAnchor->get_transform());

    leftHandTrackingGo->SetActive(false);
    leftOVRHand = leftHandTrackingGo->AddComponent<GlobalNamespace::OVRHand *>();
    leftOVRHand->HandType = GlobalNamespace::OVRHand::Hand::HandLeft;

    leftOVRSkeleton = leftHandTrackingGo->AddComponent<GlobalNamespace::OVRSkeleton *>();
    leftOVRSkeleton->_skeletonType = leftOVRHand->OVRSkeleton_IOVRSkeletonDataProvider_GetSkeletonType();
    leftOVRSkeleton->_updateRootPose = true;

    this->leftOVRSkeletonRenderer = leftHandTrackingGo->AddComponent<GlobalNamespace::OVRSkeletonRenderer *>();
    leftHandSkeletonMat->SetColor(("_Color"), defaultLeftColor);
    leftOVRSkeletonRenderer->_skeletonMaterial = leftHandSkeletonMat;
    leftOVRSkeletonRenderer->_systemGestureMaterial = leftHandSkeletonMat;
    leftHandTrackingGo->SetActive(true);

    update_LRTargetBone();
    INFO("Left Handtracking stuff initialized");
}

#endif

void FingerSaber::createNewSkeletonMaterials()
{
    // ArrayW::front(predicate) no longer returns an optional and dereferences
    // end() on a miss. Startup scenes may not have loaded SimpleLit yet.
    UnityEngine::Shader* simpleLit = nullptr;
    // TODO: Just use shader find?
    for (auto shader : UnityEngine::Resources::FindObjectsOfTypeAll<UnityEngine::Shader*>()) {
        if (shader && shader->get_name() == "Custom/SimpleLit") {
            simpleLit = shader;
            break;
        }
    }
    if (!simpleLit) {
        INFO("SimpleLit shader not loaded yet; deferring hand initialization");
        return;
    }
    leftHandSkeletonMat = UnityEngine::Material::New_ctor(simpleLit);
    rightHandSkeletonMat = UnityEngine::Material::New_ctor(simpleLit);

    // The no-keyword SimpleLit pass is color * max(nominal light * multiplier,
    // minimum ambient), with zero bloom alpha. Keep bones visible in dark maps.
    for (auto material : {leftHandSkeletonMat, rightHandSkeletonMat}) {
        material->SetFloat("_AmbientMultiplier", 0.f);
        material->SetFloat("_AmbientMinimalValue", 1.f);
        material->SetFloat("_Metallic", 0.f);
    }
}

void FingerSaber::ChangeRightSkeletonRendererColor(UnityEngine::Color col)
{
    if (rightHandSkeletonMat)
        rightHandSkeletonMat->SetColor(("_Color"), col);
}
void FingerSaber::ChangeLeftSkeletonRendererColor(UnityEngine::Color col)
{
    if (leftHandSkeletonMat)
        leftHandSkeletonMat->SetColor(("_Color"), col);
}

#if FINGERSABER_OCULUS_HAND_TRACKING
void FingerSaber::update_LRHandIsTracked()
{
    // TODO: Not sure about this one, will need a review
    auto opticalHand = [](GlobalNamespace::OVRHand* hand, bool right) {
        if (!hand || !hand->IsTracked || !hand->IsDataValid) return false;
        const auto node = right ? GlobalNamespace::OVRPlugin::Node::HandRight : GlobalNamespace::OVRPlugin::Node::HandLeft;
        const auto controller = right ? GlobalNamespace::OVRPlugin::Node::ControllerRight : GlobalNamespace::OVRPlugin::Node::ControllerLeft;
        return !GlobalNamespace::OVRPlugin::AreHandPosesGeneratedByControllerData(GlobalNamespace::OVRPlugin::Step::Render, node) &&
            !GlobalNamespace::OVRPlugin::GetControllerIsInHand(GlobalNamespace::OVRPlugin::Step::Render, controller);
    };
    _rHandIsTracked = opticalHand(rightOVRHand, true);
    _lHandIsTracked = opticalHand(leftOVRHand, false);
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
    // Bounded diagnostics, excluded from normal builds.
    static int nextFrame = 0;
    static int samples = 0;
    const int frame = UnityEngine::Time::get_frameCount();
    if (frame >= nextFrame && samples < 90) {
        nextFrame = frame + 120;
        ++samples;
        for (bool right : {false, true}) {
            auto hand = right ? rightOVRHand : leftOVRHand;
            auto skeleton = right ? rightOVRSkeleton : leftOVRSkeleton;
            if (!hand || !skeleton) continue;
            auto p = skeleton->get_transform()->get_position();
            INFO("POSE hand={} tracked={} valid={} skeletonType={} initialized={} bones={} pos=({},{},{}) game={}",
                right ? "R" : "L", hand->IsTracked, hand->IsDataValid, (int)skeleton->_skeletonType,
                skeleton->IsInitialized, skeleton->_bones ? skeleton->_bones->Count : -1,
                p.x, p.y, p.z, is_scene_GameCore);
        }
    }
#endif
}
void FingerSaber::update_LRHandClickRequested()
{
    _rHandClickRequested = _rHandIsTracked && rightOVRHand->GetFingerIsPinching(GlobalNamespace::OVRHand::HandFinger::Index);
    _lHandClickRequested = _lHandIsTracked && leftOVRHand->GetFingerIsPinching(GlobalNamespace::OVRHand::HandFinger::Index);
}

void FingerSaber::disable_skeletonRender_lines(GlobalNamespace::OVRSkeletonRenderer *skeletonRenderer)
{
    if (skeletonRenderer == nullptr || !skeletonRenderer->_boneVisualizations)
        return;

    for (int i = 0; i < skeletonRenderer->_boneVisualizations->Count; i++)
    {
        auto line = skeletonRenderer->_boneVisualizations->get_Item(i)->Line;
        line->enabled = false;
    }
}

namespace {
    bool IsOpenXR(GlobalNamespace::OVRSkeleton* skeleton) {
        return skeleton &&
            (skeleton->_skeletonType == GlobalNamespace::OVRSkeleton::SkeletonType::XRHandLeft ||
             skeleton->_skeletonType == GlobalNamespace::OVRSkeleton::SkeletonType::XRHandRight);
    }
}

UnityEngine::Transform* FingerSaber::GetBoneTransform(GlobalNamespace::OVRSkeleton* skeleton, int bone) {
    // Maybe remove this check
    if (!skeleton || !skeleton->IsInitialized || !skeleton->_bones ||
        bone < 0 || bone >= skeleton->_bones->Count)
        return nullptr;
    auto entry = skeleton->_bones->get_Item(bone);
    return entry ? entry->get_Transform() : nullptr;
}

UnityEngine::Transform* FingerSaber::GetWristTransform(GlobalNamespace::OVRSkeleton* skeleton) {
    return GetBoneTransform(skeleton, FingerSaberTracking::WristBone(IsOpenXR(skeleton)));
}

UnityEngine::Quaternion FingerSaber::GetSaberRotation(GlobalNamespace::OVRSkeleton* skeleton, UnityEngine::Transform* bone) {
    // OpenXR joints already point along Unity forward after SDK conversion.
    // Legacy OVR joints use mirrored X-forward axes.
    const auto rotation = bone->get_rotation();
    if (IsOpenXR(skeleton)) return rotation;
    const bool left = skeleton->_skeletonType == GlobalNamespace::OVRSkeleton::SkeletonType::HandLeft;
    return UnityEngine::Quaternion::op_Multiply(rotation, UnityEngine::Quaternion::Euler(left ? 180.f : 0.f, 90.f, 0.f));
}

#endif

void FingerSaber::update_LRTargetBone()
{
    const int leftTarget = FingerSaberTracking::SanitizeTarget(getModConfig().LeftHandTargetIdx.GetValue());
    const int rightTarget = FingerSaberTracking::SanitizeTarget(getModConfig().RightHandTargetIdx.GetValue());
    leftHand_isTargetHandRight = leftTarget >= 5;
    rightHand_isTargetHandLeft = rightTarget >= 5;
#if FINGERSABER_OCULUS_HAND_TRACKING
    leftTargetBone = FingerSaberTracking::TipBone(leftTarget, IsOpenXR(leftHand_isTargetHandRight ? rightOVRSkeleton : leftOVRSkeleton));
    rightTargetBone = FingerSaberTracking::TipBone(rightTarget, IsOpenXR(rightHand_isTargetHandLeft ? leftOVRSkeleton : rightOVRSkeleton));
#endif
}
