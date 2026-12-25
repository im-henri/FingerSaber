#pragma once

namespace FingerSaberTracking {
    constexpr int SanitizeTarget(int target) {
        return target >= 0 && target < 10 ? target : 1;
    }

    constexpr int TipBone(int target, bool openXR) {
        const int finger = SanitizeTarget(target) % 5;
        return openXR ? (finger + 1) * 5 : 19 + finger;
    }

    constexpr int WristBone(bool openXR) { return openXR ? 1 : 0; }
}
