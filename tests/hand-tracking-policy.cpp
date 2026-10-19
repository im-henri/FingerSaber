#include "HandTrackingPolicy.hpp"
using namespace FingerSaberTracking;

// Both same-hand and opposite-hand selections must name the same fingertip.
constexpr bool CheckFingerMappings() {
    constexpr int ovr[] = {19, 20, 21, 22, 23, 19, 20, 21, 22, 23};
    constexpr int xr[] = {5, 10, 15, 20, 25, 5, 10, 15, 20, 25};
    for (int target = 0; target < 10; ++target) {
        if (TipBone(target, false) != ovr[target] || TipBone(target, true) != xr[target])
            return false;
    }
    return true;
}
static_assert(CheckFingerMappings());
static_assert(WristBone(false) == 0);
static_assert(WristBone(true) == 1);
static_assert(SanitizeTarget(-1) == 1);
static_assert(SanitizeTarget(10) == 1);
static_assert(SanitizeTarget(2147483647) == 1);
static_assert(SanitizeTarget(-2147483647 - 1) == 1);
static_assert(TipBone(-1, false) == 20);
static_assert(TipBone(10, true) == 10);
