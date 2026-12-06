// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0

#define LOG_TAG "audio_hw_ppa"

#include <dlfcn.h>
#include <errno.h>

#include <atomic>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include <hardware/audio.h>
#include <hardware/hardware.h>
#include <log/log.h>
#include <system/audio.h>

#include "SpeakerChain.h"

using speakerfx::SpeakerChain;

namespace {

constexpr char kStockHal[] = "/vendor/lib64/hw/audio.primary.hisi.so";

constexpr uint32_t kMinSampleRate = 44100;
constexpr uint32_t kMaxSampleRate = 192000;
constexpr uint32_t kUnmixedFlags = AUDIO_OUTPUT_FLAG_DIRECT | AUDIO_OUTPUT_FLAG_COMPRESS_OFFLOAD |
                                   AUDIO_OUTPUT_FLAG_MMAP_NOIRQ;

struct Stream {
    Stream(audio_io_handle_t io, size_t channels, uint32_t sampleRate)
        : io(io), channels(channels), chain(sampleRate) {}

    const audio_io_handle_t io;
    const size_t channels;
    decltype(audio_stream_out::write) write = nullptr;
    std::atomic<bool> speaker = false;
    bool active = false;
    SpeakerChain chain;
    std::vector<float> buffer;
};

struct StockDevice {
    decltype(audio_hw_device::open_output_stream) openOutputStream;
    decltype(audio_hw_device::close_output_stream) closeOutputStream;
    decltype(audio_hw_device::create_audio_patch) createAudioPatch;
};

std::mutex gLock;
StockDevice gStock;
std::map<const audio_stream_out*, std::unique_ptr<Stream>> gStreams;

ssize_t outWrite(audio_stream_out* out, const void* data, size_t bytes) {
    Stream* s;
    {
        std::lock_guard lock(gLock);
        const auto it = gStreams.find(out);
        if (it == gStreams.end()) return -ENODEV;
        s = it->second.get();
    }

    const bool speaker = s->speaker;
    if (speaker && !s->active) s->chain.reset();
    s->active = speaker;
    if (!speaker || data == nullptr) return s->write(out, data, bytes);

    // Single speaker, the stock tuning is mono too
    const size_t channels = s->channels;
    const size_t frames = bytes / (channels * sizeof(float));
    const float scale = 1.f / static_cast<float>(channels);
    const float* src = static_cast<const float*>(data);
    s->buffer.resize(frames * channels);
    float* dst = s->buffer.data();
    for (size_t i = 0; i < frames; i++) {
        float mono = 0.f;
        for (size_t c = 0; c < channels; c++) mono += *src++;
        mono *= scale;
        const float y = s->chain.process(std::isfinite(mono) ? mono : 0.f);
        for (size_t c = 0; c < channels; c++) *dst++ = y;
    }
    return s->write(out, s->buffer.data(), frames * channels * sizeof(float));
}

int openOutputStream(audio_hw_device* dev, audio_io_handle_t io, audio_devices_t devices,
                     audio_output_flags_t flags, audio_config* config, audio_stream_out** out,
                     const char* address) {
    const int status =
            gStock.openOutputStream(dev, io, devices, flags, config, out, address);
    if (status != 0 || (flags & kUnmixedFlags) != 0) return status;

    const size_t channels = audio_channel_count_from_out_mask(config->channel_mask);
    if (config->format != AUDIO_FORMAT_PCM_FLOAT || channels == 0 ||
        config->sample_rate < kMinSampleRate || config->sample_rate > kMaxSampleRate) {
        ALOGW("no speaker tuning for io %d: format %#x rate %u", io, config->format,
              config->sample_rate);
        return status;
    }

    auto s = std::make_unique<Stream>(io, channels, config->sample_rate);
    s->speaker = devices == AUDIO_DEVICE_OUT_SPEAKER;
    s->write = (*out)->write;

    std::lock_guard lock(gLock);
    gStreams[*out] = std::move(s);
    (*out)->write = outWrite;
    return status;
}

void closeOutputStream(audio_hw_device* dev, audio_stream_out* out) {
    {
        std::lock_guard lock(gLock);
        const auto it = gStreams.find(out);
        if (it != gStreams.end()) {
            out->write = it->second->write;
            gStreams.erase(it);
        }
    }
    gStock.closeOutputStream(dev, out);
}

int createAudioPatch(audio_hw_device* dev, unsigned int numSources,
                     const audio_port_config* sources, unsigned int numSinks,
                     const audio_port_config* sinks, audio_patch_handle_t* handle) {
    const int status =
            gStock.createAudioPatch(dev, numSources, sources, numSinks, sinks, handle);
    if (status != 0 || sources[0].type != AUDIO_PORT_TYPE_MIX) return status;

    const bool speaker = numSinks == 1 && sinks[0].type == AUDIO_PORT_TYPE_DEVICE &&
                         sinks[0].ext.device.type == AUDIO_DEVICE_OUT_SPEAKER;
    std::lock_guard lock(gLock);
    for (auto& [out, s] : gStreams) {
        if (s->io == sources[0].ext.mix.handle) s->speaker = speaker;
    }
    return status;
}

const hw_module_t* stockModule() {
    static const hw_module_t* module = []() -> const hw_module_t* {
        void* lib = dlopen(kStockHal, RTLD_NOW);
        if (lib == nullptr) {
            ALOGE("dlopen failed: %s", dlerror());
            return nullptr;
        }
        auto* m = static_cast<hw_module_t*>(dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR));
        if (m == nullptr) {
            ALOGE("no module in %s", kStockHal);
            return nullptr;
        }
        m->dso = lib;
        return m;
    }();
    return module;
}

int openDevice(const hw_module_t* /* module */, const char* name, hw_device_t** device) {
    const hw_module_t* stock = stockModule();
    if (stock == nullptr) return -EINVAL;
    const int status = stock->methods->open(stock, name, device);
    if (status != 0) return status;

    // The stock hal refcounts a single device, it may already be hooked
    auto* dev = reinterpret_cast<audio_hw_device*>(*device);
    std::lock_guard lock(gLock);
    if (dev->open_output_stream != openOutputStream) {
        gStock = {dev->open_output_stream, dev->close_output_stream, dev->create_audio_patch};
        dev->open_output_stream = openOutputStream;
        dev->close_output_stream = closeOutputStream;
        dev->create_audio_patch = createAudioPatch;
    }
    return status;
}

hw_module_methods_t gMethods = {
        .open = openDevice,
};

}  // namespace

extern "C" {

__attribute__((visibility("default"))) audio_module HAL_MODULE_INFO_SYM = {
        .common =
                {
                        .tag = HARDWARE_MODULE_TAG,
                        .module_api_version = AUDIO_MODULE_API_VERSION_0_1,
                        .hal_api_version = HARDWARE_HAL_API_VERSION,
                        .id = AUDIO_HARDWARE_MODULE_ID,
                        .name = "ppa primary audio",
                        .author = "Langsdorff",
                        .methods = &gMethods,
                        .dso = nullptr,
                        .reserved = {},
                },
};

}  // extern "C"
