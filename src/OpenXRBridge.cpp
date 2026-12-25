#include "OpenXRHandTracking.hpp"
#include "OpenXRHandInteraction.hpp"
#include "main.hpp"
#include "logging.hpp"
#include "OpenXRDiagnostics.hpp"
#include "HandTrackingBackends.hpp"

#include "UnityEngine/XR/OpenXR/Features/OpenXRFeature.hpp"

#include <algorithm>
#include <cstring>
#include <dlfcn.h>
#include <vector>
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
#include <unordered_map>
#endif

namespace FingerSaberTracking {
    OpenXRHandTracking& NativeHands() {
        static OpenXRHandTracking hands;
        return hands;
    }

    OpenXRHandInteraction& NativeInteraction() {
        static OpenXRHandInteraction interaction;
        return interaction;
    }

    namespace {
        using Feature = UnityEngine::XR::OpenXR::Features::OpenXRFeature;
        using Event = UnityEngine::XR::OpenXR::Features::OpenXRFeature_NativeEvent;
        using GetProc = PFN_xrGetInstanceProcAddr (*)(bool);
        using GetHandle = bool (*)(uint64_t*);
        using ExtensionQuery = bool (*)(const char*);

        XrInstance observedInstance = XR_NULL_HANDLE;
        Extensions observedExtensions{};
        PFN_xrGetInstanceProcAddr loaderResolver = nullptr;
        PFN_xrCreateInstance originalCreateInstance = nullptr;
        PFN_xrCreateSession originalCreateSession = nullptr;
        PFN_xrDestroySession originalDestroySession = nullptr;
        PFN_xrDestroyInstance originalDestroyInstance = nullptr;
        PFN_xrWaitFrame originalWaitFrame = nullptr;
        PFN_xrEndSession originalEndSession = nullptr;
        PFN_xrSuggestInteractionProfileBindings originalSuggest = nullptr;
        PFN_xrAttachSessionActionSets originalAttach = nullptr;
        PFN_xrSyncActions originalSync = nullptr;
        GetHandle getAppSpace = nullptr;
        GetHandle getSession = nullptr;
        GetProc getProc = nullptr;
        ExtensionQuery extensionEnabled = nullptr;
        bool (*isFocused)() = nullptr;

        // Retain the library handles: installed hook trampolines use their code.
        void ReadUnityBridge() {
            static void* unity = nullptr;
            if (!unity) unity = dlopen("libUnityOpenXR.so", RTLD_NOW | RTLD_NOLOAD);
            if (!unity) {
                FSXR_SAMPLE("Unity bridge unavailable: libUnityOpenXR.so is not loaded");
                return;
            }
            if (getProc) return;
            getAppSpace = reinterpret_cast<GetHandle>(dlsym(unity, "OpenXRInputProvider_GetAppSpace"));
            getSession = reinterpret_cast<GetHandle>(dlsym(unity, "OpenXRInputProvider_GetXRSession"));
            getProc = reinterpret_cast<GetProc>(dlsym(unity, "NativeConfig_GetProcAddressPtr"));
            extensionEnabled = reinterpret_cast<ExtensionQuery>(dlsym(unity, "unity_ext_IsExtensionEnabled"));
            isFocused = reinterpret_cast<bool (*)()>(dlsym(unity, "NativeConfig_IsSessionFocused"));
            FSXR_LOG("Unity exports library=0x{:x} appSpace=0x{:x} session=0x{:x} getProc=0x{:x} extensionQuery=0x{:x} focused=0x{:x}",
                Diagnostics::Address(unity), Diagnostics::Address(getAppSpace), Diagnostics::Address(getSession),
                Diagnostics::Address(getProc), Diagnostics::Address(extensionEnabled), Diagnostics::Address(isFocused));
        }

        template<class T>
        bool HookNative(const char* name, T target, T replacement, T* original) {
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
            static std::mutex diagnosticsMutex;
            static std::unordered_map<void*, uint64_t> installedTargets;
            std::lock_guard diagnosticsLock(diagnosticsMutex);
            const auto key = static_cast<void*>(original);
            const auto previous = installedTargets.find(key);
            const auto installed = previous == installedTargets.end() ? 0 : previous->second;
            FSXR_LOG("hook {} resolved=0x{:x} installed=0x{:x} trampoline=0x{:x} targetChanged={}", name,
                Diagnostics::Address(target), installed, Diagnostics::Address(*original),
                *original && installed != Diagnostics::Address(target));
#endif
            if (*original) return true;
            if (!target) return false;
            auto result = flamingo::Install(flamingo::HookInfo{
                reinterpret_cast<void*>(replacement), reinterpret_cast<void*>(target),
                reinterpret_cast<void**>(original), flamingo::HookNameMetadata{.name = name},
                flamingo::HookPriority{}
            });
            if (!result.has_value()) {
                WARNING("OpenXR: could not hook {}: {}", name, result.error());
                return false;
            }
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
            installedTargets[key] = Diagnostics::Address(target);
#endif
            INFO("OpenXR: hooked {}", name);
            return true;
        }

        template<class T>
        T Resolve(PFN_xrGetInstanceProcAddr resolver, XrInstance instance, const char* name) {
            T function = nullptr;
            const auto result = resolver ? resolver(instance, name, reinterpret_cast<PFN_xrVoidFunction*>(&function)) : XR_ERROR_FUNCTION_UNSUPPORTED;
            FSXR_LOG("bridge resolve {} instance=0x{:x} resolver=0x{:x} result={} ({}) function=0x{:x}", name,
                Diagnostics::Address(instance), Diagnostics::Address(resolver), Diagnostics::Result(result), (int)result, Diagnostics::Address(function));
            if (!resolver || XR_FAILED(result)) return nullptr;
            return function;
        }

        XrResult XRAPI_PTR CreateSession(XrInstance instance, const XrSessionCreateInfo* info, XrSession* session) {
            const auto result = originalCreateSession(instance, info, session);
            FSXR_LOG("xrCreateSession instance=0x{:x} system={} result={} ({}) session=0x{:x}", Diagnostics::Address(instance),
                (uint64_t)info->systemId, Diagnostics::Result(result), (int)result,
                XR_SUCCEEDED(result) ? Diagnostics::Address(*session) : 0);
            if (XR_SUCCEEDED(result)) NativeHands().SetSession(*session);
            return result;
        }
        XrResult XRAPI_PTR DestroySession(XrSession session) {
            // Children must be released before the runtime destroys their session.
            NativeInteraction().Attached(XR_NULL_HANDLE);
            NativeHands().DestroySession(session);
            const auto result = originalDestroySession(session);
            FSXR_LOG("xrDestroySession handle=0x{:x} result={} ({})", Diagnostics::Address(session), Diagnostics::Result(result), (int)result);
            return result;
        }
        XrResult XRAPI_PTR DestroyInstance(XrInstance instance) {
            if (instance == observedInstance) { observedInstance = XR_NULL_HANDLE; observedExtensions = {}; }
            NativeInteraction().DestroyInstance(instance);
            NativeHands().DestroyInstance(instance);
            const auto result = originalDestroyInstance(instance);
            FSXR_LOG("xrDestroyInstance handle=0x{:x} result={} ({})", Diagnostics::Address(instance), Diagnostics::Result(result), (int)result);
            return result;
        }
        XrResult XRAPI_PTR WaitFrame(XrSession session, const XrFrameWaitInfo* info, XrFrameState* state) {
            const auto result = originalWaitFrame(session, info, state);
            FSXR_SAMPLE("xrWaitFrame session=0x{:x} result={} ({}) predicted={} shouldRender={}", Diagnostics::Address(session),
                Diagnostics::Result(result), (int)result, XR_SUCCEEDED(result) ? (int64_t)state->predictedDisplayTime : 0,
                XR_SUCCEEDED(result) ? state->shouldRender : 0);
            NativeHands().SetFrameTime(session, XR_SUCCEEDED(result) ? state->predictedDisplayTime : 0);
            return result;
        }
        XrResult XRAPI_PTR EndSession(XrSession session) {
            NativeInteraction().EndSession(session);
            NativeHands().EndSession(session);
            const auto result = originalEndSession(session);
            FSXR_LOG("xrEndSession handle=0x{:x} result={} ({})", Diagnostics::Address(session), Diagnostics::Result(result), (int)result);
            return result;
        }

        XrResult XRAPI_PTR SuggestBindings(XrInstance instance, const XrInteractionProfileSuggestedBinding* info) {
            std::vector<XrActionSuggestedBinding> bindings;
            for (uint32_t i = 0; i < info->countSuggestedBindings; ++i) bindings.push_back(info->suggestedBindings[i]);
            NativeInteraction().MergeBindings(*info, bindings);
            auto merged = *info;
            merged.countSuggestedBindings = static_cast<uint32_t>(bindings.size());
            merged.suggestedBindings = bindings.data();
            const auto result = originalSuggest(instance, &merged);
            FSXR_LOG("game suggest instance=0x{:x} profile={} originalCount={} mergedCount={} result={} ({})",
                Diagnostics::Address(instance), (uint64_t)info->interactionProfile, info->countSuggestedBindings,
                merged.countSuggestedBindings, Diagnostics::Result(result), (int)result);
            return result;
        }
        XrResult XRAPI_PTR AttachActionSets(XrSession session, const XrSessionActionSetsAttachInfo* info) {
            const auto ours = NativeInteraction().ActionSet();
            std::vector<XrActionSet> sets;
            for (uint32_t i = 0; i < info->countActionSets; ++i) sets.push_back(info->actionSets[i]);
            if (ours && std::find(sets.begin(), sets.end(), ours) == sets.end()) sets.push_back(ours);
            auto merged = *info;
            merged.countActionSets = static_cast<uint32_t>(sets.size());
            merged.actionSets = sets.data();
            const auto result = originalAttach(session, &merged);
            FSXR_LOG("attach action sets session=0x{:x} ours=0x{:x} originalCount={} mergedCount={} result={} ({})",
                Diagnostics::Address(session), Diagnostics::Address(ours), info->countActionSets,
                merged.countActionSets, Diagnostics::Result(result), (int)result);
            if (XR_SUCCEEDED(result) && ours) NativeInteraction().Attached(session);
            if (XR_FAILED(result) && sets.size() != info->countActionSets) {
                // A rejected optional action set must not prevent game startup.
                NativeInteraction().Attached(XR_NULL_HANDLE);
                WARNING("OpenXR hand action attachment failed ({}); preserving game action sets", (int)result);
                const auto fallback = originalAttach(session, info);
                FSXR_LOG("attach game fallback result={} ({})", Diagnostics::Result(fallback), (int)fallback);
                return fallback;
            }
            return result;
        }
        XrResult XRAPI_PTR SyncActions(XrSession session, const XrActionsSyncInfo* info) {
            const auto ours = NativeInteraction().ActiveActionSet(session);
            if (!ours) {
                const auto result = originalSync(session, info);
                FSXR_SAMPLE("sync game only session=0x{:x} handActionSet=0x{:x} count={} result={} ({})",
                    Diagnostics::Address(session), Diagnostics::Address(NativeInteraction().ActionSet()),
                    info->countActiveActionSets, Diagnostics::Result(result), (int)result);
                return result;
            }
            std::vector<XrActiveActionSet> sets;
            for (uint32_t i = 0; i < info->countActiveActionSets; ++i) sets.push_back(info->activeActionSets[i]);
            if (ours && std::none_of(sets.begin(), sets.end(), [ours](const auto& set) { return set.actionSet == ours; }))
                sets.push_back({ours, XR_NULL_PATH});
            auto merged = *info;
            merged.countActiveActionSets = static_cast<uint32_t>(sets.size());
            merged.activeActionSets = sets.data();
            const auto result = originalSync(session, &merged);
            FSXR_SAMPLE("sync with hands session=0x{:x} ours=0x{:x} originalCount={} mergedCount={} result={} ({})",
                Diagnostics::Address(session), Diagnostics::Address(ours), info->countActiveActionSets,
                merged.countActiveActionSets, Diagnostics::Result(result), (int)result);
            NativeInteraction().ReadActions(session, result == XR_SUCCESS);
            if (XR_FAILED(result) && sets.size() != info->countActiveActionSets) {
                NativeInteraction().Attached(XR_NULL_HANDLE);
                WARNING("OpenXR hand action sync failed ({}); preserving game input", (int)result);
                const auto fallback = originalSync(session, info);
                FSXR_LOG("sync game fallback result={} ({})", Diagnostics::Result(fallback), (int)fallback);
                return fallback;
            }
            return result;
        }

        void AttachInstance(XrInstance instance, PFN_xrGetInstanceProcAddr resolver, Extensions extensions) {
            FSXR_LOG("attach instance=0x{:x} resolver=0x{:x} reported tracking={} interaction={} source={}",
                Diagnostics::Address(instance), Diagnostics::Address(resolver), extensions.hands, extensions.interaction, extensions.source);
            if (!instance || !resolver) return;
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
            if (const auto properties = Resolve<PFN_xrGetInstanceProperties>(resolver, instance, "xrGetInstanceProperties")) {
                XrInstanceProperties info{XR_TYPE_INSTANCE_PROPERTIES};
                const auto result = properties(instance, &info);
                FSXR_LOG("runtime properties result={} ({}) name={} version={}.{}.{}", Diagnostics::Result(result), (int)result,
                    info.runtimeName, XR_VERSION_MAJOR(info.runtimeVersion), XR_VERSION_MINOR(info.runtimeVersion), XR_VERSION_PATCH(info.runtimeVersion));
            }
#endif
            // Hook the returned function bodies, so already cached function
            // pointers also retain lifecycle cleanup and predicted frame time.
            const bool frameHook = HookNative("FingerSaber.xrWaitFrame",
                Resolve<PFN_xrWaitFrame>(resolver, instance, "xrWaitFrame"), &WaitFrame, &originalWaitFrame);
            const bool sessionHook = HookNative("FingerSaber.xrDestroySession",
                Resolve<PFN_xrDestroySession>(resolver, instance, "xrDestroySession"), &DestroySession, &originalDestroySession);
            const bool instanceHook = HookNative("FingerSaber.xrDestroyInstance",
                Resolve<PFN_xrDestroyInstance>(resolver, instance, "xrDestroyInstance"), &DestroyInstance, &originalDestroyInstance);
            const bool endHook = HookNative("FingerSaber.xrEndSession",
                Resolve<PFN_xrEndSession>(resolver, instance, "xrEndSession"), &EndSession, &originalEndSession);
            HookNative("FingerSaber.xrCreateSession",
                Resolve<PFN_xrCreateSession>(resolver, instance, "xrCreateSession"), &CreateSession, &originalCreateSession);
            if (!frameHook || !sessionHook || !instanceHook || !endHook) extensions.hands = false;
            const bool suggestHook = HookNative("FingerSaber.xrSuggestInteractionProfileBindings",
                Resolve<PFN_xrSuggestInteractionProfileBindings>(resolver, instance, "xrSuggestInteractionProfileBindings"),
                &SuggestBindings, &originalSuggest);
            const bool attachHook = HookNative("FingerSaber.xrAttachSessionActionSets",
                Resolve<PFN_xrAttachSessionActionSets>(resolver, instance, "xrAttachSessionActionSets"),
                &AttachActionSets, &originalAttach);
            const bool syncHook = HookNative("FingerSaber.xrSyncActions",
                Resolve<PFN_xrSyncActions>(resolver, instance, "xrSyncActions"), &SyncActions, &originalSync);
            extensions.interaction = extensions.interaction && suggestHook && attachHook && syncHook;
            NativeInteraction().SetInstance(instance, resolver, extensions.interaction);
            if (originalSuggest) NativeInteraction().SuggestBindings(instance, originalSuggest);
            NativeHands().SetInstance(instance, resolver, extensions);
            INFO("OpenXR hand extensions: tracking={} interaction={} dataSource={}", extensions.hands, extensions.interaction, extensions.source);
        }

        XrResult XRAPI_PTR CreateInstance(const XrInstanceCreateInfo* info, XrInstance* instance) {
            // XR_EXT_hand_tracking cannot be enabled after xrCreateInstance.
            // Only add extensions actually advertised by this runtime.
            std::vector<const char*> enabled;
            for (uint32_t i = 0; i < info->enabledExtensionCount; ++i)
                enabled.push_back(info->enabledExtensionNames[i]);
            auto enumerate = Resolve<PFN_xrEnumerateInstanceExtensionProperties>(
                loaderResolver, XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties");
            uint32_t count = 0;
            const auto countResult = enumerate ? enumerate(nullptr, 0, &count, nullptr) : XR_ERROR_FUNCTION_UNSUPPORTED;
            FSXR_LOG("enumerate extension count result={} ({}) count={}", Diagnostics::Result(countResult), (int)countResult, count);
            if (enumerate && XR_SUCCEEDED(countResult)) {
                std::vector<XrExtensionProperties> available(count, {XR_TYPE_EXTENSION_PROPERTIES});
                const auto listResult = enumerate(nullptr, count, &count, available.data());
                FSXR_LOG("enumerate extension list result={} ({}) count={}", Diagnostics::Result(listResult), (int)listResult, count);
                if (XR_SUCCEEDED(listResult)) {
                    for (const char* extension : {XR_EXT_HAND_TRACKING_EXTENSION_NAME,
                            XR_EXT_HAND_INTERACTION_EXTENSION_NAME, XR_EXT_HAND_TRACKING_DATA_SOURCE_EXTENSION_NAME}) {
                        const auto matches = [extension](const char* name) { return std::strcmp(name, extension) == 0; };
                        FSXR_LOG("extension {} requested={} advertised={}", extension,
                            std::any_of(enabled.begin(), enabled.end(), matches),
                            std::any_of(available.begin(), available.end(), [&](const auto& property) { return matches(property.extensionName); }));
                        if (std::none_of(enabled.begin(), enabled.end(), matches) &&
                            std::any_of(available.begin(), available.end(),
                                [&](const auto& property) { return matches(property.extensionName); }))
                            enabled.push_back(extension);
                    }
                }
            }
            auto createInfo = *info;
            createInfo.enabledExtensionCount = static_cast<uint32_t>(enabled.size());
            createInfo.enabledExtensionNames = enabled.data();
            const auto result = originalCreateInstance(&createInfo, instance);
            FSXR_LOG("xrCreateInstance application={} originalExtensions={} mergedExtensions={} result={} ({}) instance=0x{:x}",
                info->applicationInfo.applicationName, info->enabledExtensionCount, createInfo.enabledExtensionCount,
                Diagnostics::Result(result), (int)result, XR_SUCCEEDED(result) ? Diagnostics::Address(*instance) : 0);
            if (XR_SUCCEEDED(result)) {
                auto has = [&](const char* name) {
                    return std::any_of(enabled.begin(), enabled.end(),
                        [name](const char* extension) { return std::strcmp(name, extension) == 0; });
                };
                observedInstance = *instance;
                observedExtensions = {has(XR_EXT_HAND_TRACKING_EXTENSION_NAME),
                    has(XR_EXT_HAND_INTERACTION_EXTENSION_NAME), has(XR_EXT_HAND_TRACKING_DATA_SOURCE_EXTENSION_NAME)};
                AttachInstance(*instance, loaderResolver, observedExtensions);
            }
            return result;
        }

        // Unity can create the instance during XR preinitialization, before mod
        // load. Its feature events expose that same instance without OVRPlugin.
        MAKE_HOOK_MATCH(OpenXR_ReceiveNativeEvent, &Feature::ReceiveNativeEvent,
            void, Event event, uint64_t payload) {
            FSXR_LOG("Unity event={} payload=0x{:x}", (int)event, payload);
            if (event == Event::XrInstanceChanged) {
                ReadUnityBridge();
                if (getProc && extensionEnabled) {
                    const auto instance = reinterpret_cast<XrInstance>(payload);
                    // Unity's extension cache predates our xrCreateInstance additions.
                    const auto extensions = instance == observedInstance ? observedExtensions :
                        Extensions{extensionEnabled(XR_EXT_HAND_TRACKING_EXTENSION_NAME),
                            extensionEnabled(XR_EXT_HAND_INTERACTION_EXTENSION_NAME),
                            extensionEnabled(XR_EXT_HAND_TRACKING_DATA_SOURCE_EXTENSION_NAME)};
                    AttachInstance(instance, getProc(false), extensions);
                }
            } else if (event == Event::XrSessionChanged) {
                NativeHands().SetSession(reinterpret_cast<XrSession>(payload));
            } else if (event == Event::XrDestroySession) {
                NativeInteraction().Attached(XR_NULL_HANDLE);
                NativeHands().DestroySession(reinterpret_cast<XrSession>(payload));
            } else if (event == Event::XrDestroyInstance) {
                NativeInteraction().DestroyInstance(reinterpret_cast<XrInstance>(payload));
                NativeHands().DestroyInstance(reinterpret_cast<XrInstance>(payload));
            } else if (event == Event::XrEndSession || event == Event::XrLossPending) {
                NativeInteraction().EndSession(reinterpret_cast<XrSession>(payload));
                NativeHands().EndSession(reinterpret_cast<XrSession>(payload));
            }
            OpenXR_ReceiveNativeEvent(event, payload);
        }
    }

    void InstallOpenXRHooks() {
        FSXR_LOG("diagnostics enabled: openxr-only-20261022; samples every 2s then 10s, max 120 per site; Oculus backend compiled in={}",
            FINGERSABER_OCULUS_HAND_TRACKING != 0);
        ReadUnityBridge();
        static void* loader = dlopen("libopenxr_loader.so", RTLD_NOW | RTLD_LOCAL);
        FSXR_LOG("loader library=0x{:x}", Diagnostics::Address(loader));
        if (loader) {
            loaderResolver = reinterpret_cast<PFN_xrGetInstanceProcAddr>(dlsym(loader, "xrGetInstanceProcAddr"));
            HookNative("FingerSaber.xrCreateInstance",
                Resolve<PFN_xrCreateInstance>(loaderResolver, XR_NULL_HANDLE, "xrCreateInstance"),
                &CreateInstance, &originalCreateInstance);
        }
        INSTALL_HOOK(Logger, OpenXR_ReceiveNativeEvent);
    }

    TrackingSample SampleOpenXRHands() {
        ReadUnityBridge();
        if (!getAppSpace) {
            FSXR_SAMPLE("sampling blocked: Unity appSpace export missing");
            return {};
        }
        uint64_t space = 0;
        const bool spaceRead = getAppSpace(&space);
        const bool focused = !isFocused || isFocused();
        // xrCreateSession and Unity's native lifecycle events already supplied
        // the live session. On PICO, the input-provider query returns false even
        // while xrWaitFrame and gesture reads succeed. Never use that flag to
        // discard the lifecycle session or its frame time.
        auto sample = SampleOpenXRBackend(NativeHands(), NativeInteraction(), reinterpret_cast<XrSpace>(space), focused);
#ifdef FINGERSABER_TRACKING_DIAGNOSTICS
        static Diagnostics::SampleGate gate;
        if (gate.Take()) {
            uint64_t unitySession = 0;
            const bool sessionRead = getSession && getSession(&unitySession);
            FSXR_LOG("Unity cache comparison sessionQueryAvailable={} queryFlag={} reportedSession=0x{:x} lifecycleSession=0x{:x} spaceRead={} space=0x{:x} focusKnown={} focused={}",
                getSession != nullptr, sessionRead, unitySession, Diagnostics::Address(sample.session), spaceRead, space, isFocused != nullptr, focused);
        }
#endif
        return sample;
    }
}
