#include "FingerSaber.hpp"
#include "main.hpp"
#include "logging.hpp"
#include "ModConfig.hpp"

#include "GlobalNamespace/SaberModelController.hpp"
#include "GlobalNamespace/Saber.hpp"
#include "GlobalNamespace/SaberType.hpp"
#include "GlobalNamespace/PauseController.hpp"
#include "GlobalNamespace/ColorManager.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Camera.hpp"

namespace {
    constexpr float miniatureScale = 6.5f;

    UnityEngine::Transform* FindPlayerRig(UnityEngine::Transform* transform) {
        for (auto ancestor = transform; ancestor; ancestor = ancestor->get_parent()) {
            if (ancestor->get_name() == "VRGameCore") return ancestor;
        }
        return nullptr;
    }
}

MAKE_HOOK_MATCH(
    SaberModelController_Init,
    &GlobalNamespace::SaberModelController::Init,
    void,
    GlobalNamespace::SaberModelController* self,
    UnityEngine::Transform* parent,
    GlobalNamespace::Saber* saber,
    UnityEngine::Color trailTintColor,
    StringW modelName
) {
    SaberModelController_Init(self, parent, saber, trailTintColor, modelName);
    if (!modManager.is_scene_GameCore || !saber) return;

    // Trail-reference objects add another level in recent game versions.
    // Match the camera's rig instead of assuming a fixed saber ancestry depth;
    // remote-player and preview sabers must not resize the local rig.
    auto rig = FindPlayerRig(parent);
    auto camera = UnityEngine::Camera::get_main();
    if (!rig || !camera || FindPlayerRig(camera->get_transform()) != rig) return;

    modManager.is_GamePaused = false;
    if (saber->get_saberType() == GlobalNamespace::SaberType::SaberB) {
        modManager.ChangeRightSkeletonRendererColor(self->_colorManager->ColorForSaberType(GlobalNamespace::SaberType::SaberB));
        modManager.local_player_saber_r = saber;
    } else if (saber->get_saberType() == GlobalNamespace::SaberType::SaberA) {
        modManager.ChangeLeftSkeletonRendererColor(self->_colorManager->ColorForSaberType(GlobalNamespace::SaberType::SaberA));
        modManager.local_player_saber_l = saber;
    }

    if (!getModConfig().ModEnabled.GetValue() || !modManager.handTrackingObjectsParent) return;

    const bool miniature = !getModConfig().HandMode.GetValue();
    if (miniature) {
        // Keep gameplay sabers at their original world size under the enlarged rig.
        constexpr float saberScale = 1.f / miniatureScale;
        saber->get_transform()->set_localScale(UnityEngine::Vector3{saberScale, saberScale, saberScale});
    }

    auto hands = modManager.handTrackingObjectsParent->get_transform();
    // The container is recreated on scene changes. Its parent marks completed
    // setup, so either saber can initialize the view without double-offsetting it.
    UnityEngine::Transform* handParent = hands->get_parent();
    if (handParent == rig) return;

    auto pauseObject = UnityEngine::GameObject::Find("PauseController");
    if (pauseObject) modManager.pauseController = pauseObject->GetComponent<GlobalNamespace::PauseController*>();

    if (miniature) {
        rig->set_localScale(UnityEngine::Vector3{miniatureScale, miniatureScale, miniatureScale});
        const float headLevel = camera->get_transform()->get_position().y;
        const float platformLevel = headLevel + miniatureScale * getModConfig().PlatformHeightOffsetMeters.GetValue();
        const float platformDistance = miniatureScale * getModConfig().PlatformDistanceOffsetMeters.GetValue();
        auto position = rig->get_position();
        position.y -= platformLevel;
        position.z += platformDistance;
        rig->set_position(position);
        INFO("Miniature view initialized: scale={} rig=({},{},{})", miniatureScale, position.x, position.y, position.z);
    }

    // Optical poses and the camera share the same tracking origin and scale.
    // Following the rig also preserves movement from Noodle Extensions.
    hands->SetParent(rig, false);
    hands->set_localPosition(UnityEngine::Vector3{0.f, 0.f, 0.f});
    hands->set_localRotation(UnityEngine::Quaternion{0.f, 0.f, 0.f, 1.f});
    hands->set_localScale(UnityEngine::Vector3{1.f, 1.f, 1.f});
}

void FingerSaber::_Hook_SaberModelController_Init() {
    INSTALL_HOOK(Logger, SaberModelController_Init);
}
