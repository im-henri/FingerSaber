#pragma once
#include "OpenXRHandTracking.hpp"
#include <vector>

namespace FingerSaberTracking {
    class OpenXRHandInteraction {
    public:
        void SetInstance(XrInstance instance, PFN_xrGetInstanceProcAddr resolver, bool enabled);
        void DestroyInstance(XrInstance instance);
        XrActionSet ActionSet();
        XrActionSet ActiveActionSet(XrSession session);
        void SuggestBindings(XrInstance instance, PFN_xrSuggestInteractionProfileBindings suggest);
        void MergeBindings(const XrInteractionProfileSuggestedBinding& info, std::vector<XrActionSuggestedBinding>& bindings);
        void Attached(XrSession session);
        void ReadActions(XrSession session, bool synced);
        void EndSession(XrSession session);
        bool Apply(XrSession session, TrackingSample& sample);

    private:
        void Clear();
        template<class T> bool Resolve(const char* name, T& function) {
            const auto result = resolver_(instance_, name, reinterpret_cast<PFN_xrVoidFunction*>(&function));
            FSXR_LOG("actions resolve {} instance=0x{:x} result={} ({}) function=0x{:x}", name,
                Diagnostics::Address(instance_), Diagnostics::Result(result), (int)result, Diagnostics::Address(function));
            return XR_SUCCEEDED(result) && function;
        }
        std::mutex mutex_;
        XrInstance instance_ = XR_NULL_HANDLE;
        XrSession session_ = XR_NULL_HANDLE;
        PFN_xrGetInstanceProcAddr resolver_ = nullptr;
        PFN_xrDestroyActionSet destroy_ = nullptr;
        PFN_xrGetActionStateBoolean getBoolean_ = nullptr;
        PFN_xrGetActionStateFloat getFloat_ = nullptr;
        PFN_xrGetCurrentInteractionProfile getProfile_ = nullptr;
        XrActionSet set_ = XR_NULL_HANDLE;
        XrAction pinch_ = XR_NULL_HANDLE;
        XrAction ready_ = XR_NULL_HANDLE;
        bool suggested_ = false;
        XrPath profile_ = XR_NULL_PATH;
        std::array<XrPath, 2> hands_{};
        std::array<bool, 2> pinching_{};
        std::array<bool, 2> suppressFallback_{};
        std::vector<XrActionSuggestedBinding> bindings_;
    };

    // Shared by the Unity bridge and host regression tests. Use the session
    // captured with the joints, rather than Unity's input-provider cache.
    TrackingSample SampleOpenXRBackend(OpenXRHandTracking& hands, OpenXRHandInteraction& interaction,
        XrSpace appSpace, bool focused);
    OpenXRHandInteraction& NativeInteraction();
}
