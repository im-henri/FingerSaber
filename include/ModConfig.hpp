#pragma once

#include "config-utils/config-utils.hpp"

DECLARE_CONFIG(ModConfig) {
    CONFIG_VALUE(PlatformHeightOffsetMeters,   float, "platformHeightOffsetMeters",   -0.34);
    CONFIG_VALUE(PlatformDistanceOffsetMeters, float, "platformDistanceOffsetMeters", -0.25);

    // Legacy values: 0 = Auto, 1 = OpenXR, 2 = Oculus.
    // Retained for config compatibility; OpenXR is forced while Oculus is compiled out.
    CONFIG_VALUE(TrackingBackend, int, "TrackingBackend", 1);

    CONFIG_VALUE(AutoPause, bool, "AutoPause", true);

    CONFIG_VALUE(handRendering, bool, "handRendering", true);
    CONFIG_VALUE(OtherHandClicks, bool, "OtherHandClicks", false);
    CONFIG_VALUE(ModEnabled, bool, "ModEnabled", true);
    CONFIG_VALUE(HandMode, bool, "HandMode", false);
    CONFIG_VALUE(SmoothedMenuHands, bool, "SmoothedMenuHands", true);
    CONFIG_VALUE(LeftHandTargetIdx,  int, "LeftHandTargetIdx",  1);
    CONFIG_VALUE(RightHandTargetIdx, int, "RightHandTargetIdx", 1);
};