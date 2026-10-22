#include "HandTrackingDriver.hpp"
#include "FingerSaber.hpp"
#include "UnityEngine/GameObject.hpp"

DEFINE_TYPE(FingerSaberTracking, HandTrackingDriver);

void FingerSaberTracking::HandTrackingDriver::Update() {
    UnityEngine::GameObject* object = get_gameObject();
    if (object == modManager.handTrackingObjectsParent) modManager.UpdateTracking();
}

void FingerSaberTracking::HandTrackingDriver::LateUpdate() {
    UnityEngine::GameObject* object = get_gameObject();
    if (object != modManager.handTrackingObjectsParent) return;
    modManager.ApplyGameplayHandPose(false);
    modManager.ApplyGameplayHandPose(true);
}
