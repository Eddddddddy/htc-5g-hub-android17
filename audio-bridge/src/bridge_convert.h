// SPDX-License-Identifier: Apache-2.0
// RTX Stage 2-B: explicit 4.0 <-> 5.0 HIDL type conversion helpers (control plane only).
#ifndef RTX_AUDIO_BRIDGE_CONVERT_H
#define RTX_AUDIO_BRIDGE_CONVERT_H

#include <android/hardware/audio/4.0/types.h>
#include <android/hardware/audio/common/4.0/types.h>
#include <android/hardware/audio/effect/4.0/types.h>
#include <android/hardware/audio/5.0/types.h>
#include <android/hardware/audio/common/5.0/types.h>
#include <android/hardware/audio/effect/5.0/types.h>
#include <hidl/HidlSupport.h>
#include <hidl/MQDescriptor.h>
#include <cutils/native_handle.h>
#include <cstring>
#include <vector>

namespace rtxbridge {

namespace A4 = ::android::hardware::audio::V4_0;
namespace A5 = ::android::hardware::audio::V5_0;
namespace C4 = ::android::hardware::audio::common::V4_0;
namespace C5 = ::android::hardware::audio::common::V5_0;
namespace E4 = ::android::hardware::audio::effect::V4_0;
namespace E5 = ::android::hardware::audio::effect::V5_0;
using ::android::hardware::hidl_vec;
using ::android::hardware::hidl_array;
using ::android::hardware::hidl_string;
using ::android::hardware::hidl_memory;
using ::android::hardware::MQDescriptorSync;

template <typename To, typename From>
static inline To ec(From v) { return static_cast<To>(v); }

template <typename To, typename From>
static inline void copyPod(To& to, const From& from) {
    static_assert(sizeof(To) == sizeof(From), "POD size mismatch");
    std::memcpy(&to, &from, sizeof(To));
}

// ---------------- UUID / common simple structs ----------------
static inline C4::Uuid to4(const C5::Uuid& v) {
    C4::Uuid r;
    r.timeLow = v.timeLow; r.timeMid = v.timeMid; r.versionAndTimeHigh = v.versionAndTimeHigh;
    r.variantAndClockSeqHigh = v.variantAndClockSeqHigh; r.node = v.node;
    return r;
}
static inline C5::Uuid to5(const C4::Uuid& v) {
    C5::Uuid r;
    r.timeLow = v.timeLow; r.timeMid = v.timeMid; r.versionAndTimeHigh = v.versionAndTimeHigh;
    r.variantAndClockSeqHigh = v.variantAndClockSeqHigh; r.node = v.node;
    return r;
}

static inline C4::ThreadInfo to4(const C5::ThreadInfo& v) { C4::ThreadInfo r; r.pid = v.pid; r.tid = v.tid; return r; }
static inline C5::ThreadInfo to5(const C4::ThreadInfo& v) { C5::ThreadInfo r; r.pid = v.pid; r.tid = v.tid; return r; }

static inline A4::TimeSpec to4(const A5::TimeSpec& v) { A4::TimeSpec r; r.tvSec = v.tvSec; r.tvNSec = v.tvNSec; return r; }
static inline A5::TimeSpec to5(const A4::TimeSpec& v) { A5::TimeSpec r; r.tvSec = v.tvSec; r.tvNSec = v.tvNSec; return r; }

static inline A4::ParameterValue to4(const A5::ParameterValue& v) { A4::ParameterValue r; r.key = v.key; r.value = v.value; return r; }
static inline A5::ParameterValue to5(const A4::ParameterValue& v) { A5::ParameterValue r; r.key = v.key; r.value = v.value; return r; }
static inline hidl_vec<A4::ParameterValue> to4(const hidl_vec<A5::ParameterValue>& v) {
    hidl_vec<A4::ParameterValue> r; r.resize(v.size()); for (size_t i = 0; i < v.size(); ++i) r[i] = to4(v[i]); return r;
}
static inline hidl_vec<A5::ParameterValue> to5(const hidl_vec<A4::ParameterValue>& v) {
    hidl_vec<A5::ParameterValue> r; r.resize(v.size()); for (size_t i = 0; i < v.size(); ++i) r[i] = to5(v[i]); return r;
}

// ---------------- common: AudioConfig / AudioOffloadInfo / Gain / Port ----------------
static inline C4::AudioOffloadInfo to4(const C5::AudioOffloadInfo& v) {
    C4::AudioOffloadInfo r;
    r.sampleRateHz = v.sampleRateHz; r.channelMask = v.channelMask;
    r.format = ec<C4::AudioFormat>(v.format); r.streamType = ec<C4::AudioStreamType>(v.streamType);
    r.bitRatePerSecond = v.bitRatePerSecond; r.durationMicroseconds = v.durationMicroseconds;
    r.hasVideo = v.hasVideo; r.isStreaming = v.isStreaming; r.bitWidth = v.bitWidth;
    r.bufferSize = v.bufferSize; r.usage = ec<C4::AudioUsage>(v.usage);
    return r;
}
static inline C5::AudioOffloadInfo to5(const C4::AudioOffloadInfo& v) {
    C5::AudioOffloadInfo r;
    r.sampleRateHz = v.sampleRateHz; r.channelMask = v.channelMask;
    r.format = ec<C5::AudioFormat>(v.format); r.streamType = ec<C5::AudioStreamType>(v.streamType);
    r.bitRatePerSecond = v.bitRatePerSecond; r.durationMicroseconds = v.durationMicroseconds;
    r.hasVideo = v.hasVideo; r.isStreaming = v.isStreaming; r.bitWidth = v.bitWidth;
    r.bufferSize = v.bufferSize; r.usage = ec<C5::AudioUsage>(v.usage);
    return r;
}
static inline C4::AudioConfig to4(const C5::AudioConfig& v) {
    C4::AudioConfig r; r.sampleRateHz = v.sampleRateHz; r.channelMask = v.channelMask;
    r.format = ec<C4::AudioFormat>(v.format); r.offloadInfo = to4(v.offloadInfo); r.frameCount = v.frameCount; return r;
}
static inline C5::AudioConfig to5(const C4::AudioConfig& v) {
    C5::AudioConfig r; r.sampleRateHz = v.sampleRateHz; r.channelMask = v.channelMask;
    r.format = ec<C5::AudioFormat>(v.format); r.offloadInfo = to5(v.offloadInfo); r.frameCount = v.frameCount; return r;
}
static inline C4::AudioGain to4(const C5::AudioGain& v) {
    C4::AudioGain r; r.mode = v.mode; r.channelMask = v.channelMask; r.minValue = v.minValue; r.maxValue = v.maxValue;
    r.defaultValue = v.defaultValue; r.stepValue = v.stepValue; r.minRampMs = v.minRampMs; r.maxRampMs = v.maxRampMs; return r;
}
static inline C5::AudioGain to5(const C4::AudioGain& v) {
    C5::AudioGain r; r.mode = v.mode; r.channelMask = v.channelMask; r.minValue = v.minValue; r.maxValue = v.maxValue;
    r.defaultValue = v.defaultValue; r.stepValue = v.stepValue; r.minRampMs = v.minRampMs; r.maxRampMs = v.maxRampMs; return r;
}
static inline C4::AudioGainConfig to4(const C5::AudioGainConfig& v) {
    C4::AudioGainConfig r; r.index = v.index; r.mode = ec<C4::AudioGainMode>(v.mode);
    r.channelMask = ec<C4::AudioChannelMask>(v.channelMask); r.values = v.values; r.rampDurationMs = v.rampDurationMs; return r;
}
static inline C5::AudioGainConfig to5(const C4::AudioGainConfig& v) {
    C5::AudioGainConfig r; r.index = v.index; r.mode = ec<C5::AudioGainMode>(v.mode);
    r.channelMask = ec<C5::AudioChannelMask>(v.channelMask); r.values = v.values; r.rampDurationMs = v.rampDurationMs; return r;
}
static inline C4::AudioPortConfig to4(const C5::AudioPortConfig& v) {
    C4::AudioPortConfig r; r.id = v.id; r.configMask = v.configMask; r.sampleRateHz = v.sampleRateHz;
    r.channelMask = v.channelMask; r.format = ec<C4::AudioFormat>(v.format); r.gain = to4(v.gain);
    r.type = ec<C4::AudioPortType>(v.type); r.role = ec<C4::AudioPortRole>(v.role);
    copyPod(r.ext, v.ext); return r;
}
static inline C5::AudioPortConfig to5(const C4::AudioPortConfig& v) {
    C5::AudioPortConfig r; r.id = v.id; r.configMask = v.configMask; r.sampleRateHz = v.sampleRateHz;
    r.channelMask = v.channelMask; r.format = ec<C5::AudioFormat>(v.format); r.gain = to5(v.gain);
    r.type = ec<C5::AudioPortType>(v.type); r.role = ec<C5::AudioPortRole>(v.role);
    copyPod(r.ext, v.ext); return r;
}
static inline C4::AudioPort to4(const C5::AudioPort& v) {
    C4::AudioPort r; r.id = v.id; r.role = ec<C4::AudioPortRole>(v.role); r.name = v.name;
    r.sampleRates = v.sampleRates; r.channelMasks = v.channelMasks;
    r.formats.resize(v.formats.size()); for (size_t i = 0; i < v.formats.size(); ++i) r.formats[i] = ec<C4::AudioFormat>(v.formats[i]);
    r.gains.resize(v.gains.size()); for (size_t i = 0; i < v.gains.size(); ++i) r.gains[i] = to4(v.gains[i]);
    r.activeConfig = to4(v.activeConfig); r.type = ec<C4::AudioPortType>(v.type); copyPod(r.ext, v.ext); return r;
}
static inline C5::AudioPort to5(const C4::AudioPort& v) {
    C5::AudioPort r; r.id = v.id; r.role = ec<C5::AudioPortRole>(v.role); r.name = v.name;
    r.sampleRates = v.sampleRates; r.channelMasks = v.channelMasks;
    r.formats.resize(v.formats.size()); for (size_t i = 0; i < v.formats.size(); ++i) r.formats[i] = ec<C5::AudioFormat>(v.formats[i]);
    r.gains.resize(v.gains.size()); for (size_t i = 0; i < v.gains.size(); ++i) r.gains[i] = to5(v.gains[i]);
    r.activeConfig = to5(v.activeConfig); r.type = ec<C5::AudioPortType>(v.type); copyPod(r.ext, v.ext); return r;
}

// ---------------- DeviceAddress (4.0: audio@4.0::DeviceAddress; 5.0: common@5.0::DeviceAddress) ----------------
static inline A4::DeviceAddress to4(const C5::DeviceAddress& v) {
    A4::DeviceAddress r; r.device = ec<C4::AudioDevice>(v.device); copyPod(r.address, v.address);
    r.busAddress = v.busAddress; r.rSubmixAddress = v.rSubmixAddress; return r;
}
static inline C5::DeviceAddress to5(const A4::DeviceAddress& v) {
    C5::DeviceAddress r; r.device = ec<C5::AudioDevice>(v.device); copyPod(r.address, v.address);
    r.busAddress = v.busAddress; r.rSubmixAddress = v.rSubmixAddress; return r;
}

// ---------------- Metadata (4.0 in audio@4.0; 5.0 in common@5.0) ----------------
static inline A4::PlaybackTrackMetadata to4(const C5::PlaybackTrackMetadata& v) {
    A4::PlaybackTrackMetadata r; r.usage = ec<C4::AudioUsage>(v.usage); r.contentType = ec<C4::AudioContentType>(v.contentType); r.gain = v.gain; return r;
}
static inline C5::PlaybackTrackMetadata to5(const A4::PlaybackTrackMetadata& v) {
    C5::PlaybackTrackMetadata r; r.usage = ec<C5::AudioUsage>(v.usage); r.contentType = ec<C5::AudioContentType>(v.contentType); r.gain = v.gain; return r;
}
static inline A4::SourceMetadata to4(const C5::SourceMetadata& v) {
    A4::SourceMetadata r; r.tracks.resize(v.tracks.size()); for (size_t i = 0; i < v.tracks.size(); ++i) r.tracks[i] = to4(v.tracks[i]); return r;
}
static inline C5::SourceMetadata to5(const A4::SourceMetadata& v) {
    C5::SourceMetadata r; r.tracks.resize(v.tracks.size()); for (size_t i = 0; i < v.tracks.size(); ++i) r.tracks[i] = to5(v.tracks[i]); return r;
}
// 5.0 -> 4.0: RecordTrackMetadata.destination has no 4.0 counterpart and is intentionally dropped.
static inline A4::RecordTrackMetadata to4(const C5::RecordTrackMetadata& v) {
    A4::RecordTrackMetadata r; r.source = ec<C4::AudioSource>(v.source); r.gain = v.gain; return r;
}
static inline C5::RecordTrackMetadata to5(const A4::RecordTrackMetadata& v) {
    C5::RecordTrackMetadata r; r.source = ec<C5::AudioSource>(v.source); r.gain = v.gain; return r;
}
static inline A4::SinkMetadata to4(const C5::SinkMetadata& v) {
    A4::SinkMetadata r; r.tracks.resize(v.tracks.size()); for (size_t i = 0; i < v.tracks.size(); ++i) r.tracks[i] = to4(v.tracks[i]); return r;
}
static inline C5::SinkMetadata to5(const A4::SinkMetadata& v) {
    C5::SinkMetadata r; r.tracks.resize(v.tracks.size()); for (size_t i = 0; i < v.tracks.size(); ++i) r.tracks[i] = to5(v.tracks[i]); return r;
}

// ---------------- MicrophoneInfo / mmap ----------------
static inline A5::MicrophoneInfo to5(const A4::MicrophoneInfo& v) {
    A5::MicrophoneInfo r; r.deviceId = v.deviceId; r.deviceAddress = to5(v.deviceAddress);
    r.channelMapping.resize(v.channelMapping.size());
    for (size_t i = 0; i < v.channelMapping.size(); ++i) r.channelMapping[i] = ec<A5::AudioMicrophoneChannelMapping>(v.channelMapping[i]);
    r.location = ec<A5::AudioMicrophoneLocation>(v.location); r.group = v.group; r.indexInTheGroup = v.indexInTheGroup;
    r.sensitivity = v.sensitivity; r.maxSpl = v.maxSpl; r.minSpl = v.minSpl;
    r.directionality = ec<A5::AudioMicrophoneDirectionality>(v.directionality);
    r.frequencyResponse.resize(v.frequencyResponse.size());
    for (size_t i = 0; i < v.frequencyResponse.size(); ++i) { r.frequencyResponse[i].frequency = v.frequencyResponse[i].frequency; r.frequencyResponse[i].level = v.frequencyResponse[i].level; }
    r.position.x = v.position.x; r.position.y = v.position.y; r.position.z = v.position.z;
    r.orientation.x = v.orientation.x; r.orientation.y = v.orientation.y; r.orientation.z = v.orientation.z;
    return r;
}
static inline A5::MmapBufferInfo to5(const A4::MmapBufferInfo& v) {
    A5::MmapBufferInfo r; r.sharedMemory = v.sharedMemory; r.bufferSizeFrames = v.bufferSizeFrames;
    r.burstSizeFrames = v.burstSizeFrames; r.flags = v.flags; return r;
}
static inline A5::MmapPosition to5(const A4::MmapPosition& v) {
    A5::MmapPosition r; r.timeNanoseconds = v.timeNanoseconds; r.positionFrames = v.positionFrames; return r;
}

// ---------------- effect structs ----------------
static inline E5::AudioBuffer to5(const E4::AudioBuffer& v) { E5::AudioBuffer r; r.id = v.id; r.frameCount = v.frameCount; r.data = v.data; return r; }
static inline E4::AudioBuffer to4(const E5::AudioBuffer& v) { E4::AudioBuffer r; r.id = v.id; r.frameCount = v.frameCount; r.data = v.data; return r; }
static inline E5::EffectBufferConfig to5(const E4::EffectBufferConfig& v) {
    E5::EffectBufferConfig r; r.buffer = to5(v.buffer); r.samplingRateHz = v.samplingRateHz; r.channels = v.channels;
    r.format = ec<C5::AudioFormat>(v.format); r.accessMode = ec<E5::EffectBufferAccess>(v.accessMode);
    r.mask = v.mask; return r;
}
static inline E4::EffectBufferConfig to4(const E5::EffectBufferConfig& v) {
    E4::EffectBufferConfig r; r.buffer = to4(v.buffer); r.samplingRateHz = v.samplingRateHz; r.channels = v.channels;
    r.format = ec<C4::AudioFormat>(v.format); r.accessMode = ec<E4::EffectBufferAccess>(v.accessMode);
    r.mask = v.mask; return r;
}
static inline E5::EffectConfig to5(const E4::EffectConfig& v) { E5::EffectConfig r; r.inputCfg = to5(v.inputCfg); r.outputCfg = to5(v.outputCfg); return r; }
static inline E4::EffectConfig to4(const E5::EffectConfig& v) { E4::EffectConfig r; r.inputCfg = to4(v.inputCfg); r.outputCfg = to4(v.outputCfg); return r; }
static inline E5::EffectAuxChannelsConfig to5(const E4::EffectAuxChannelsConfig& v) { E5::EffectAuxChannelsConfig r; r.mainChannels = v.mainChannels; r.auxChannels = v.auxChannels; return r; }
static inline E4::EffectAuxChannelsConfig to4(const E5::EffectAuxChannelsConfig& v) { E4::EffectAuxChannelsConfig r; r.mainChannels = v.mainChannels; r.auxChannels = v.auxChannels; return r; }
static inline E5::EffectDescriptor to5(const E4::EffectDescriptor& v) {
    E5::EffectDescriptor r; r.type = to5(v.type); r.uuid = to5(v.uuid); r.flags = v.flags; r.cpuLoad = v.cpuLoad;
    r.memoryUsage = v.memoryUsage; r.name = v.name; r.implementor = v.implementor; return r;
}

// ---------------- cross-version FMQ descriptor clone (data stays in the same shared memory) ----------------
// HIDL MQDescriptorSync<T> is MQDescriptor<T, kSynchronizedReadWrite>; the payload layout only depends on
// the shared-memory grantor list / quantum / flags owned by the HAL. Clone the native handle (dup of the fds)
// and repackage the same grantors as the other version's T. No audio samples are copied.
template <typename ToT, typename FromT>
static inline MQDescriptorSync<ToT> cloneDesc(const MQDescriptorSync<FromT>& src) {
    static_assert(sizeof(ToT) == sizeof(FromT), "FMQ entry size mismatch");
    static_assert(alignof(ToT) == alignof(FromT), "FMQ alignment mismatch");
    std::vector<::android::hardware::GrantorDescriptor> g(
        src.grantors().begin(), src.grantors().end());
    native_handle_t* h = native_handle_clone(src.handle());
    if (h == nullptr) {
        return MQDescriptorSync<ToT>(g, nullptr, src.getQuantum());
    }
    return MQDescriptorSync<ToT>(g, h, src.getQuantum());
}

}  // namespace rtxbridge
#endif
