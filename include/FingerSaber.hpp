#pragma once

#include "main.hpp"
#include "HandTrackingBackends.hpp"
#include "OpenXRHandTracking.hpp"
#include <array>

namespace UnityEngine { class LineRenderer; class Material; }


#if FINGERSABER_OCULUS_HAND_TRACKING
#include "GlobalNamespace/OVRSkeleton.hpp"
#include "GlobalNamespace/OVRBone.hpp"
#include "GlobalNamespace/OVRPlugin.hpp"
#include "GlobalNamespace/OVRHand.hpp"
#endif

#include "GlobalNamespace/Saber.hpp"

#include "GlobalNamespace/PauseController.hpp"
#include "UnityEngine/Color.hpp"

#include "UnityEngine/Vector3.hpp"
#include "UnityEngine/Quaternion.hpp"

#include "GlobalNamespace/SaberManager.hpp"
#include "GlobalNamespace/MultiplayerSpectatorController.hpp"
#include "GlobalNamespace/VRController.hpp"

class FingerSaber
{
public:
    void InstallHooks();

    // --- Public Methods ---

    void _InitializeHands(bool preserveParent = false);
    void UpdateTracking();
    void UpdateHandActions();
    void ApplyGameplayHandPose(bool rightSaber);
    FingerSaberTracking::ControllerPose ControllerPoseFor(bool right) const;
    bool TryGetHandPose(bool right, bool wrist, int target, UnityEngine::Vector3& position, UnityEngine::Quaternion& rotation);
    bool isUsingOpenXR() const { return _usingOpenXR; }

#if FINGERSABER_OCULUS_HAND_TRACKING
    // Creates the legacy Oculus hand components.
    void _InitializeOculusHands();
#endif
    // Destroy FingerSaber's hand objects and release controller overrides.
    void _DestroyHands();

    void ChangeRightSkeletonRendererColor(UnityEngine::Color col);
    void ChangeLeftSkeletonRendererColor(UnityEngine::Color col);

    void createNewSkeletonMaterials();

    inline bool getRHandClickRequested() { return _rHandClickRequested; }
    inline bool getLHandClickRequested() { return _lHandClickRequested; }

    inline bool getHandIsTracked(bool right) { return right ? _rHandIsTracked : _lHandIsTracked; }
    static bool BeginHandOverride(GlobalNamespace::VRController* controller);
    static void RestoreControllerOffset(GlobalNamespace::VRController* controller);

    inline bool getEitherHandIsTracked() { return _lHandIsTracked || _rHandIsTracked; }

#if FINGERSABER_OCULUS_HAND_TRACKING
    void update_LRHandIsTracked();
    void update_LRHandClickRequested();
#endif

    void update_LRTargetBone();
#if FINGERSABER_OCULUS_HAND_TRACKING
    static UnityEngine::Transform* GetBoneTransform(GlobalNamespace::OVRSkeleton* skeleton, int bone);
    static UnityEngine::Transform* GetWristTransform(GlobalNamespace::OVRSkeleton* skeleton);

    static UnityEngine::Quaternion GetSaberRotation(GlobalNamespace::OVRSkeleton* skeleton, UnityEngine::Transform* bone);

    void disable_skeletonRender_lines(GlobalNamespace::OVRSkeletonRenderer *skeletonRenderer);
#endif

    void update_scoreSubmission();

    // Public variables
    bool is_scene_GameCore = false;
    bool is_GamePaused = false;


#if FINGERSABER_OCULUS_HAND_TRACKING
    GlobalNamespace::OVRSkeleton::BoneId rightTargetBone = 0;
    GlobalNamespace::OVRSkeleton::BoneId leftTargetBone = 0;
#endif
    bool leftHand_isTargetHandRight = false;
    bool rightHand_isTargetHandLeft = false;

    GlobalNamespace::PauseController *pauseController = nullptr;

    UnityEngine::GameObject *handTrackingObjectsParent = nullptr;

#if FINGERSABER_OCULUS_HAND_TRACKING
    GlobalNamespace::OVRHand *rightOVRHand = nullptr;
    GlobalNamespace::OVRHand *leftOVRHand = nullptr;
    GlobalNamespace::OVRSkeleton *rightOVRSkeleton = nullptr;
    GlobalNamespace::OVRSkeleton *leftOVRSkeleton = nullptr;

    GlobalNamespace::OVRSkeletonRenderer *rightOVRSkeletonRenderer = nullptr;
    GlobalNamespace::OVRSkeletonRenderer *leftOVRSkeletonRenderer = nullptr;

#endif

    UnityEngine::Material *rightHandSkeletonMat = nullptr;
    UnityEngine::Material *leftHandSkeletonMat = nullptr;

    UnityEngine::Quaternion menu_l_quaternion = UnityEngine::Quaternion(0.0f, 0.0f, 0.0f, 1.0f);
    UnityEngine::Quaternion menu_r_quaternion = UnityEngine::Quaternion(0.0f, 0.0f, 0.0f, 1.0f);
    UnityEngine::Vector3 menu_l_vector3 = UnityEngine::Vector3(0.0f, 0.0f, 0.0f);
    UnityEngine::Vector3 menu_r_vector3 = UnityEngine::Vector3(0.0f, 0.0f, 0.0f);

    GlobalNamespace::VRController *vrcontroller_r = nullptr;
    GlobalNamespace::VRController *vrcontroller_l = nullptr;

    // In multiplayer, there are many sabers. These help detect
    // local player sabers.
    GlobalNamespace::Saber *local_player_saber_l = nullptr;
    GlobalNamespace::Saber *local_player_saber_r = nullptr;
    // Also needed for multiplayer. When player dies, must enable
    // the menu saber movement again.
    bool multiplayerGameFailed = false;
    GlobalNamespace::MultiplayerSpectatorController *mp_spectatorController = nullptr;

private:
    void _InitializeOpenXRHands();
    void UpdateOpenXRVisuals(const FingerSaberTracking::TrackingSample& sample);
    bool _usingOpenXR = false;
    int _lastTrackingFrame = -1;
    int _retryInitializationFrame = 0;
    FingerSaberTracking::TrackingSample _xrSample{};
    std::array<std::array<UnityEngine::Transform*, XR_HAND_JOINT_COUNT_EXT>, 2> _xrJoints{};
    std::array<std::array<UnityEngine::LineRenderer*, XR_HAND_JOINT_COUNT_EXT>, 2> _xrLines{};
    bool _rHandClickRequested = false;
    bool _lHandClickRequested = false;

    bool _rHandIsTracked = false;
    bool _lHandIsTracked = false;

    // Hook Install Calls
    void _Hook_SceneManager_SetActiveScene();
    void _Hook_MultiplayerSpectatorController_SwitchToSpectatingSpot();
    void _Hook_SaberModelController_Init();
    void _Hook_GamePause_Pause();
    void _Hook_GamePause_WillResume();
    void _Hook_MultiplayerLocalActivePlayerGameplayManager_PerformPlayerFail();
#if FINGERSABER_OCULUS_HAND_TRACKING
    void _Hook_BoneVisualization_Update();
#endif

    void _Hook_menu_saber_functionality();
};

extern FingerSaber modManager;
