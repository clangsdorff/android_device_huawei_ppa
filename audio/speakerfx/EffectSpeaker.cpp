// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0

#define LOG_TAG "EffectSpeaker"

#include <errno.h>
#include <string.h>

#include <cmath>
#include <memory>
#include <new>

#include <hardware/audio_effect.h>
#include <log/log.h>
#include <system/audio.h>

#include "SpeakerChain.h"

using speakerfx::SpeakerChain;

namespace {

constexpr uint32_t kMinSampleRate = 44100;
constexpr uint32_t kMaxSampleRate = 192000;

const effect_descriptor_t kDescriptor = {
        {0x219c17ac, 0x4274, 0x47a9, 0x8c20, {0x9b, 0xaf, 0x45, 0x26, 0x8e, 0x44}},  // type
        {0x7bf67c12, 0xe9ce, 0x412c, 0xb220, {0xda, 0x86, 0x11, 0x3b, 0xbe, 0xef}},  // uuid
        EFFECT_CONTROL_API_VERSION,
        EFFECT_FLAG_TYPE_POST_PROC | EFFECT_FLAG_INSERT_LAST,
        0,
        1,
        "Speaker Tuning",
        "Langsdorff",
};

struct Context {
    const struct effect_interface_s* itfe;
    effect_config_t config;
    size_t channels;
    bool enabled;
    std::unique_ptr<SpeakerChain> chain;
};

int setConfig(Context* ctx, const effect_config_t& config) {
    const buffer_config_t& in = config.inputCfg;
    const buffer_config_t& out = config.outputCfg;
    if (in.samplingRate != out.samplingRate || in.channels != out.channels ||
        in.format != out.format || in.format != AUDIO_FORMAT_PCM_FLOAT) {
        return -EINVAL;
    }
    if (in.samplingRate < kMinSampleRate || in.samplingRate > kMaxSampleRate) return -EINVAL;
    if (out.accessMode != EFFECT_BUFFER_ACCESS_WRITE &&
        out.accessMode != EFFECT_BUFFER_ACCESS_ACCUMULATE) {
        return -EINVAL;
    }
    const size_t channels = audio_channel_count_from_out_mask(in.channels);
    if (channels == 0) return -EINVAL;

    ctx->config = config;
    ctx->channels = channels;
    ctx->chain = std::make_unique<SpeakerChain>(in.samplingRate);
    return 0;
}

int process(effect_handle_t self, audio_buffer_t* in, audio_buffer_t* out) {
    Context* ctx = reinterpret_cast<Context*>(self);
    if (ctx == nullptr || ctx->chain == nullptr || in == nullptr || in->raw == nullptr ||
        out == nullptr || out->raw == nullptr || in->frameCount != out->frameCount ||
        in->frameCount == 0) {
        return -EINVAL;
    }

    const size_t channels = ctx->channels;
    const bool accumulate = ctx->config.outputCfg.accessMode == EFFECT_BUFFER_ACCESS_ACCUMULATE;
    const float* src = in->f32;
    float* dst = out->f32;

    if (!ctx->enabled) {
        if (accumulate) {
            for (size_t i = 0; i < in->frameCount * channels; i++) dst[i] += src[i];
        } else if (src != dst) {
            memcpy(dst, src, in->frameCount * channels * sizeof(float));
        }
        return -ENODATA;
    }

    // Single speaker, the stock tuning is mono too
    const float scale = 1.f / static_cast<float>(channels);
    for (size_t i = 0; i < in->frameCount; i++) {
        float mono = 0.f;
        for (size_t c = 0; c < channels; c++) mono += src[c];
        mono *= scale;
        const float y = ctx->chain->process(std::isfinite(mono) ? mono : 0.f);
        for (size_t c = 0; c < channels; c++) dst[c] = accumulate ? dst[c] + y : y;
        src += channels;
        dst += channels;
    }
    return 0;
}

int command(effect_handle_t self, uint32_t cmd, uint32_t cmdSize, void* cmdData,
            uint32_t* replySize, void* replyData) {
    Context* ctx = reinterpret_cast<Context*>(self);
    if (ctx == nullptr) return -EINVAL;

    const bool intReply =
            replyData != nullptr && replySize != nullptr && *replySize == sizeof(int32_t);

    switch (cmd) {
        case EFFECT_CMD_INIT:
            if (!intReply) return -EINVAL;
            *static_cast<int32_t*>(replyData) = 0;
            return 0;
        case EFFECT_CMD_SET_CONFIG:
            if (!intReply || cmdData == nullptr || cmdSize != sizeof(effect_config_t)) {
                return -EINVAL;
            }
            *static_cast<int32_t*>(replyData) =
                    setConfig(ctx, *static_cast<const effect_config_t*>(cmdData));
            return 0;
        case EFFECT_CMD_GET_CONFIG:
            if (replyData == nullptr || replySize == nullptr ||
                *replySize != sizeof(effect_config_t)) {
                return -EINVAL;
            }
            *static_cast<effect_config_t*>(replyData) = ctx->config;
            return 0;
        case EFFECT_CMD_RESET:
            if (ctx->chain != nullptr) ctx->chain->reset();
            return 0;
        case EFFECT_CMD_ENABLE:
            if (!intReply) return -EINVAL;
            if (ctx->chain == nullptr) return -ENOSYS;
            if (!ctx->enabled) ctx->chain->reset();
            ctx->enabled = true;
            *static_cast<int32_t*>(replyData) = 0;
            return 0;
        case EFFECT_CMD_DISABLE:
            if (!intReply) return -EINVAL;
            ctx->enabled = false;
            *static_cast<int32_t*>(replyData) = 0;
            return 0;
        case EFFECT_CMD_SET_DEVICE:
        case EFFECT_CMD_SET_VOLUME:
        case EFFECT_CMD_SET_AUDIO_MODE:
            return 0;
        default:
            return -EINVAL;
    }
}

int getDescriptor(effect_handle_t self, effect_descriptor_t* descriptor) {
    if (self == nullptr || descriptor == nullptr) return -EINVAL;
    *descriptor = kDescriptor;
    return 0;
}

const struct effect_interface_s kInterface = {
        process,
        command,
        getDescriptor,
        nullptr,
};

int libCreate(const effect_uuid_t* uuid, int32_t /* sessionId */, int32_t /* ioId */,
              effect_handle_t* handle) {
    if (uuid == nullptr || handle == nullptr) return -EINVAL;
    if (memcmp(uuid, &kDescriptor.uuid, sizeof(*uuid)) != 0) return -EINVAL;

    Context* ctx = new (std::nothrow) Context();
    if (ctx == nullptr) return -ENOMEM;
    ctx->itfe = &kInterface;

    effect_config_t config = {};
    config.inputCfg.samplingRate = 48000;
    config.inputCfg.channels = AUDIO_CHANNEL_OUT_STEREO;
    config.inputCfg.format = AUDIO_FORMAT_PCM_FLOAT;
    config.inputCfg.accessMode = EFFECT_BUFFER_ACCESS_READ;
    config.inputCfg.mask = EFFECT_CONFIG_ALL;
    config.outputCfg = config.inputCfg;
    config.outputCfg.accessMode = EFFECT_BUFFER_ACCESS_WRITE;
    const int status = setConfig(ctx, config);
    if (status != 0) {
        ALOGE("default config rejected: %d", status);
        delete ctx;
        return status;
    }

    *handle = reinterpret_cast<effect_handle_t>(ctx);
    return 0;
}

int libRelease(effect_handle_t handle) {
    if (handle == nullptr) return -EINVAL;
    delete reinterpret_cast<Context*>(handle);
    return 0;
}

int libGetDescriptor(const effect_uuid_t* uuid, effect_descriptor_t* descriptor) {
    if (uuid == nullptr || descriptor == nullptr) return -EINVAL;
    if (memcmp(uuid, &kDescriptor.uuid, sizeof(*uuid)) != 0) return -EINVAL;
    *descriptor = kDescriptor;
    return 0;
}

}  // namespace

extern "C" {

__attribute__((visibility("default"))) audio_effect_library_t AUDIO_EFFECT_LIBRARY_INFO_SYM = {
        .tag = AUDIO_EFFECT_LIBRARY_TAG,
        .version = EFFECT_LIBRARY_API_VERSION,
        .name = "Speaker Tuning Library",
        .implementor = "Langsdorff",
        .create_effect = libCreate,
        .release_effect = libRelease,
        .get_descriptor = libGetDescriptor,
};

}  // extern "C"
