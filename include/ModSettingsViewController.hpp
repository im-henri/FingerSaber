
#pragma once
#include "HMUI/ViewController.hpp"
#include "bsml/shared/BSML/Components/Settings/ToggleSetting.hpp"

#include "custom-types/shared/macros.hpp"

DECLARE_CLASS_CODEGEN(FingerSaberSettings, ModSettingsViewController, HMUI::ViewController) {
    DECLARE_INSTANCE_FIELD(UnityW<BSML::ToggleSetting>, modEnabledToggle);
    DECLARE_INSTANCE_FIELD(UnityW<BSML::ToggleSetting>, handsOnlyToggle);
    DECLARE_INSTANCE_FIELD(UnityW<BSML::ToggleSetting>, handRenderingToggle);

    DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::ViewController::DidActivate, bool firstActivation, bool addedToHierarchy, bool screenSystemEnabling);
    DECLARE_OVERRIDE_METHOD_MATCH(void, DidDeactivate, &HMUI::ViewController::DidDeactivate, bool removedFromHierarchy, bool screenSystemDisabling);
};