// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0

#define LOG_TAG "audio_hw_ppa"

#include <dlfcn.h>
#include <errno.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <new>
#include <vector>

#include <hardware/audio.h>
#include <hardware/hardware.h>
#include <log/log.h>
#include <system/audio.h>

#include "SpeakerChain.h"

using speakerfx::SpeakerChain;

// The stock hal is built against the Android 10 audio.h. Every struct it
// allocates ends where the Android 10 struct ends and keeps private state
// right behind it, so the fields the current header appends are not valid
// there. The stock objects are therefore never handed out: this module
// exposes full size objects whose appended fields stay null and forwards
// every call to the stock object.
#ifndef SKIP_SPEAKER_LAYOUT_CHANNEL_MASK_FIELD
#error "audio_port_config must match the stock layout, build with SKIP_SPEAKER_LAYOUT_CHANNEL_MASK_FIELD"
#endif

static_assert(sizeof(audio_port_config) == 216, "audio_port_config differs from the stock layout");
static_assert(sizeof(audio_patch) == 6924, "audio_patch differs from the stock layout");
static_assert(offsetof(audio_stream_out, update_source_metadata) == 232 &&
                      offsetof(audio_stream_out, set_event_callback) == 240,
              "audio_stream_out head differs from the stock layout");
static_assert(offsetof(audio_stream_in, update_sink_metadata) == 200 &&
                      offsetof(audio_stream_in, update_sink_metadata_v7) == 208,
              "audio_stream_in head differs from the stock layout");
static_assert(offsetof(audio_hw_device, set_audio_port_config) == 296 &&
                      offsetof(audio_hw_device, add_device_effect) == 304,
              "audio_hw_device head differs from the stock layout");

extern "C" {
extern __attribute__((visibility("default"))) audio_module HAL_MODULE_INFO_SYM;
}

namespace {

constexpr char kStockHal[] = "/vendor/lib64/hw/audio.primary.hisi.so";

constexpr uint32_t kMinSampleRate = 44100;
constexpr uint32_t kMaxSampleRate = 192000;
constexpr uint32_t kUnmixedFlags = AUDIO_OUTPUT_FLAG_DIRECT | AUDIO_OUTPUT_FLAG_COMPRESS_OFFLOAD |
                                   AUDIO_OUTPUT_FLAG_MMAP_NOIRQ;

// Android 10 audio_offload_info_t and audio_config, the current ones are larger
struct StockOffloadInfo {
    uint16_t version;
    uint16_t size;
    uint32_t sample_rate;
    audio_channel_mask_t channel_mask;
    audio_format_t format;
    audio_stream_type_t stream_type;
    uint32_t bit_rate;
    int64_t duration_us;
    bool has_video;
    bool is_streaming;
    uint32_t bit_width;
    uint32_t offload_buffer_size;
    audio_usage_t usage;
} __attribute__((aligned(8)));

struct StockConfig {
    uint32_t sample_rate;
    audio_channel_mask_t channel_mask;
    audio_format_t format;
    StockOffloadInfo offload_info;
    uint32_t frame_count;
} __attribute__((aligned(8)));

static_assert(sizeof(StockOffloadInfo) == 48, "stock audio_offload_info_t size");
static_assert(sizeof(StockConfig) == 72 && offsetof(StockConfig, frame_count) == 64,
              "stock audio_config layout");

StockConfig toStock(const audio_config& in) {
    StockConfig out = {};
    out.sample_rate = in.sample_rate;
    out.channel_mask = in.channel_mask;
    out.format = in.format;
    out.frame_count = in.frame_count;
    const audio_offload_info_t& i = in.offload_info;
    StockOffloadInfo& o = out.offload_info;
    if (i.size != 0) {
        o.version = AUDIO_MAKE_OFFLOAD_INFO_VERSION(0, 1);
        o.size = sizeof(StockOffloadInfo);
    }
    o.sample_rate = i.sample_rate;
    o.channel_mask = i.channel_mask;
    o.format = i.format;
    o.stream_type = i.stream_type;
    o.bit_rate = i.bit_rate;
    o.duration_us = i.duration_us;
    o.has_video = i.has_video;
    o.is_streaming = i.is_streaming;
    o.bit_width = i.bit_width;
    o.offload_buffer_size = i.offload_buffer_size;
    o.usage = i.usage;
    return out;
}

void fromStock(const StockConfig& in, audio_config* out) {
    out->sample_rate = in.sample_rate;
    out->channel_mask = in.channel_mask;
    out->format = in.format;
    out->frame_count = in.frame_count;
    const StockOffloadInfo& i = in.offload_info;
    audio_offload_info_t& o = out->offload_info;
    o.sample_rate = i.sample_rate;
    o.channel_mask = i.channel_mask;
    o.format = i.format;
    o.stream_type = i.stream_type;
    o.bit_rate = i.bit_rate;
    o.duration_us = i.duration_us;
    o.has_video = i.has_video;
    o.is_streaming = i.is_streaming;
    o.bit_width = i.bit_width;
    o.offload_buffer_size = i.offload_buffer_size;
    o.usage = i.usage;
}

audio_config* asStock(StockConfig* c) { return reinterpret_cast<audio_config*>(c); }
const audio_config* asStock(const StockConfig* c) { return reinterpret_cast<const audio_config*>(c); }

struct Tuning {
    Tuning(audio_io_handle_t io, size_t channels, uint32_t sampleRate)
        : io(io), channels(channels), chain(sampleRate) {}

    const audio_io_handle_t io;
    const size_t channels;
    std::atomic<bool> speaker = false;
    std::atomic<bool> active = false;
    SpeakerChain chain;
    std::vector<float> buffer;
};

// The public object must stay the first member, callers cast it back
struct Device {
    audio_hw_device device;
    audio_hw_device* stock;
    std::atomic<audio_mode_t> mode = AUDIO_MODE_NORMAL;
};

bool isCallMode(audio_mode_t mode) {
    return mode == AUDIO_MODE_IN_CALL || mode == AUDIO_MODE_IN_COMMUNICATION ||
           mode == AUDIO_MODE_CALL_SCREEN;
}

struct OutStream {
    audio_stream_out stream;
    audio_stream_out* stock;
    Tuning* tuning;
};

struct InStream {
    audio_stream_in stream;
    audio_stream_in* stock;
};

std::mutex gLock;
std::vector<OutStream*> gTuned;

template <class T>
T* self(const void* p) {
    return reinterpret_cast<T*>(const_cast<void*>(p));
}

#define SET(dst, src, fn) ((dst) = (src) ? (fn) : nullptr)

// audio_stream, shared by both directions

template <class W>
audio_stream* stockCommon(const audio_stream* s) {
    return &self<W>(s)->stock->common;
}

template <class W>
uint32_t cGetSampleRate(const audio_stream* s) {
    audio_stream* c = stockCommon<W>(s);
    return c->get_sample_rate(c);
}

template <class W>
int cSetSampleRate(audio_stream* s, uint32_t rate) {
    audio_stream* c = stockCommon<W>(s);
    return c->set_sample_rate(c, rate);
}

template <class W>
size_t cGetBufferSize(const audio_stream* s) {
    audio_stream* c = stockCommon<W>(s);
    return c->get_buffer_size(c);
}

template <class W>
audio_channel_mask_t cGetChannels(const audio_stream* s) {
    audio_stream* c = stockCommon<W>(s);
    return c->get_channels(c);
}

template <class W>
audio_format_t cGetFormat(const audio_stream* s) {
    audio_stream* c = stockCommon<W>(s);
    return c->get_format(c);
}

template <class W>
int cSetFormat(audio_stream* s, audio_format_t format) {
    audio_stream* c = stockCommon<W>(s);
    return c->set_format(c, format);
}

template <class W>
int cStandby(audio_stream* s) {
    audio_stream* c = stockCommon<W>(s);
    return c->standby(c);
}

template <class W>
int cDump(const audio_stream* s, int fd) {
    audio_stream* c = stockCommon<W>(s);
    return c->dump(c, fd);
}

template <class W>
audio_devices_t cGetDevice(const audio_stream* s) {
    audio_stream* c = stockCommon<W>(s);
    return c->get_device(c);
}

template <class W>
int cSetDevice(audio_stream* s, audio_devices_t device) {
    audio_stream* c = stockCommon<W>(s);
    return c->set_device(c, device);
}

template <class W>
int cSetParameters(audio_stream* s, const char* kvPairs) {
    audio_stream* c = stockCommon<W>(s);
    return c->set_parameters(c, kvPairs);
}

template <class W>
char* cGetParameters(const audio_stream* s, const char* keys) {
    audio_stream* c = stockCommon<W>(s);
    return c->get_parameters(c, keys);
}

template <class W>
int cAddAudioEffect(const audio_stream* s, effect_handle_t effect) {
    audio_stream* c = stockCommon<W>(s);
    return c->add_audio_effect(c, effect);
}

template <class W>
int cRemoveAudioEffect(const audio_stream* s, effect_handle_t effect) {
    audio_stream* c = stockCommon<W>(s);
    return c->remove_audio_effect(c, effect);
}

template <class W>
void wrapCommon(audio_stream* dst, const audio_stream* src) {
    SET(dst->get_sample_rate, src->get_sample_rate, cGetSampleRate<W>);
    SET(dst->set_sample_rate, src->set_sample_rate, cSetSampleRate<W>);
    SET(dst->get_buffer_size, src->get_buffer_size, cGetBufferSize<W>);
    SET(dst->get_channels, src->get_channels, cGetChannels<W>);
    SET(dst->get_format, src->get_format, cGetFormat<W>);
    SET(dst->set_format, src->set_format, cSetFormat<W>);
    SET(dst->standby, src->standby, cStandby<W>);
    SET(dst->dump, src->dump, cDump<W>);
    SET(dst->get_device, src->get_device, cGetDevice<W>);
    SET(dst->set_device, src->set_device, cSetDevice<W>);
    SET(dst->set_parameters, src->set_parameters, cSetParameters<W>);
    SET(dst->get_parameters, src->get_parameters, cGetParameters<W>);
    SET(dst->add_audio_effect, src->add_audio_effect, cAddAudioEffect<W>);
    SET(dst->remove_audio_effect, src->remove_audio_effect, cRemoveAudioEffect<W>);
}

// audio_stream_out

audio_stream_out* outStock(const audio_stream_out* s) { return self<OutStream>(s)->stock; }

uint32_t outGetLatency(const audio_stream_out* s) {
    audio_stream_out* o = outStock(s);
    return o->get_latency(o);
}

int outSetVolume(audio_stream_out* s, float left, float right) {
    audio_stream_out* o = outStock(s);
    return o->set_volume(o, left, right);
}

int outStandby(audio_stream* s) {
    Tuning* t = self<OutStream>(s)->tuning;
    if (t != nullptr) t->active = false;
    return cStandby<OutStream>(s);
}

ssize_t outWrite(audio_stream_out* s, const void* data, size_t bytes) {
    OutStream* w = self<OutStream>(s);
    Tuning* t = w->tuning;
    if (t == nullptr) return w->stock->write(w->stock, data, bytes);

    const bool speaker = t->speaker;
    if (speaker && !t->active) t->chain.reset();
    t->active = speaker;
    if (!speaker || data == nullptr) return w->stock->write(w->stock, data, bytes);

    // Single speaker, the stock tuning is mono too
    const size_t channels = t->channels;
    const size_t frames = bytes / (channels * sizeof(float));
    const float scale = 1.f / static_cast<float>(channels);
    const float* src = static_cast<const float*>(data);
    t->buffer.resize(frames * channels);
    float* dst = t->buffer.data();
    for (size_t i = 0; i < frames; i++) {
        float mono = 0.f;
        for (size_t c = 0; c < channels; c++) mono += *src++;
        mono *= scale;
        const float y = t->chain.process(std::isfinite(mono) ? mono : 0.f);
        for (size_t c = 0; c < channels; c++) *dst++ = y;
    }
    return w->stock->write(w->stock, t->buffer.data(), frames * channels * sizeof(float));
}

int outGetRenderPosition(const audio_stream_out* s, uint32_t* dspFrames) {
    audio_stream_out* o = outStock(s);
    return o->get_render_position(o, dspFrames);
}

int outGetNextWriteTimestamp(const audio_stream_out* s, int64_t* timestamp) {
    audio_stream_out* o = outStock(s);
    return o->get_next_write_timestamp(o, timestamp);
}

int outSetCallback(audio_stream_out* s, stream_callback_t callback, void* cookie) {
    audio_stream_out* o = outStock(s);
    return o->set_callback(o, callback, cookie);
}

int outPause(audio_stream_out* s) {
    audio_stream_out* o = outStock(s);
    return o->pause(o);
}

int outResume(audio_stream_out* s) {
    audio_stream_out* o = outStock(s);
    return o->resume(o);
}

int outDrain(audio_stream_out* s, audio_drain_type_t type) {
    audio_stream_out* o = outStock(s);
    return o->drain(o, type);
}

int outFlush(audio_stream_out* s) {
    audio_stream_out* o = outStock(s);
    return o->flush(o);
}

int outGetPresentationPosition(const audio_stream_out* s, uint64_t* frames,
                               struct timespec* timestamp) {
    audio_stream_out* o = outStock(s);
    return o->get_presentation_position(o, frames, timestamp);
}

int outStart(const audio_stream_out* s) {
    audio_stream_out* o = outStock(s);
    return o->start(o);
}

int outStop(const audio_stream_out* s) {
    audio_stream_out* o = outStock(s);
    return o->stop(o);
}

int outCreateMmapBuffer(const audio_stream_out* s, int32_t minSizeFrames,
                        struct audio_mmap_buffer_info* info) {
    audio_stream_out* o = outStock(s);
    return o->create_mmap_buffer(o, minSizeFrames, info);
}

int outGetMmapPosition(const audio_stream_out* s, struct audio_mmap_position* position) {
    audio_stream_out* o = outStock(s);
    return o->get_mmap_position(o, position);
}

void outUpdateSourceMetadata(audio_stream_out* s, const source_metadata_t* metadata) {
    audio_stream_out* o = outStock(s);
    o->update_source_metadata(o, metadata);
}

void wrapOut(OutStream* w) {
    const audio_stream_out* r = w->stock;
    audio_stream_out* s = &w->stream;
    wrapCommon<OutStream>(&s->common, &r->common);
    SET(s->common.standby, r->common.standby, outStandby);
    SET(s->get_latency, r->get_latency, outGetLatency);
    SET(s->set_volume, r->set_volume, outSetVolume);
    SET(s->write, r->write, outWrite);
    SET(s->get_render_position, r->get_render_position, outGetRenderPosition);
    SET(s->get_next_write_timestamp, r->get_next_write_timestamp, outGetNextWriteTimestamp);
    SET(s->set_callback, r->set_callback, outSetCallback);
    SET(s->pause, r->pause, outPause);
    SET(s->resume, r->resume, outResume);
    SET(s->drain, r->drain, outDrain);
    SET(s->flush, r->flush, outFlush);
    SET(s->get_presentation_position, r->get_presentation_position, outGetPresentationPosition);
    SET(s->start, r->start, outStart);
    SET(s->stop, r->stop, outStop);
    SET(s->create_mmap_buffer, r->create_mmap_buffer, outCreateMmapBuffer);
    SET(s->get_mmap_position, r->get_mmap_position, outGetMmapPosition);
    SET(s->update_source_metadata, r->update_source_metadata, outUpdateSourceMetadata);
}

// audio_stream_in

audio_stream_in* inStock(const audio_stream_in* s) { return self<InStream>(s)->stock; }

int inSetGain(audio_stream_in* s, float gain) {
    audio_stream_in* i = inStock(s);
    return i->set_gain(i, gain);
}

ssize_t inRead(audio_stream_in* s, void* buffer, size_t bytes) {
    audio_stream_in* i = inStock(s);
    return i->read(i, buffer, bytes);
}

uint32_t inGetInputFramesLost(audio_stream_in* s) {
    audio_stream_in* i = inStock(s);
    return i->get_input_frames_lost(i);
}

int inGetCapturePosition(const audio_stream_in* s, int64_t* frames, int64_t* time) {
    audio_stream_in* i = inStock(s);
    return i->get_capture_position(i, frames, time);
}

int inStart(const audio_stream_in* s) {
    audio_stream_in* i = inStock(s);
    return i->start(i);
}

int inStop(const audio_stream_in* s) {
    audio_stream_in* i = inStock(s);
    return i->stop(i);
}

int inCreateMmapBuffer(const audio_stream_in* s, int32_t minSizeFrames,
                       struct audio_mmap_buffer_info* info) {
    audio_stream_in* i = inStock(s);
    return i->create_mmap_buffer(i, minSizeFrames, info);
}

int inGetMmapPosition(const audio_stream_in* s, struct audio_mmap_position* position) {
    audio_stream_in* i = inStock(s);
    return i->get_mmap_position(i, position);
}

int inGetActiveMicrophones(const audio_stream_in* s,
                           struct audio_microphone_characteristic_t* micArray, size_t* micCount) {
    audio_stream_in* i = inStock(s);
    return i->get_active_microphones(i, micArray, micCount);
}

int inSetMicrophoneDirection(const audio_stream_in* s, audio_microphone_direction_t direction) {
    audio_stream_in* i = inStock(s);
    return i->set_microphone_direction(i, direction);
}

int inSetMicrophoneFieldDimension(const audio_stream_in* s, float zoom) {
    audio_stream_in* i = inStock(s);
    return i->set_microphone_field_dimension(i, zoom);
}

void inUpdateSinkMetadata(audio_stream_in* s, const sink_metadata_t* metadata) {
    audio_stream_in* i = inStock(s);
    i->update_sink_metadata(i, metadata);
}

void wrapIn(InStream* w) {
    const audio_stream_in* r = w->stock;
    audio_stream_in* s = &w->stream;
    wrapCommon<InStream>(&s->common, &r->common);
    SET(s->set_gain, r->set_gain, inSetGain);
    SET(s->read, r->read, inRead);
    SET(s->get_input_frames_lost, r->get_input_frames_lost, inGetInputFramesLost);
    SET(s->get_capture_position, r->get_capture_position, inGetCapturePosition);
    SET(s->start, r->start, inStart);
    SET(s->stop, r->stop, inStop);
    SET(s->create_mmap_buffer, r->create_mmap_buffer, inCreateMmapBuffer);
    SET(s->get_mmap_position, r->get_mmap_position, inGetMmapPosition);
    SET(s->get_active_microphones, r->get_active_microphones, inGetActiveMicrophones);
    SET(s->set_microphone_direction, r->set_microphone_direction, inSetMicrophoneDirection);
    SET(s->set_microphone_field_dimension, r->set_microphone_field_dimension,
        inSetMicrophoneFieldDimension);
    SET(s->update_sink_metadata, r->update_sink_metadata, inUpdateSinkMetadata);
}

// audio_hw_device

audio_hw_device* devStock(const audio_hw_device* d) { return self<Device>(d)->stock; }

int devClose(hw_device_t* d) {
    Device* w = self<Device>(d);
    const int status = w->stock->common.close(&w->stock->common);
    delete w;
    return status;
}

uint32_t devGetSupportedDevices(const audio_hw_device* d) {
    audio_hw_device* s = devStock(d);
    return s->get_supported_devices(s);
}

int devInitCheck(const audio_hw_device* d) {
    audio_hw_device* s = devStock(d);
    return s->init_check(s);
}

int devSetVoiceVolume(audio_hw_device* d, float volume) {
    audio_hw_device* s = devStock(d);
    return s->set_voice_volume(s, volume);
}

int devSetMasterVolume(audio_hw_device* d, float volume) {
    audio_hw_device* s = devStock(d);
    return s->set_master_volume(s, volume);
}

int devGetMasterVolume(audio_hw_device* d, float* volume) {
    audio_hw_device* s = devStock(d);
    return s->get_master_volume(s, volume);
}

int devSetMode(audio_hw_device* d, audio_mode_t mode) {
    Device* w = self<Device>(d);
    const int status = w->stock->set_mode(w->stock, mode);
    if (status == 0) w->mode.store(mode, std::memory_order_relaxed);
    return status;
}

int devSetMicMute(audio_hw_device* d, bool state) {
    audio_hw_device* s = devStock(d);
    return s->set_mic_mute(s, state);
}

int devGetMicMute(const audio_hw_device* d, bool* state) {
    audio_hw_device* s = devStock(d);
    return s->get_mic_mute(s, state);
}

int devSetParameters(audio_hw_device* d, const char* kvPairs) {
    audio_hw_device* s = devStock(d);
    return s->set_parameters(s, kvPairs);
}

char* devGetParameters(const audio_hw_device* d, const char* keys) {
    audio_hw_device* s = devStock(d);
    return s->get_parameters(s, keys);
}

size_t devGetInputBufferSize(const audio_hw_device* d, const audio_config* config) {
    audio_hw_device* s = devStock(d);
    const StockConfig stock = toStock(*config);
    return s->get_input_buffer_size(s, asStock(&stock));
}

int devOpenOutputStream(audio_hw_device* d, audio_io_handle_t io, audio_devices_t devices,
                        audio_output_flags_t flags, audio_config* config,
                        audio_stream_out** streamOut, const char* address) {
    const audio_mode_t mode = self<Device>(d)->mode.load(std::memory_order_relaxed);
    if ((flags & AUDIO_OUTPUT_FLAG_MMAP_NOIRQ) != 0 &&
        (isCallMode(mode) || devices == AUDIO_DEVICE_OUT_EARPIECE ||
         config->offload_info.usage == AUDIO_USAGE_VOICE_COMMUNICATION)) {
        *streamOut = nullptr;
        return -EINVAL;
    }

    audio_hw_device* s = devStock(d);
    StockConfig stock = toStock(*config);
    audio_stream_out* out = nullptr;
    const int status = s->open_output_stream(s, io, devices, flags, asStock(&stock), &out, address);
    fromStock(stock, config);
    *streamOut = nullptr;
    if (status != 0) return status;
    if (out == nullptr) return -EINVAL;

    OutStream* w = new (std::nothrow) OutStream();
    if (w == nullptr) {
        s->close_output_stream(s, out);
        return -ENOMEM;
    }
    w->stock = out;
    wrapOut(w);

    const size_t channels = audio_channel_count_from_out_mask(config->channel_mask);
    if ((flags & kUnmixedFlags) == 0 && out->write != nullptr) {
        if (config->format == AUDIO_FORMAT_PCM_FLOAT && channels != 0 &&
            config->sample_rate >= kMinSampleRate && config->sample_rate <= kMaxSampleRate) {
            w->tuning = new (std::nothrow) Tuning(io, channels, config->sample_rate);
            if (w->tuning != nullptr) {
                w->tuning->speaker = devices == AUDIO_DEVICE_OUT_SPEAKER;
                std::lock_guard lock(gLock);
                gTuned.push_back(w);
            }
        } else {
            ALOGW("no speaker tuning for io %d: format %#x rate %u", io, config->format,
                  config->sample_rate);
        }
    }

    *streamOut = &w->stream;
    return 0;
}

void devCloseOutputStream(audio_hw_device* d, audio_stream_out* streamOut) {
    audio_hw_device* s = devStock(d);
    OutStream* w = self<OutStream>(streamOut);
    if (w->tuning != nullptr) {
        {
            std::lock_guard lock(gLock);
            gTuned.erase(std::remove(gTuned.begin(), gTuned.end(), w), gTuned.end());
        }
        delete w->tuning;
    }
    s->close_output_stream(s, w->stock);
    delete w;
}

int devOpenInputStream(audio_hw_device* d, audio_io_handle_t io, audio_devices_t devices,
                       audio_config* config, audio_stream_in** streamIn,
                       audio_input_flags_t flags, const char* address, audio_source_t source) {
    audio_hw_device* s = devStock(d);
    StockConfig stock = toStock(*config);
    audio_stream_in* in = nullptr;
    const int status =
            s->open_input_stream(s, io, devices, asStock(&stock), &in, flags, address, source);
    fromStock(stock, config);
    *streamIn = nullptr;
    if (status != 0) return status;
    if (in == nullptr) return -EINVAL;

    InStream* w = new (std::nothrow) InStream();
    if (w == nullptr) {
        s->close_input_stream(s, in);
        return -ENOMEM;
    }
    w->stock = in;
    wrapIn(w);
    *streamIn = &w->stream;
    return 0;
}

void devCloseInputStream(audio_hw_device* d, audio_stream_in* streamIn) {
    audio_hw_device* s = devStock(d);
    InStream* w = self<InStream>(streamIn);
    s->close_input_stream(s, w->stock);
    delete w;
}

int devGetMicrophones(const audio_hw_device* d, struct audio_microphone_characteristic_t* micArray,
                      size_t* micCount) {
    audio_hw_device* s = devStock(d);
    return s->get_microphones(s, micArray, micCount);
}

int devDump(const audio_hw_device* d, int fd) {
    audio_hw_device* s = devStock(d);
    return s->dump(s, fd);
}

int devSetMasterMute(audio_hw_device* d, bool mute) {
    audio_hw_device* s = devStock(d);
    return s->set_master_mute(s, mute);
}

int devGetMasterMute(audio_hw_device* d, bool* mute) {
    audio_hw_device* s = devStock(d);
    return s->get_master_mute(s, mute);
}

int devCreateAudioPatch(audio_hw_device* d, unsigned int numSources,
                        const audio_port_config* sources, unsigned int numSinks,
                        const audio_port_config* sinks, audio_patch_handle_t* handle) {
    audio_hw_device* s = devStock(d);
    const int status = s->create_audio_patch(s, numSources, sources, numSinks, sinks, handle);
    if (status != 0 || numSources == 0 || sources[0].type != AUDIO_PORT_TYPE_MIX) return status;

    const bool speaker = numSinks == 1 && sinks[0].type == AUDIO_PORT_TYPE_DEVICE &&
                         sinks[0].ext.device.type == AUDIO_DEVICE_OUT_SPEAKER;
    std::lock_guard lock(gLock);
    for (OutStream* w : gTuned) {
        if (w->tuning->io == sources[0].ext.mix.handle) w->tuning->speaker = speaker;
    }
    return status;
}

int devReleaseAudioPatch(audio_hw_device* d, audio_patch_handle_t handle) {
    audio_hw_device* s = devStock(d);
    return s->release_audio_patch(s, handle);
}

int devGetAudioPort(audio_hw_device* d, struct audio_port* port) {
    audio_hw_device* s = devStock(d);
    return s->get_audio_port(s, port);
}

int devSetAudioPortConfig(audio_hw_device* d, const struct audio_port_config* config) {
    audio_hw_device* s = devStock(d);
    return s->set_audio_port_config(s, config);
}

void wrapDevice(Device* w) {
    const audio_hw_device* r = w->stock;
    audio_hw_device* d = &w->device;
    d->common.tag = HARDWARE_DEVICE_TAG;
    d->common.version = r->common.version;
    d->common.module = &HAL_MODULE_INFO_SYM.common;
    d->common.close = devClose;
    SET(d->get_supported_devices, r->get_supported_devices, devGetSupportedDevices);
    SET(d->init_check, r->init_check, devInitCheck);
    SET(d->set_voice_volume, r->set_voice_volume, devSetVoiceVolume);
    SET(d->set_master_volume, r->set_master_volume, devSetMasterVolume);
    SET(d->get_master_volume, r->get_master_volume, devGetMasterVolume);
    SET(d->set_mode, r->set_mode, devSetMode);
    SET(d->set_mic_mute, r->set_mic_mute, devSetMicMute);
    SET(d->get_mic_mute, r->get_mic_mute, devGetMicMute);
    SET(d->set_parameters, r->set_parameters, devSetParameters);
    SET(d->get_parameters, r->get_parameters, devGetParameters);
    SET(d->get_input_buffer_size, r->get_input_buffer_size, devGetInputBufferSize);
    SET(d->open_output_stream, r->open_output_stream, devOpenOutputStream);
    SET(d->close_output_stream, r->close_output_stream, devCloseOutputStream);
    SET(d->open_input_stream, r->open_input_stream, devOpenInputStream);
    SET(d->close_input_stream, r->close_input_stream, devCloseInputStream);
    SET(d->get_microphones, r->get_microphones, devGetMicrophones);
    SET(d->dump, r->dump, devDump);
    SET(d->set_master_mute, r->set_master_mute, devSetMasterMute);
    SET(d->get_master_mute, r->get_master_mute, devGetMasterMute);
    SET(d->create_audio_patch, r->create_audio_patch, devCreateAudioPatch);
    SET(d->release_audio_patch, r->release_audio_patch, devReleaseAudioPatch);
    SET(d->get_audio_port, r->get_audio_port, devGetAudioPort);
    SET(d->set_audio_port_config, r->set_audio_port_config, devSetAudioPortConfig);
}

const hw_module_t* stockModule() {
    static const hw_module_t* module = []() -> const hw_module_t* {
        void* lib = dlopen(kStockHal, RTLD_NOW);
        if (lib == nullptr) {
            ALOGE("dlopen failed: %s", dlerror());
            return nullptr;
        }
        auto* m = static_cast<hw_module_t*>(dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR));
        if (m == nullptr || strcmp(m->id, AUDIO_HARDWARE_MODULE_ID) != 0) {
            ALOGE("no audio module in %s", kStockHal);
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

    hw_device_t* stockDevice = nullptr;
    const int status = stock->methods->open(stock, name, &stockDevice);
    if (status != 0) return status;
    if (stockDevice == nullptr) return -EINVAL;

    // The stock hal refcounts a single device, each open gets its own wrapper
    Device* w = new (std::nothrow) Device();
    if (w == nullptr) {
        stockDevice->close(stockDevice);
        return -ENOMEM;
    }
    w->stock = reinterpret_cast<audio_hw_device*>(stockDevice);
    wrapDevice(w);
    *device = &w->device.common;
    return 0;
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
