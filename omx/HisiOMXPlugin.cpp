/*
 * SPDX-FileCopyrightText: The Android Open Source Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "HisiOMXPlugin"

#include <dlfcn.h>
#include <media/hardware/HardwareAPI.h>
#include <media/hardware/OMXPluginBase.h>
#include <media/openmax/OMX_Component.h>
#include <media/openmax/OMX_Core.h>
#include <utils/Log.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace android {

namespace {

// AOSP builds media/ACodec with OMX_ANDROID_COMPILE_AS_32BIT_ON_64BIT_PLATFORMS,
// whereas Huawei's 64-bit libOMX.hisi.* blobs were compiled with LP64 pointer/size_t
// layouts for OMX_PARAM_PORTDEFINITIONTYPE (112 B vs 96 B) and DescribeColorFormatParams
// (192 B vs 112 B).
constexpr OMX_U32 kAospPortDefSize = 96;
constexpr OMX_U32 kHisiPortDefSize = 112;
constexpr OMX_U32 kAospDescribeColorSize = 112;
constexpr OMX_U32 kHisiDescribeColorSize = 192;
constexpr OMX_INDEXTYPE kDefaultDescribeColorIndex =
        static_cast<OMX_INDEXTYPE>(0x7f00000a);

struct AospPortDef32 {
    OMX_U32 nSize;
    OMX_VERSIONTYPE nVersion;
    OMX_U32 nPortIndex;
    OMX_DIRTYPE eDir;
    OMX_U32 nBufferCountActual;
    OMX_U32 nBufferCountMin;
    OMX_U32 nBufferSize;
    OMX_BOOL bEnabled;
    OMX_BOOL bPopulated;
    OMX_PORTDOMAINTYPE eDomain;
    union {
        struct {
            uint32_t cMIMEType;
            uint32_t pNativeRender;
            OMX_BOOL bFlagErrorConcealment;
            OMX_U32 eEncoding;
        } audio;
        struct {
            uint32_t cMIMEType;
            uint32_t pNativeRender;
            OMX_U32 nFrameWidth;
            OMX_U32 nFrameHeight;
            OMX_S32 nStride;
            OMX_U32 nSliceHeight;
            OMX_U32 nBitrate;
            OMX_U32 xFramerate;
            OMX_BOOL bFlagErrorConcealment;
            OMX_U32 eCompressionFormat;
            OMX_U32 eColorFormat;
            uint32_t pNativeWindow;
        } video;
        struct {
            uint32_t cMIMEType;
            uint32_t pNativeRender;
            OMX_U32 nFrameWidth;
            OMX_U32 nFrameHeight;
            OMX_S32 nStride;
            OMX_U32 nSliceHeight;
            OMX_BOOL bFlagErrorConcealment;
            OMX_U32 eCompressionFormat;
            OMX_U32 eColorFormat;
            uint32_t pNativeWindow;
        } image;
        struct {
            OMX_U32 eFormat;
        } other;
    } format;
    OMX_BOOL bBuffersContiguous;
    OMX_U32 nBufferAlignment;
};

using HisiPortDef64 = OMX_PARAM_PORTDEFINITIONTYPE;

static_assert(sizeof(AospPortDef32) == kAospPortDefSize);
static_assert(sizeof(HisiPortDef64) == kHisiPortDefSize);
static_assert(sizeof(DescribeColorFormatParams) == kAospDescribeColorSize);

struct HisiPlaneInfo64 {
    uint64_t mOffset;
    uint64_t mColInc;
    uint64_t mRowInc;
    uint64_t mHorizSubsampling;
    uint64_t mVertSubsampling;
};

struct HisiMediaImage64 {
    uint32_t mType;
    uint64_t mNumPlanes;
    uint64_t mWidth;
    uint64_t mHeight;
    uint64_t mBitDepth;
    HisiPlaneInfo64 mPlane[3];
};

struct HisiDescribeColorFormatParams64 {
    OMX_U32 nSize;
    OMX_VERSIONTYPE nVersion;
    OMX_COLOR_FORMATTYPE eColorFormat;
    OMX_U32 nFrameWidth;
    OMX_U32 nFrameHeight;
    OMX_U32 nStride;
    OMX_U32 nSliceHeight;
    OMX_BOOL bUsingNativeBuffers;
    HisiMediaImage64 sMediaImage;
};

static_assert(offsetof(HisiDescribeColorFormatParams64, bUsingNativeBuffers) == 28);
static_assert(offsetof(HisiDescribeColorFormatParams64, sMediaImage) == 32);
static_assert(sizeof(HisiDescribeColorFormatParams64) == kHisiDescribeColorSize);

void portDefAospToHisi(const AospPortDef32* src, HisiPortDef64* dst) {
    memset(dst, 0, sizeof(*dst));
    memcpy(dst, src, offsetof(AospPortDef32, format));
    dst->nSize = sizeof(*dst);

    switch (src->eDomain) {
        case OMX_PortDomainAudio:
            dst->format.audio.cMIMEType =
                    reinterpret_cast<OMX_STRING>(static_cast<uintptr_t>(src->format.audio.cMIMEType));
            dst->format.audio.pNativeRender = reinterpret_cast<OMX_NATIVE_DEVICETYPE>(
                    static_cast<uintptr_t>(src->format.audio.pNativeRender));
            dst->format.audio.bFlagErrorConcealment = src->format.audio.bFlagErrorConcealment;
            dst->format.audio.eEncoding =
                    static_cast<OMX_AUDIO_CODINGTYPE>(src->format.audio.eEncoding);
            break;
        case OMX_PortDomainVideo:
            dst->format.video.cMIMEType =
                    reinterpret_cast<OMX_STRING>(static_cast<uintptr_t>(src->format.video.cMIMEType));
            dst->format.video.pNativeRender = reinterpret_cast<OMX_NATIVE_DEVICETYPE>(
                    static_cast<uintptr_t>(src->format.video.pNativeRender));
            dst->format.video.nFrameWidth = src->format.video.nFrameWidth;
            dst->format.video.nFrameHeight = src->format.video.nFrameHeight;
            dst->format.video.nStride = src->format.video.nStride;
            dst->format.video.nSliceHeight = src->format.video.nSliceHeight;
            dst->format.video.nBitrate = src->format.video.nBitrate;
            dst->format.video.xFramerate = src->format.video.xFramerate;
            dst->format.video.bFlagErrorConcealment = src->format.video.bFlagErrorConcealment;
            dst->format.video.eCompressionFormat =
                    static_cast<OMX_VIDEO_CODINGTYPE>(src->format.video.eCompressionFormat);
            dst->format.video.eColorFormat =
                    static_cast<OMX_COLOR_FORMATTYPE>(src->format.video.eColorFormat);
            dst->format.video.pNativeWindow = reinterpret_cast<OMX_NATIVE_WINDOWTYPE>(
                    static_cast<uintptr_t>(src->format.video.pNativeWindow));
            break;
        case OMX_PortDomainImage:
            dst->format.image.cMIMEType =
                    reinterpret_cast<OMX_STRING>(static_cast<uintptr_t>(src->format.image.cMIMEType));
            dst->format.image.pNativeRender = reinterpret_cast<OMX_NATIVE_DEVICETYPE>(
                    static_cast<uintptr_t>(src->format.image.pNativeRender));
            dst->format.image.nFrameWidth = src->format.image.nFrameWidth;
            dst->format.image.nFrameHeight = src->format.image.nFrameHeight;
            dst->format.image.nStride = src->format.image.nStride;
            dst->format.image.nSliceHeight = src->format.image.nSliceHeight;
            dst->format.image.bFlagErrorConcealment = src->format.image.bFlagErrorConcealment;
            dst->format.image.eCompressionFormat =
                    static_cast<OMX_IMAGE_CODINGTYPE>(src->format.image.eCompressionFormat);
            dst->format.image.eColorFormat =
                    static_cast<OMX_COLOR_FORMATTYPE>(src->format.image.eColorFormat);
            dst->format.image.pNativeWindow = reinterpret_cast<OMX_NATIVE_WINDOWTYPE>(
                    static_cast<uintptr_t>(src->format.image.pNativeWindow));
            break;
        case OMX_PortDomainOther:
            dst->format.other.eFormat =
                    static_cast<OMX_OTHER_FORMATTYPE>(src->format.other.eFormat);
            break;
        default:
            break;
    }

    dst->bBuffersContiguous = src->bBuffersContiguous;
    dst->nBufferAlignment = src->nBufferAlignment;
}

void portDefHisiToAosp(const HisiPortDef64* src, AospPortDef32* dst) {
    memset(dst, 0, sizeof(*dst));
    memcpy(dst, src, offsetof(AospPortDef32, format));
    dst->nSize = sizeof(*dst);

    switch (src->eDomain) {
        case OMX_PortDomainAudio:
            dst->format.audio.cMIMEType =
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(src->format.audio.cMIMEType));
            dst->format.audio.pNativeRender = static_cast<uint32_t>(
                    reinterpret_cast<uintptr_t>(src->format.audio.pNativeRender));
            dst->format.audio.bFlagErrorConcealment = src->format.audio.bFlagErrorConcealment;
            dst->format.audio.eEncoding = static_cast<uint32_t>(src->format.audio.eEncoding);
            break;
        case OMX_PortDomainVideo:
            dst->format.video.cMIMEType =
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(src->format.video.cMIMEType));
            dst->format.video.pNativeRender = static_cast<uint32_t>(
                    reinterpret_cast<uintptr_t>(src->format.video.pNativeRender));
            dst->format.video.nFrameWidth = src->format.video.nFrameWidth;
            dst->format.video.nFrameHeight = src->format.video.nFrameHeight;
            dst->format.video.nStride = src->format.video.nStride;
            dst->format.video.nSliceHeight = src->format.video.nSliceHeight;
            dst->format.video.nBitrate = src->format.video.nBitrate;
            dst->format.video.xFramerate = src->format.video.xFramerate;
            dst->format.video.bFlagErrorConcealment = src->format.video.bFlagErrorConcealment;
            dst->format.video.eCompressionFormat =
                    static_cast<uint32_t>(src->format.video.eCompressionFormat);
            dst->format.video.eColorFormat = static_cast<uint32_t>(src->format.video.eColorFormat);
            dst->format.video.pNativeWindow = static_cast<uint32_t>(
                    reinterpret_cast<uintptr_t>(src->format.video.pNativeWindow));
            break;
        case OMX_PortDomainImage:
            dst->format.image.cMIMEType =
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(src->format.image.cMIMEType));
            dst->format.image.pNativeRender = static_cast<uint32_t>(
                    reinterpret_cast<uintptr_t>(src->format.image.pNativeRender));
            dst->format.image.nFrameWidth = src->format.image.nFrameWidth;
            dst->format.image.nFrameHeight = src->format.image.nFrameHeight;
            dst->format.image.nStride = src->format.image.nStride;
            dst->format.image.nSliceHeight = src->format.image.nSliceHeight;
            dst->format.image.bFlagErrorConcealment = src->format.image.bFlagErrorConcealment;
            dst->format.image.eCompressionFormat =
                    static_cast<uint32_t>(src->format.image.eCompressionFormat);
            dst->format.image.eColorFormat = static_cast<uint32_t>(src->format.image.eColorFormat);
            dst->format.image.pNativeWindow = static_cast<uint32_t>(
                    reinterpret_cast<uintptr_t>(src->format.image.pNativeWindow));
            break;
        case OMX_PortDomainOther:
            dst->format.other.eFormat = static_cast<uint32_t>(src->format.other.eFormat);
            break;
        default:
            break;
    }

    dst->bBuffersContiguous = src->bBuffersContiguous;
    dst->nBufferAlignment = src->nBufferAlignment;
}

void describeColorAospToHisi(const DescribeColorFormatParams* src,
                             HisiDescribeColorFormatParams64* dst) {
    memset(dst, 0, sizeof(*dst));
    dst->nSize = sizeof(*dst);
    dst->nVersion = src->nVersion;
    dst->eColorFormat = src->eColorFormat;
    dst->nFrameWidth = src->nFrameWidth;
    dst->nFrameHeight = src->nFrameHeight;
    dst->nStride = src->nStride;
    dst->nSliceHeight = src->nSliceHeight;
    dst->bUsingNativeBuffers = src->bUsingNativeBuffers;
}

void describeColorHisiToAosp(const HisiDescribeColorFormatParams64* src,
                             DescribeColorFormatParams* dst) {
    memset(dst, 0, sizeof(*dst));
    dst->nSize = sizeof(*dst);
    dst->nVersion = src->nVersion;
    dst->eColorFormat = src->eColorFormat;
    dst->nFrameWidth = src->nFrameWidth;
    dst->nFrameHeight = src->nFrameHeight;
    dst->nStride = src->nStride;
    dst->nSliceHeight = src->nSliceHeight;
    dst->bUsingNativeBuffers = src->bUsingNativeBuffers;

    dst->sMediaImage.mType = static_cast<MediaImage::Type>(src->sMediaImage.mType);
    dst->sMediaImage.mWidth = static_cast<uint32_t>(src->sMediaImage.mWidth);
    dst->sMediaImage.mHeight = static_cast<uint32_t>(src->sMediaImage.mHeight);
    dst->sMediaImage.mNumPlanes = static_cast<uint32_t>(src->sMediaImage.mNumPlanes);
    dst->sMediaImage.mBitDepth = static_cast<uint32_t>(src->sMediaImage.mBitDepth);
    for (size_t i = 0; i < 3; ++i) {
        dst->sMediaImage.mPlane[i].mOffset = static_cast<uint32_t>(src->sMediaImage.mPlane[i].mOffset);
        dst->sMediaImage.mPlane[i].mColInc = static_cast<int32_t>(src->sMediaImage.mPlane[i].mColInc);
        dst->sMediaImage.mPlane[i].mRowInc = static_cast<int32_t>(src->sMediaImage.mPlane[i].mRowInc);
        dst->sMediaImage.mPlane[i].mHorizSubsampling =
                static_cast<uint32_t>(src->sMediaImage.mPlane[i].mHorizSubsampling);
        dst->sMediaImage.mPlane[i].mVertSubsampling =
                static_cast<uint32_t>(src->sMediaImage.mPlane[i].mVertSubsampling);
    }
}

struct ComponentHooks {
    OMX_ERRORTYPE (*origGetParameter)(OMX_HANDLETYPE, OMX_INDEXTYPE, OMX_PTR);
    OMX_ERRORTYPE (*origSetParameter)(OMX_HANDLETYPE, OMX_INDEXTYPE, OMX_PTR);
    OMX_ERRORTYPE (*origGetExtensionIndex)(OMX_HANDLETYPE, OMX_STRING, OMX_INDEXTYPE*);
    OMX_INDEXTYPE describeColorIndex;
};

std::mutex gHooksMutex;
std::unordered_map<OMX_HANDLETYPE, ComponentHooks> gHooks;

bool getHooks(OMX_HANDLETYPE handle, ComponentHooks* out) {
    std::lock_guard<std::mutex> lock(gHooksMutex);
    auto it = gHooks.find(handle);
    if (it == gHooks.end()) {
        return false;
    }
    *out = it->second;
    return true;
}

OMX_ERRORTYPE hookedGetParameter(OMX_HANDLETYPE hComponent,
                                 OMX_INDEXTYPE nParamIndex,
                                 OMX_PTR pComponentParameterStructure) {
    ComponentHooks hooks{};
    if (!getHooks(hComponent, &hooks) || !hooks.origGetParameter) {
        return OMX_ErrorInvalidComponent;
    }

    if (nParamIndex == OMX_IndexParamPortDefinition && pComponentParameterStructure != nullptr) {
        auto* aosp = static_cast<AospPortDef32*>(pComponentParameterStructure);
        if (aosp->nSize == kAospPortDefSize) {
            HisiPortDef64 hisi{};
            portDefAospToHisi(aosp, &hisi);
            OMX_ERRORTYPE err = hooks.origGetParameter(hComponent, nParamIndex, &hisi);
            if (err == OMX_ErrorNone) {
                portDefHisiToAosp(&hisi, aosp);
            }
            return err;
        }
    } else if (nParamIndex == hooks.describeColorIndex && pComponentParameterStructure != nullptr) {
        auto* aosp = static_cast<DescribeColorFormatParams*>(pComponentParameterStructure);
        if (aosp->nSize == kAospDescribeColorSize) {
            HisiDescribeColorFormatParams64 hisi{};
            describeColorAospToHisi(aosp, &hisi);
            OMX_ERRORTYPE err = hooks.origGetParameter(hComponent, nParamIndex, &hisi);
            if (err == OMX_ErrorNone) {
                describeColorHisiToAosp(&hisi, aosp);
            }
            return err;
        }
    }

    return hooks.origGetParameter(hComponent, nParamIndex, pComponentParameterStructure);
}

OMX_ERRORTYPE hookedSetParameter(OMX_HANDLETYPE hComponent,
                                 OMX_INDEXTYPE nParamIndex,
                                 OMX_PTR pComponentParameterStructure) {
    ComponentHooks hooks{};
    if (!getHooks(hComponent, &hooks) || !hooks.origSetParameter) {
        return OMX_ErrorInvalidComponent;
    }

    if (nParamIndex == OMX_IndexParamPortDefinition && pComponentParameterStructure != nullptr) {
        auto* aosp = static_cast<AospPortDef32*>(pComponentParameterStructure);
        if (aosp->nSize == kAospPortDefSize) {
            HisiPortDef64 hisi{};
            portDefAospToHisi(aosp, &hisi);
            return hooks.origSetParameter(hComponent, nParamIndex, &hisi);
        }
    }

    return hooks.origSetParameter(hComponent, nParamIndex, pComponentParameterStructure);
}

OMX_ERRORTYPE hookedGetExtensionIndex(OMX_HANDLETYPE hComponent,
                                      OMX_STRING cParameterName,
                                      OMX_INDEXTYPE* pIndexType) {
    ComponentHooks hooks{};
    if (!getHooks(hComponent, &hooks) || !hooks.origGetExtensionIndex) {
        return OMX_ErrorInvalidComponent;
    }

    OMX_ERRORTYPE err = hooks.origGetExtensionIndex(hComponent, cParameterName, pIndexType);
    if (err == OMX_ErrorNone && cParameterName != nullptr && pIndexType != nullptr &&
        strcmp(cParameterName, "OMX.google.android.index.describeColorFormat") == 0) {
        std::lock_guard<std::mutex> lock(gHooksMutex);
        auto it = gHooks.find(hComponent);
        if (it != gHooks.end()) {
            it->second.describeColorIndex = *pIndexType;
        }
    }
    return err;
}

class HisiOMXPlugin : public OMXPluginBase {
public:
    HisiOMXPlugin();
    ~HisiOMXPlugin() override;

    OMX_ERRORTYPE makeComponentInstance(const char* name,
                                        const OMX_CALLBACKTYPE* callbacks,
                                        OMX_PTR appData,
                                        OMX_COMPONENTTYPE** component) override;

    OMX_ERRORTYPE destroyComponentInstance(OMX_COMPONENTTYPE* component) override;

    OMX_ERRORTYPE enumerateComponents(OMX_STRING name, size_t size, OMX_U32 index) override;

    OMX_ERRORTYPE getRolesOfComponent(const char* name, Vector<String8>* roles) override;

private:
    using InitFn = OMX_ERRORTYPE (*)();
    using DeinitFn = OMX_ERRORTYPE (*)();
    using ComponentNameEnumFn = OMX_ERRORTYPE (*)(OMX_STRING, OMX_U32, OMX_U32);
    using GetHandleFn = OMX_ERRORTYPE (*)(OMX_HANDLETYPE*, OMX_STRING, OMX_PTR, OMX_CALLBACKTYPE*);
    using FreeHandleFn = OMX_ERRORTYPE (*)(OMX_HANDLETYPE);
    using GetRolesOfComponentFn = OMX_ERRORTYPE (*)(OMX_STRING, OMX_U32*, OMX_U8**);

    void* mLibHandle = nullptr;
    InitFn mInit = nullptr;
    DeinitFn mDeinit = nullptr;
    ComponentNameEnumFn mComponentNameEnum = nullptr;
    GetHandleFn mGetHandle = nullptr;
    FreeHandleFn mFreeHandle = nullptr;
    GetRolesOfComponentFn mGetRolesOfComponentHandle = nullptr;
};

HisiOMXPlugin::HisiOMXPlugin() {
    mLibHandle = dlopen("libOMX_Core.so", RTLD_NOW);
    if (mLibHandle == nullptr) {
        ALOGE("dlopen(libOMX_Core.so) failed: %s", dlerror());
        return;
    }

    mInit = reinterpret_cast<InitFn>(dlsym(mLibHandle, "OMX_Init"));
    mDeinit = reinterpret_cast<DeinitFn>(dlsym(mLibHandle, "OMX_Deinit"));
    mComponentNameEnum =
            reinterpret_cast<ComponentNameEnumFn>(dlsym(mLibHandle, "OMX_ComponentNameEnum"));
    mGetHandle = reinterpret_cast<GetHandleFn>(dlsym(mLibHandle, "OMX_GetHandle"));
    mFreeHandle = reinterpret_cast<FreeHandleFn>(dlsym(mLibHandle, "OMX_FreeHandle"));
    mGetRolesOfComponentHandle =
            reinterpret_cast<GetRolesOfComponentFn>(dlsym(mLibHandle, "OMX_GetRolesOfComponent"));

    if (mInit != nullptr) {
        (*mInit)();
    }
}

HisiOMXPlugin::~HisiOMXPlugin() {
    if (mLibHandle != nullptr) {
        if (mDeinit != nullptr) {
            (*mDeinit)();
        }
        dlclose(mLibHandle);
        mLibHandle = nullptr;
    }
}

OMX_ERRORTYPE HisiOMXPlugin::makeComponentInstance(const char* name,
                                                   const OMX_CALLBACKTYPE* callbacks,
                                                   OMX_PTR appData,
                                                   OMX_COMPONENTTYPE** component) {
    if (mLibHandle == nullptr || mGetHandle == nullptr) {
        return OMX_ErrorUndefined;
    }

    OMX_ERRORTYPE err = (*mGetHandle)(
            reinterpret_cast<OMX_HANDLETYPE*>(component),
            const_cast<char*>(name),
            appData,
            const_cast<OMX_CALLBACKTYPE*>(callbacks));

    if (err == OMX_ErrorNone && component != nullptr && *component != nullptr) {
        OMX_COMPONENTTYPE* comp = *component;
        std::lock_guard<std::mutex> lock(gHooksMutex);
        gHooks[comp] = ComponentHooks{
                comp->GetParameter,
                comp->SetParameter,
                comp->GetExtensionIndex,
                kDefaultDescribeColorIndex,
        };
        comp->GetParameter = hookedGetParameter;
        comp->SetParameter = hookedSetParameter;
        comp->GetExtensionIndex = hookedGetExtensionIndex;
    }

    return err;
}

OMX_ERRORTYPE HisiOMXPlugin::destroyComponentInstance(OMX_COMPONENTTYPE* component) {
    if (mLibHandle == nullptr || mFreeHandle == nullptr) {
        return OMX_ErrorUndefined;
    }

    if (component != nullptr) {
        std::lock_guard<std::mutex> lock(gHooksMutex);
        auto it = gHooks.find(component);
        if (it != gHooks.end()) {
            component->GetParameter = it->second.origGetParameter;
            component->SetParameter = it->second.origSetParameter;
            component->GetExtensionIndex = it->second.origGetExtensionIndex;
            gHooks.erase(it);
        }
    }

    return (*mFreeHandle)(reinterpret_cast<OMX_HANDLETYPE>(component));
}

OMX_ERRORTYPE HisiOMXPlugin::enumerateComponents(OMX_STRING name, size_t size, OMX_U32 index) {
    if (mLibHandle == nullptr || mComponentNameEnum == nullptr) {
        return OMX_ErrorUndefined;
    }
    return (*mComponentNameEnum)(name, static_cast<OMX_U32>(size), index);
}

OMX_ERRORTYPE HisiOMXPlugin::getRolesOfComponent(const char* name, Vector<String8>* roles) {
    roles->clear();
    if (mLibHandle == nullptr || mGetRolesOfComponentHandle == nullptr) {
        return OMX_ErrorUndefined;
    }

    OMX_U32 numRoles = 0;
    OMX_ERRORTYPE err = (*mGetRolesOfComponentHandle)(const_cast<char*>(name), &numRoles, nullptr);
    if (err != OMX_ErrorNone) {
        return err;
    }

    if (numRoles > 0) {
        std::vector<OMX_U8*> array(numRoles);
        std::vector<std::vector<OMX_U8>> storage(numRoles, std::vector<OMX_U8>(OMX_MAX_STRINGNAME_SIZE));
        for (OMX_U32 i = 0; i < numRoles; ++i) {
            array[i] = storage[i].data();
        }
        OMX_U32 count = numRoles;
        err = (*mGetRolesOfComponentHandle)(const_cast<char*>(name), &count, array.data());
        if (err == OMX_ErrorNone) {
            for (OMX_U32 i = 0; i < count; ++i) {
                roles->push(String8(reinterpret_cast<const char*>(array[i])));
            }
        }
    }

    return err;
}

}  // namespace

extern "C" OMXPluginBase* createOMXPlugin() {
    return new HisiOMXPlugin();
}

extern "C" void destroyOMXPlugin(OMXPluginBase* plugin) {
    delete plugin;
}

}  // namespace android
