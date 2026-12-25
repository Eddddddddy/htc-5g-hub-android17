// SPDX-License-Identifier: Apache-2.0
// RTX Stage 2-B/2-C: standalone HIDL 5.0 audio bridge (devices + effects) forwarding to the
// vendor HIDL 4.0 services.  Runs in its own process; audioserver keeps using GSI libaudiohal@5.0.
//
// Two modes:
//   (default)           register android.hardware.audio@5.0::IDevicesFactory/default and
//                      android.hardware.audio.effect@5.0::IEffectsFactory/default and serve forever.
//   --probe [--open]    no registration: connect to the vendor 4.0 services and exercise the 5.0
//                      wrapper objects in-process (initCheck; optionally open+close an output stream).

#define LOG_TAG "rtx_audio_bridge"
#include "rtx_log.h"

#include "bridge_convert.h"

#include <android/hardware/audio/4.0/IDevicesFactory.h>
#include <android/hardware/audio/4.0/IDevice.h>
#include <android/hardware/audio/4.0/IPrimaryDevice.h>
#include <android/hardware/audio/4.0/IStreamOut.h>
#include <android/hardware/audio/4.0/IStreamIn.h>
#include <android/hardware/audio/4.0/IStreamOutCallback.h>
#include <android/hardware/audio/effect/4.0/IEffectsFactory.h>
#include <android/hardware/audio/effect/4.0/IEffect.h>
#include <android/hardware/audio/effect/4.0/IEffectBufferProviderCallback.h>

#include <android/hardware/audio/5.0/IDevicesFactory.h>
#include <android/hardware/audio/5.0/IDevice.h>
#include <android/hardware/audio/5.0/IPrimaryDevice.h>
#include <android/hardware/audio/5.0/IStreamOut.h>
#include <android/hardware/audio/5.0/IStreamIn.h>
#include <android/hardware/audio/5.0/IStreamOutCallback.h>
#include <android/hardware/audio/effect/5.0/IEffectsFactory.h>
#include <android/hardware/audio/effect/5.0/IEffect.h>
#include <android/hardware/audio/effect/5.0/IEffectBufferProviderCallback.h>
#include <android/hidl/manager/1.1/IServiceManager.h>

#include <hidl/HidlTransportSupport.h>
#include <hidl/ServiceManagement.h>
#include <hwbinder/ProcessState.h>
#include <hwbinder/IPCThreadState.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <unistd.h>

using namespace rtxbridge;
using ::android::sp;
using ::android::hardware::Return;
using ::android::hardware::Void;
using ::android::hardware::hidl_string;
using ::android::hardware::hidl_vec;
using ::android::hardware::hidl_bitfield;
using ::android::hardware::hidl_death_recipient;

// ------------------------------------------------------------------------------------------------
// Global state: vendor 4.0 proxies + death detection
// ------------------------------------------------------------------------------------------------
static std::mutex g_proxy_mu;
static sp<A4::IDevicesFactory> g_dev4;
static sp<E4::IEffectsFactory> g_eff4;
static std::atomic<bool> g_dead{false};

struct BridgeDeathRecipient : public hidl_death_recipient {
    void serviceDied(uint64_t cookie, const ::android::wp<::android::hidl::base::V1_0::IBase>& who) override {
        (void)who;
        ALOGE("vendor 4.0 HAL died (cookie=%llu); requesting bridge restart", (unsigned long long)cookie);
        g_dead.store(true);
    }
};
static sp<BridgeDeathRecipient> g_deathRecipient = new BridgeDeathRecipient();

static sp<A4::IDevicesFactory> getDev4(bool wait) {
    {
        std::lock_guard<std::mutex> lk(g_proxy_mu);
        if (g_dev4 != nullptr) return g_dev4;
    }
    sp<A4::IDevicesFactory> p;
    for (int i = 0; i < (wait ? 160 : 1); ++i) {
        p = A4::IDevicesFactory::tryGetService("default");
        if (p != nullptr) break;
        if (!wait) break;
        usleep(50000);
    }
    if (p == nullptr) return nullptr;
    std::lock_guard<std::mutex> lk(g_proxy_mu);
    if (g_dev4 == nullptr) {
        g_dev4 = p;
        auto ld = g_dev4->linkToDeath(g_deathRecipient, 0);
        ALOGI("connected 4.0 IDevicesFactory/default (linkToDeath=%d)", ld.isOk() ? (int)ld : -1);
    }
    return g_dev4;
}

static sp<E4::IEffectsFactory> getEff4(bool wait) {
    {
        std::lock_guard<std::mutex> lk(g_proxy_mu);
        if (g_eff4 != nullptr) return g_eff4;
    }
    sp<E4::IEffectsFactory> p;
    for (int i = 0; i < (wait ? 160 : 1); ++i) {
        p = E4::IEffectsFactory::tryGetService("default");
        if (p != nullptr) break;
        if (!wait) break;
        usleep(50000);
    }
    if (p == nullptr) return nullptr;
    std::lock_guard<std::mutex> lk(g_proxy_mu);
    if (g_eff4 == nullptr) {
        g_eff4 = p;
        auto ld = g_eff4->linkToDeath(g_deathRecipient, 0);
        ALOGI("connected 4.0 IEffectsFactory/default (linkToDeath=%d)", ld.isOk() ? (int)ld : -1);
    }
    return g_eff4;
}

static inline void logOpenFailure(const char* what, const char* detail) {
    ALOGE("%s failed: %s", what, detail ? detail : "(none)");
}

// vector helpers
static inline hidl_vec<C5::AudioFormat> to5Fmts(const hidl_vec<C4::AudioFormat>& v) {
    hidl_vec<C5::AudioFormat> r; r.resize(v.size()); for (size_t i = 0; i < v.size(); ++i) r[i] = ec<C5::AudioFormat>(v[i]); return r;
}
static inline hidl_vec<A4::DeviceAddress> to4Addrs(const hidl_vec<C5::DeviceAddress>& v) {
    hidl_vec<A4::DeviceAddress> r; r.resize(v.size()); for (size_t i = 0; i < v.size(); ++i) r[i] = to4(v[i]); return r;
}
static inline hidl_vec<C5::DeviceAddress> to5Addrs(const hidl_vec<A4::DeviceAddress>& v) {
    hidl_vec<C5::DeviceAddress> r; r.resize(v.size()); for (size_t i = 0; i < v.size(); ++i) r[i] = to5(v[i]); return r;
}
static inline hidl_vec<A5::MicrophoneInfo> to5Mics(const hidl_vec<A4::MicrophoneInfo>& v) {
    hidl_vec<A5::MicrophoneInfo> r; r.resize(v.size()); for (size_t i = 0; i < v.size(); ++i) r[i] = to5(v[i]); return r;
}
static inline Return<A5::Result> convRet(const Return<A4::Result>& r) {
    return Return<A5::Result>(ec<A5::Result>(r.withDefault(A4::Result::NOT_INITIALIZED)));
}

// Overload for effect@4.0 Result (distinct enum type, same numeric values).
static inline Return<E5::Result> convRet(const Return<E4::Result>& r) {
    return Return<E5::Result>(ec<E5::Result>(r.withDefault(E4::Result::NOT_INITIALIZED)));
}

// ================================================================================================
// 5.0 IStreamOut wrapper
// ================================================================================================
class BridgeStreamOut5 : public A5::IStreamOut {
public:
    explicit BridgeStreamOut5(const sp<A4::IStreamOut>& s4) : m4(s4) {}

    // ----- IStream -----
    Return<uint64_t> getFrameSize() override { return m4 ? m4->getFrameSize() : Return<uint64_t>(0); }
    Return<uint64_t> getFrameCount() override { return m4 ? m4->getFrameCount() : Return<uint64_t>(0); }
    Return<uint64_t> getBufferSize() override { return m4 ? m4->getBufferSize() : Return<uint64_t>(0); }
    Return<uint32_t> getSampleRate() override { return m4 ? m4->getSampleRate() : Return<uint32_t>(0); }
    Return<void> getSupportedSampleRates(C5::AudioFormat format, getSupportedSampleRates_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<uint32_t>()); return Void(); }
        m4->getSupportedSampleRates(ec<C4::AudioFormat>(format), [&](A4::Result r, const hidl_vec<uint32_t>& v) { _cb(ec<A5::Result>(r), v); });
        return Void();
    }
    Return<A5::Result> setSampleRate(uint32_t sampleRateHz) override { return m4 ? convRet(m4->setSampleRate(sampleRateHz)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<hidl_bitfield<C5::AudioChannelMask>> getChannelMask() override { return m4 ? m4->getChannelMask() : Return<hidl_bitfield<C5::AudioChannelMask>>(0); }
    Return<void> getSupportedChannelMasks(C5::AudioFormat format, getSupportedChannelMasks_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<hidl_bitfield<C5::AudioChannelMask>>()); return Void(); }
        m4->getSupportedChannelMasks(ec<C4::AudioFormat>(format), [&](A4::Result r, const hidl_vec<hidl_bitfield<C4::AudioChannelMask>>& v) { _cb(ec<A5::Result>(r), v); });
        return Void();
    }
    Return<A5::Result> setChannelMask(hidl_bitfield<C5::AudioChannelMask> mask) override { return m4 ? convRet(m4->setChannelMask(mask)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<C5::AudioFormat> getFormat() override { return m4 ? Return<C5::AudioFormat>(ec<C5::AudioFormat>(m4->getFormat().withDefault(C4::AudioFormat::DEFAULT))) : Return<C5::AudioFormat>(C5::AudioFormat::DEFAULT); }
    Return<void> getSupportedFormats(getSupportedFormats_cb _cb) override {
        if (!m4) { _cb(hidl_vec<C5::AudioFormat>()); return Void(); }
        m4->getSupportedFormats([&](const hidl_vec<C4::AudioFormat>& v) { _cb(to5Fmts(v)); });
        return Void();
    }
    Return<A5::Result> setFormat(C5::AudioFormat format) override { return m4 ? convRet(m4->setFormat(ec<C4::AudioFormat>(format))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getAudioProperties(getAudioProperties_cb _cb) override {
        if (!m4) { _cb(0, 0, C5::AudioFormat::DEFAULT); return Void(); }
        m4->getAudioProperties([&](uint32_t rate, hidl_bitfield<C4::AudioChannelMask> mask, C4::AudioFormat fmt) { _cb(rate, mask, ec<C5::AudioFormat>(fmt)); });
        return Void();
    }
    Return<A5::Result> addEffect(uint64_t effectId) override { return m4 ? convRet(m4->addEffect(effectId)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> removeEffect(uint64_t effectId) override { return m4 ? convRet(m4->removeEffect(effectId)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> standby() override { return m4 ? convRet(m4->standby()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getDevices(getDevices_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<C5::DeviceAddress>()); return Void(); }
        m4->getDevices([&](A4::Result r, const hidl_vec<A4::DeviceAddress>& v) { _cb(ec<A5::Result>(r), to5Addrs(v)); });
        return Void();
    }
    Return<A5::Result> setDevices(const hidl_vec<C5::DeviceAddress>& devices) override { return m4 ? convRet(m4->setDevices(to4Addrs(devices))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> setHwAvSync(uint32_t hwAvSync) override { return m4 ? convRet(m4->setHwAvSync(hwAvSync)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getParameters(const hidl_vec<A5::ParameterValue>& context, const hidl_vec<hidl_string>& keys, getParameters_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<A5::ParameterValue>()); return Void(); }
        m4->getParameters(to4(context), keys, [&](A4::Result r, const hidl_vec<A4::ParameterValue>& v) { _cb(ec<A5::Result>(r), to5(v)); });
        return Void();
    }
    Return<A5::Result> setParameters(const hidl_vec<A5::ParameterValue>& context, const hidl_vec<A5::ParameterValue>& parameters) override {
        return m4 ? convRet(m4->setParameters(to4(context), to4(parameters))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED);
    }
    Return<A5::Result> start() override { return m4 ? convRet(m4->start()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> stop() override { return m4 ? convRet(m4->stop()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> createMmapBuffer(int32_t minSizeFrames, createMmapBuffer_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, A5::MmapBufferInfo{}); return Void(); }
        m4->createMmapBuffer(minSizeFrames, [&](A4::Result r, const A4::MmapBufferInfo& info) { _cb(ec<A5::Result>(r), to5(info)); });
        return Void();
    }
    Return<void> getMmapPosition(getMmapPosition_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, A5::MmapPosition{}); return Void(); }
        m4->getMmapPosition([&](A4::Result r, const A4::MmapPosition& pos) { _cb(ec<A5::Result>(r), to5(pos)); });
        return Void();
    }
    Return<A5::Result> close() override { return m4 ? convRet(m4->close()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }

    // ----- IStreamOut -----
    Return<uint32_t> getLatency() override { return m4 ? m4->getLatency() : Return<uint32_t>(0); }
    Return<A5::Result> setVolume(float left, float right) override { return m4 ? convRet(m4->setVolume(left, right)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> updateSourceMetadata(const C5::SourceMetadata& sourceMetadata) override {
        if (m4) m4->updateSourceMetadata(to4(sourceMetadata));
        return Void();
    }
    Return<void> prepareForWriting(uint32_t frameSize, uint32_t framesCount, prepareForWriting_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, MQDescriptorSync<A5::IStreamOut::WriteCommand>(), MQDescriptorSync<uint8_t>(), MQDescriptorSync<A5::IStreamOut::WriteStatus>(), C5::ThreadInfo{}); return Void(); }
        m4->prepareForWriting(frameSize, framesCount, [&](A4::Result r,
                const MQDescriptorSync<A4::IStreamOut::WriteCommand>& c, const MQDescriptorSync<uint8_t>& d,
                const MQDescriptorSync<A4::IStreamOut::WriteStatus>& s, const C4::ThreadInfo& ti) {
            _cb(ec<A5::Result>(r), cloneDesc<A5::IStreamOut::WriteCommand>(c), cloneDesc<uint8_t>(d),
                cloneDesc<A5::IStreamOut::WriteStatus>(s), to5(ti));
        });
        return Void();
    }
    Return<void> getRenderPosition(getRenderPosition_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, 0); return Void(); }
        m4->getRenderPosition([&](A4::Result r, uint32_t dspFrames) { _cb(ec<A5::Result>(r), dspFrames); });
        return Void();
    }
    Return<void> getNextWriteTimestamp(getNextWriteTimestamp_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, 0); return Void(); }
        m4->getNextWriteTimestamp([&](A4::Result r, int64_t ts) { _cb(ec<A5::Result>(r), ts); });
        return Void();
    }
    Return<A5::Result> setCallback(const sp<A5::IStreamOutCallback>& callback) override;
    Return<A5::Result> clearCallback() override {
        mCb4.clear();
        return m4 ? convRet(m4->clearCallback()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED);
    }
    Return<void> supportsPauseAndResume(supportsPauseAndResume_cb _cb) override {
        if (!m4) { _cb(false, false); return Void(); }
        m4->supportsPauseAndResume([&](bool p, bool r) { _cb(p, r); });
        return Void();
    }
    Return<A5::Result> pause() override { return m4 ? convRet(m4->pause()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> resume() override { return m4 ? convRet(m4->resume()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<bool> supportsDrain() override { return m4 ? m4->supportsDrain() : Return<bool>(false); }
    Return<A5::Result> drain(A5::AudioDrain type) override { return m4 ? convRet(m4->drain(ec<A4::AudioDrain>(type))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> flush() override { return m4 ? convRet(m4->flush()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getPresentationPosition(getPresentationPosition_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, 0, A5::TimeSpec{}); return Void(); }
        m4->getPresentationPosition([&](A4::Result r, uint64_t frames, const A4::TimeSpec& ts) { _cb(ec<A5::Result>(r), frames, to5(ts)); });
        return Void();
    }
    Return<A5::Result> selectPresentation(int32_t presentationId, int32_t programId) override { return m4 ? convRet(m4->selectPresentation(presentationId, programId)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }

private:
    sp<A4::IStreamOut> m4;
    sp<A4::IStreamOutCallback> mCb4;
};

// ================================================================================================
// 5.0 IStreamIn wrapper (basic IStream + IStreamIn forwarding)
// ================================================================================================
class BridgeStreamIn5 : public A5::IStreamIn {
public:
    explicit BridgeStreamIn5(const sp<A4::IStreamIn>& s4) : m4(s4) {}

    // ----- IStream -----
    Return<uint64_t> getFrameSize() override { return m4 ? m4->getFrameSize() : Return<uint64_t>(0); }
    Return<uint64_t> getFrameCount() override { return m4 ? m4->getFrameCount() : Return<uint64_t>(0); }
    Return<uint64_t> getBufferSize() override { return m4 ? m4->getBufferSize() : Return<uint64_t>(0); }
    Return<uint32_t> getSampleRate() override { return m4 ? m4->getSampleRate() : Return<uint32_t>(0); }
    Return<void> getSupportedSampleRates(C5::AudioFormat format, getSupportedSampleRates_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<uint32_t>()); return Void(); }
        m4->getSupportedSampleRates(ec<C4::AudioFormat>(format), [&](A4::Result r, const hidl_vec<uint32_t>& v) { _cb(ec<A5::Result>(r), v); });
        return Void();
    }
    Return<A5::Result> setSampleRate(uint32_t sampleRateHz) override { return m4 ? convRet(m4->setSampleRate(sampleRateHz)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<hidl_bitfield<C5::AudioChannelMask>> getChannelMask() override { return m4 ? m4->getChannelMask() : Return<hidl_bitfield<C5::AudioChannelMask>>(0); }
    Return<void> getSupportedChannelMasks(C5::AudioFormat format, getSupportedChannelMasks_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<hidl_bitfield<C5::AudioChannelMask>>()); return Void(); }
        m4->getSupportedChannelMasks(ec<C4::AudioFormat>(format), [&](A4::Result r, const hidl_vec<hidl_bitfield<C4::AudioChannelMask>>& v) { _cb(ec<A5::Result>(r), v); });
        return Void();
    }
    Return<A5::Result> setChannelMask(hidl_bitfield<C5::AudioChannelMask> mask) override { return m4 ? convRet(m4->setChannelMask(mask)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<C5::AudioFormat> getFormat() override { return m4 ? Return<C5::AudioFormat>(ec<C5::AudioFormat>(m4->getFormat().withDefault(static_cast<C4::AudioFormat>(0)))) : Return<C5::AudioFormat>(static_cast<C5::AudioFormat>(0)); }
    Return<void> getSupportedFormats(getSupportedFormats_cb _cb) override {
        if (!m4) { _cb(hidl_vec<C5::AudioFormat>()); return Void(); }
        m4->getSupportedFormats([&](const hidl_vec<C4::AudioFormat>& v) { _cb(to5Fmts(v)); });
        return Void();
    }
    Return<A5::Result> setFormat(C5::AudioFormat format) override { return m4 ? convRet(m4->setFormat(ec<C4::AudioFormat>(format))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getAudioProperties(getAudioProperties_cb _cb) override {
        if (!m4) { _cb(0, 0, static_cast<C5::AudioFormat>(0)); return Void(); }
        m4->getAudioProperties([&](uint32_t rate, hidl_bitfield<C4::AudioChannelMask> mask, C4::AudioFormat fmt) { _cb(rate, mask, ec<C5::AudioFormat>(fmt)); });
        return Void();
    }
    Return<A5::Result> addEffect(uint64_t effectId) override { return m4 ? convRet(m4->addEffect(effectId)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> removeEffect(uint64_t effectId) override { return m4 ? convRet(m4->removeEffect(effectId)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> standby() override { return m4 ? convRet(m4->standby()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getDevices(getDevices_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<C5::DeviceAddress>()); return Void(); }
        m4->getDevices([&](A4::Result r, const hidl_vec<A4::DeviceAddress>& v) { _cb(ec<A5::Result>(r), to5Addrs(v)); });
        return Void();
    }
    Return<A5::Result> setDevices(const hidl_vec<C5::DeviceAddress>& devices) override { return m4 ? convRet(m4->setDevices(to4Addrs(devices))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> setHwAvSync(uint32_t hwAvSync) override { return m4 ? convRet(m4->setHwAvSync(hwAvSync)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getParameters(const hidl_vec<A5::ParameterValue>& context, const hidl_vec<hidl_string>& keys, getParameters_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<A5::ParameterValue>()); return Void(); }
        m4->getParameters(to4(context), keys, [&](A4::Result r, const hidl_vec<A4::ParameterValue>& v) { _cb(ec<A5::Result>(r), to5(v)); });
        return Void();
    }
    Return<A5::Result> setParameters(const hidl_vec<A5::ParameterValue>& context, const hidl_vec<A5::ParameterValue>& parameters) override {
        return m4 ? convRet(m4->setParameters(to4(context), to4(parameters))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED);
    }
    Return<A5::Result> start() override { return m4 ? convRet(m4->start()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> stop() override { return m4 ? convRet(m4->stop()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> createMmapBuffer(int32_t minSizeFrames, createMmapBuffer_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, A5::MmapBufferInfo{}); return Void(); }
        m4->createMmapBuffer(minSizeFrames, [&](A4::Result r, const A4::MmapBufferInfo& info) { _cb(ec<A5::Result>(r), to5(info)); });
        return Void();
    }
    Return<void> getMmapPosition(getMmapPosition_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, A5::MmapPosition{}); return Void(); }
        m4->getMmapPosition([&](A4::Result r, const A4::MmapPosition& pos) { _cb(ec<A5::Result>(r), to5(pos)); });
        return Void();
    }
    Return<A5::Result> close() override { return m4 ? convRet(m4->close()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }

    // ----- IStreamIn -----
    Return<void> getAudioSource(getAudioSource_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, static_cast<C5::AudioSource>(0)); return Void(); }
        m4->getAudioSource([&](A4::Result r, C4::AudioSource src) { _cb(ec<A5::Result>(r), ec<C5::AudioSource>(src)); });
        return Void();
    }
    Return<A5::Result> setGain(float gain) override { return m4 ? convRet(m4->setGain(gain)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> updateSinkMetadata(const C5::SinkMetadata& sinkMetadata) override {
        if (m4) m4->updateSinkMetadata(to4(sinkMetadata));
        return Void();
    }
    Return<void> prepareForReading(uint32_t frameSize, uint32_t framesCount, prepareForReading_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, MQDescriptorSync<A5::IStreamIn::ReadParameters>(), MQDescriptorSync<uint8_t>(), MQDescriptorSync<A5::IStreamIn::ReadStatus>(), C5::ThreadInfo{}); return Void(); }
        m4->prepareForReading(frameSize, framesCount, [&](A4::Result r,
                const MQDescriptorSync<A4::IStreamIn::ReadParameters>& c, const MQDescriptorSync<uint8_t>& d,
                const MQDescriptorSync<A4::IStreamIn::ReadStatus>& s, const C4::ThreadInfo& ti) {
            _cb(ec<A5::Result>(r), cloneDesc<A5::IStreamIn::ReadParameters>(c), cloneDesc<uint8_t>(d),
                cloneDesc<A5::IStreamIn::ReadStatus>(s), to5(ti));
        });
        return Void();
    }
    Return<uint32_t> getInputFramesLost() override { return m4 ? m4->getInputFramesLost() : Return<uint32_t>(0); }
    Return<void> getCapturePosition(getCapturePosition_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, 0, 0); return Void(); }
        m4->getCapturePosition([&](A4::Result r, uint64_t frames, uint64_t time) { _cb(ec<A5::Result>(r), frames, time); });
        return Void();
    }
    Return<void> getActiveMicrophones(getActiveMicrophones_cb _cb) override {
        if (!m4) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<A5::MicrophoneInfo>()); return Void(); }
        m4->getActiveMicrophones([&](A4::Result r, const hidl_vec<A4::MicrophoneInfo>& v) { _cb(ec<A5::Result>(r), to5Mics(v)); });
        return Void();
    }
    // 5.0-only optional methods: vendor 4.0 HAL has no counterpart -> spec-mandated NOT_SUPPORTED.
    Return<A5::Result> setMicrophoneDirection(A5::MicrophoneDirection) override { return A5::Result::NOT_SUPPORTED; }
    Return<A5::Result> setMicrophoneFieldDimension(float) override { return A5::Result::NOT_SUPPORTED; }

private:
    sp<A4::IStreamIn> m4;
};

class BridgeStreamOutCallback4 : public A4::IStreamOutCallback {
public:
    explicit BridgeStreamOutCallback4(const sp<A5::IStreamOutCallback>& cb5) : m5(cb5) {}
    Return<void> onWriteReady() override { if (m5) m5->onWriteReady(); return Void(); }
    Return<void> onDrainReady() override { if (m5) m5->onDrainReady(); return Void(); }
    Return<void> onError() override { if (m5) m5->onError(); return Void(); }
private:
    sp<A5::IStreamOutCallback> m5;
};

inline Return<A5::Result> BridgeStreamOut5::setCallback(const sp<A5::IStreamOutCallback>& callback) {
    if (!m4) return A5::Result::NOT_INITIALIZED;
    if (callback == nullptr) {
        mCb4.clear();
        return convRet(m4->setCallback(nullptr));
    }
    mCb4 = new BridgeStreamOutCallback4(callback);
    return convRet(m4->setCallback(mCb4));
}

static inline hidl_vec<C4::AudioPortConfig> to4(const hidl_vec<C5::AudioPortConfig>& v) {
    hidl_vec<C4::AudioPortConfig> r; r.resize(v.size()); for (size_t i = 0; i < v.size(); ++i) r[i] = to4(v[i]); return r;
}

// ================================================================================================
// 5.0 IDevice methods (shared by BridgeDevice5 and BridgePrimaryDevice5)
// ================================================================================================
#define BRIDGE_DEVICE_METHODS \
    Return<A5::Result> initCheck() override { auto d = dev4(); return d ? convRet(d->initCheck()) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); } \
    Return<A5::Result> setMasterVolume(float volume) override { auto d = dev4(); return d ? convRet(d->setMasterVolume(volume)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); } \
    Return<void> getMasterVolume(getMasterVolume_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, 0.0f); return Void(); } d->getMasterVolume([&](A4::Result r, float v) { _cb(ec<A5::Result>(r), v); }); return Void(); } \
    Return<A5::Result> setMicMute(bool mute) override { auto d = dev4(); return d ? convRet(d->setMicMute(mute)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); } \
    Return<void> getMicMute(getMicMute_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, false); return Void(); } d->getMicMute([&](A4::Result r, bool v) { _cb(ec<A5::Result>(r), v); }); return Void(); } \
    Return<A5::Result> setMasterMute(bool mute) override { auto d = dev4(); return d ? convRet(d->setMasterMute(mute)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); } \
    Return<void> getMasterMute(getMasterMute_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, false); return Void(); } d->getMasterMute([&](A4::Result r, bool v) { _cb(ec<A5::Result>(r), v); }); return Void(); } \
    Return<void> getInputBufferSize(const C5::AudioConfig& config, getInputBufferSize_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, 0); return Void(); } d->getInputBufferSize(to4(config), [&](A4::Result r, uint64_t sz) { _cb(ec<A5::Result>(r), sz); }); return Void(); } \
    Return<void> openOutputStream(int32_t ioHandle, const C5::DeviceAddress& device, const C5::AudioConfig& config, hidl_bitfield<C5::AudioOutputFlag> flags, const C5::SourceMetadata& sourceMetadata, openOutputStream_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, nullptr, C5::AudioConfig{}); return Void(); } d->openOutputStream(ioHandle, to4(device), to4(config), flags, to4(sourceMetadata), [&](A4::Result r, const sp<A4::IStreamOut>& out, const C4::AudioConfig& suggested) { sp<A5::IStreamOut> w; if (r == A4::Result::OK && out != nullptr) w = new BridgeStreamOut5(out); _cb(ec<A5::Result>(r), w, to5(suggested)); }); return Void(); } \
    Return<void> openInputStream(int32_t ioHandle, const C5::DeviceAddress& device, const C5::AudioConfig& config, hidl_bitfield<C5::AudioInputFlag> flags, const C5::SinkMetadata& sinkMetadata, openInputStream_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, nullptr, C5::AudioConfig{}); return Void(); } d->openInputStream(ioHandle, to4(device), to4(config), flags, to4(sinkMetadata), [&](A4::Result r, const sp<A4::IStreamIn>& in, const C4::AudioConfig& suggested) { sp<A5::IStreamIn> w; if (r == A4::Result::OK && in != nullptr) w = new BridgeStreamIn5(in); _cb(ec<A5::Result>(r), w, to5(suggested)); }); return Void(); } \
    Return<bool> supportsAudioPatches() override { auto d = dev4(); return d ? d->supportsAudioPatches() : Return<bool>(false); } \
    Return<void> createAudioPatch(const hidl_vec<C5::AudioPortConfig>& sources, const hidl_vec<C5::AudioPortConfig>& sinks, createAudioPatch_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, 0); return Void(); } d->createAudioPatch(to4(sources), to4(sinks), [&](A4::Result r, int32_t patch) { _cb(ec<A5::Result>(r), patch); }); return Void(); } \
    Return<A5::Result> releaseAudioPatch(int32_t patch) override { auto d = dev4(); return d ? convRet(d->releaseAudioPatch(patch)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); } \
    Return<void> getAudioPort(const C5::AudioPort& port, getAudioPort_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, C5::AudioPort{}); return Void(); } d->getAudioPort(to4(port), [&](A4::Result r, const C4::AudioPort& rp) { _cb(ec<A5::Result>(r), to5(rp)); }); return Void(); } \
    Return<A5::Result> setAudioPortConfig(const C5::AudioPortConfig& config) override { auto d = dev4(); return d ? convRet(d->setAudioPortConfig(to4(config))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); } \
    Return<void> getHwAvSync(getHwAvSync_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, 0); return Void(); } d->getHwAvSync([&](A4::Result r, uint32_t v) { _cb(ec<A5::Result>(r), v); }); return Void(); } \
    Return<A5::Result> setScreenState(bool turnedOn) override { auto d = dev4(); return d ? convRet(d->setScreenState(turnedOn)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); } \
    Return<void> getParameters(const hidl_vec<A5::ParameterValue>& context, const hidl_vec<hidl_string>& keys, getParameters_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<A5::ParameterValue>()); return Void(); } d->getParameters(to4(context), keys, [&](A4::Result r, const hidl_vec<A4::ParameterValue>& p) { _cb(ec<A5::Result>(r), to5(p)); }); return Void(); } \
    Return<A5::Result> setParameters(const hidl_vec<A5::ParameterValue>& context, const hidl_vec<A5::ParameterValue>& parameters) override { auto d = dev4(); return d ? convRet(d->setParameters(to4(context), to4(parameters))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); } \
    Return<void> getMicrophones(getMicrophones_cb _cb) override { auto d = dev4(); if (!d) { _cb(A5::Result::NOT_INITIALIZED, hidl_vec<A5::MicrophoneInfo>()); return Void(); } d->getMicrophones([&](A4::Result r, const hidl_vec<A4::MicrophoneInfo>& v) { _cb(ec<A5::Result>(r), to5Mics(v)); }); return Void(); } \
    Return<A5::Result> setConnectedState(const C5::DeviceAddress& address, bool connected) override { auto d = dev4(); return d ? convRet(d->setConnectedState(to4(address), connected)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }

class BridgeDevice5 : public A5::IDevice {
public:
    explicit BridgeDevice5(const sp<A4::IDevice>& d4) : m4(d4) {}
    sp<A4::IDevice> dev4() { return m4; }
    BRIDGE_DEVICE_METHODS
private:
    sp<A4::IDevice> m4;
};

class BridgePrimaryDevice5 : public A5::IPrimaryDevice {
public:
    explicit BridgePrimaryDevice5(const sp<A4::IPrimaryDevice>& p4) : mP4(p4) {}
    sp<A4::IDevice> dev4() { return mP4; }
    BRIDGE_DEVICE_METHODS
    Return<A5::Result> setVoiceVolume(float volume) override { return mP4 ? convRet(mP4->setVoiceVolume(volume)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> setMode(C5::AudioMode mode) override { return mP4 ? convRet(mP4->setMode(ec<C4::AudioMode>(mode))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> setBtScoHeadsetDebugName(const hidl_string& name) override { return mP4 ? convRet(mP4->setBtScoHeadsetDebugName(name)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getBtScoNrecEnabled(getBtScoNrecEnabled_cb _cb) override { if (!mP4) { _cb(A5::Result::NOT_INITIALIZED, false); return Void(); } mP4->getBtScoNrecEnabled([&](A4::Result r, bool e) { _cb(ec<A5::Result>(r), e); }); return Void(); }
    Return<A5::Result> setBtScoNrecEnabled(bool enabled) override { return mP4 ? convRet(mP4->setBtScoNrecEnabled(enabled)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getBtScoWidebandEnabled(getBtScoWidebandEnabled_cb _cb) override { if (!mP4) { _cb(A5::Result::NOT_INITIALIZED, false); return Void(); } mP4->getBtScoWidebandEnabled([&](A4::Result r, bool e) { _cb(ec<A5::Result>(r), e); }); return Void(); }
    Return<A5::Result> setBtScoWidebandEnabled(bool enabled) override { return mP4 ? convRet(mP4->setBtScoWidebandEnabled(enabled)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getBtHfpEnabled(getBtHfpEnabled_cb _cb) override { if (!mP4) { _cb(A5::Result::NOT_INITIALIZED, false); return Void(); } mP4->getBtHfpEnabled([&](A4::Result r, bool e) { _cb(ec<A5::Result>(r), e); }); return Void(); }
    Return<A5::Result> setBtHfpEnabled(bool enabled) override { return mP4 ? convRet(mP4->setBtHfpEnabled(enabled)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> setBtHfpSampleRate(uint32_t sampleRateHz) override { return mP4 ? convRet(mP4->setBtHfpSampleRate(sampleRateHz)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> setBtHfpVolume(float volume) override { return mP4 ? convRet(mP4->setBtHfpVolume(volume)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getTtyMode(getTtyMode_cb _cb) override { if (!mP4) { _cb(A5::Result::NOT_INITIALIZED, A5::IPrimaryDevice::TtyMode::OFF); return Void(); } mP4->getTtyMode([&](A4::Result r, A4::IPrimaryDevice::TtyMode m) { _cb(ec<A5::Result>(r), ec<A5::IPrimaryDevice::TtyMode>(m)); }); return Void(); }
    Return<A5::Result> setTtyMode(A5::IPrimaryDevice::TtyMode mode) override { return mP4 ? convRet(mP4->setTtyMode(ec<A4::IPrimaryDevice::TtyMode>(mode))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<void> getHacEnabled(getHacEnabled_cb _cb) override { if (!mP4) { _cb(A5::Result::NOT_INITIALIZED, false); return Void(); } mP4->getHacEnabled([&](A4::Result r, bool e) { _cb(ec<A5::Result>(r), e); }); return Void(); }
    Return<A5::Result> setHacEnabled(bool enabled) override { return mP4 ? convRet(mP4->setHacEnabled(enabled)) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
    Return<A5::Result> updateRotation(A5::IPrimaryDevice::Rotation rotation) override { return mP4 ? convRet(mP4->updateRotation(ec<A4::IPrimaryDevice::Rotation>(rotation))) : Return<A5::Result>(A5::Result::NOT_INITIALIZED); }
private:
    sp<A4::IPrimaryDevice> mP4;
};

// ================================================================================================
// Effects: 5.0 IEffect wrapper + 4.0 buffer provider callback adapter
// ================================================================================================
class BridgeEffectBufferCallback4 : public E4::IEffectBufferProviderCallback {
public:
    explicit BridgeEffectBufferCallback4(const sp<E5::IEffectBufferProviderCallback>& c5) : m5(c5) {}
    Return<void> getBuffer(getBuffer_cb _cb) override {
        if (!m5) { _cb(E4::AudioBuffer{}); return Void(); }
        m5->getBuffer([&](const E5::AudioBuffer& b) { _cb(to4(b)); });
        return Void();
    }
    Return<void> putBuffer(const E4::AudioBuffer& buffer) override {
        if (m5) m5->putBuffer(to5(buffer));
        return Void();
    }
private:
    sp<E5::IEffectBufferProviderCallback> m5;
};

class BridgeEffect5 : public E5::IEffect {
public:
    explicit BridgeEffect5(const sp<E4::IEffect>& e4) : m4(e4) {}
    Return<E5::Result> init() override { return m4 ? convRet(m4->init()) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> setConfig(const E5::EffectConfig& config, const sp<E5::IEffectBufferProviderCallback>& inputBufferProvider, const sp<E5::IEffectBufferProviderCallback>& outputBufferProvider) override {
        if (!m4) return E5::Result::NOT_INITIALIZED;
        sp<E4::IEffectBufferProviderCallback> in4 = inputBufferProvider != nullptr ? new BridgeEffectBufferCallback4(inputBufferProvider) : nullptr;
        sp<E4::IEffectBufferProviderCallback> out4 = outputBufferProvider != nullptr ? new BridgeEffectBufferCallback4(outputBufferProvider) : nullptr;
        return convRet(m4->setConfig(to4(config), in4, out4));
    }
    Return<E5::Result> reset() override { return m4 ? convRet(m4->reset()) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> enable() override { return m4 ? convRet(m4->enable()) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> disable() override { return m4 ? convRet(m4->disable()) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> setDevice(hidl_bitfield<C5::AudioDevice> device) override { return m4 ? convRet(m4->setDevice(device)) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<void> setAndGetVolume(const hidl_vec<uint32_t>& volumes, setAndGetVolume_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, hidl_vec<uint32_t>()); return Void(); }
        m4->setAndGetVolume(volumes, [&](E4::Result r, const hidl_vec<uint32_t>& v) { _cb(ec<E5::Result>(r), v); });
        return Void();
    }
    Return<E5::Result> volumeChangeNotification(const hidl_vec<uint32_t>& volumes) override { return m4 ? convRet(m4->volumeChangeNotification(volumes)) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> setAudioMode(C5::AudioMode mode) override { return m4 ? convRet(m4->setAudioMode(ec<C4::AudioMode>(mode))) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> setConfigReverse(const E5::EffectConfig& config, const sp<E5::IEffectBufferProviderCallback>& inputBufferProvider, const sp<E5::IEffectBufferProviderCallback>& outputBufferProvider) override {
        if (!m4) return E5::Result::NOT_INITIALIZED;
        sp<E4::IEffectBufferProviderCallback> in4 = inputBufferProvider != nullptr ? new BridgeEffectBufferCallback4(inputBufferProvider) : nullptr;
        sp<E4::IEffectBufferProviderCallback> out4 = outputBufferProvider != nullptr ? new BridgeEffectBufferCallback4(outputBufferProvider) : nullptr;
        return convRet(m4->setConfigReverse(to4(config), in4, out4));
    }
    Return<E5::Result> setInputDevice(hidl_bitfield<C5::AudioDevice> device) override { return m4 ? convRet(m4->setInputDevice(device)) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<void> getConfig(getConfig_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, E5::EffectConfig{}); return Void(); }
        m4->getConfig([&](E4::Result r, const E4::EffectConfig& c) { _cb(ec<E5::Result>(r), to5(c)); });
        return Void();
    }
    Return<void> getConfigReverse(getConfigReverse_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, E5::EffectConfig{}); return Void(); }
        m4->getConfigReverse([&](E4::Result r, const E4::EffectConfig& c) { _cb(ec<E5::Result>(r), to5(c)); });
        return Void();
    }
    Return<void> getSupportedAuxChannelsConfigs(uint32_t maxConfigs, getSupportedAuxChannelsConfigs_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, hidl_vec<E5::EffectAuxChannelsConfig>()); return Void(); }
        m4->getSupportedAuxChannelsConfigs(maxConfigs, [&](E4::Result r, const hidl_vec<E4::EffectAuxChannelsConfig>& v) {
            hidl_vec<E5::EffectAuxChannelsConfig> out; out.resize(v.size());
            for (size_t i = 0; i < v.size(); ++i) out[i] = to5(v[i]);
            _cb(ec<E5::Result>(r), out);
        });
        return Void();
    }
    Return<void> getAuxChannelsConfig(getAuxChannelsConfig_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, E5::EffectAuxChannelsConfig{}); return Void(); }
        m4->getAuxChannelsConfig([&](E4::Result r, const E4::EffectAuxChannelsConfig& c) { _cb(ec<E5::Result>(r), to5(c)); });
        return Void();
    }
    Return<E5::Result> setAuxChannelsConfig(const E5::EffectAuxChannelsConfig& config) override { return m4 ? convRet(m4->setAuxChannelsConfig(to4(config))) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> setAudioSource(C5::AudioSource source) override { return m4 ? convRet(m4->setAudioSource(ec<C4::AudioSource>(source))) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> offload(const E5::EffectOffloadParameter& param) override {
        if (!m4) return E5::Result::NOT_INITIALIZED;
        E4::EffectOffloadParameter p; p.isOffload = param.isOffload; p.ioHandle = param.ioHandle;
        return convRet(m4->offload(p));
    }
    Return<void> getDescriptor(getDescriptor_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, E5::EffectDescriptor{}); return Void(); }
        m4->getDescriptor([&](E4::Result r, const E4::EffectDescriptor& d) { _cb(ec<E5::Result>(r), to5(d)); });
        return Void();
    }
    Return<void> prepareForProcessing(prepareForProcessing_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, MQDescriptorSync<E5::Result>()); return Void(); }
        m4->prepareForProcessing([&](E4::Result r, const MQDescriptorSync<E4::Result>& q) { _cb(ec<E5::Result>(r), cloneDesc<E5::Result>(q)); });
        return Void();
    }
    Return<E5::Result> setProcessBuffers(const E5::AudioBuffer& inBuffer, const E5::AudioBuffer& outBuffer) override { return m4 ? convRet(m4->setProcessBuffers(to4(inBuffer), to4(outBuffer))) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<void> command(uint32_t commandId, const hidl_vec<uint8_t>& data, uint32_t resultMaxSize, command_cb _cb) override {
        if (!m4) { _cb(-1, hidl_vec<uint8_t>()); return Void(); }
        m4->command(commandId, data, resultMaxSize, [&](int32_t status, const hidl_vec<uint8_t>& result) { _cb(status, result); });
        return Void();
    }
    Return<E5::Result> setParameter(const hidl_vec<uint8_t>& parameter, const hidl_vec<uint8_t>& value) override { return m4 ? convRet(m4->setParameter(parameter, value)) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<void> getParameter(const hidl_vec<uint8_t>& parameter, uint32_t valueMaxSize, getParameter_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, hidl_vec<uint8_t>()); return Void(); }
        m4->getParameter(parameter, valueMaxSize, [&](E4::Result r, const hidl_vec<uint8_t>& v) { _cb(ec<E5::Result>(r), v); });
        return Void();
    }
    Return<void> getSupportedConfigsForFeature(uint32_t featureId, uint32_t maxConfigs, uint32_t configSize, getSupportedConfigsForFeature_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, 0, hidl_vec<uint8_t>()); return Void(); }
        m4->getSupportedConfigsForFeature(featureId, maxConfigs, configSize, [&](E4::Result r, uint32_t count, const hidl_vec<uint8_t>& data) { _cb(ec<E5::Result>(r), count, data); });
        return Void();
    }
    Return<void> getCurrentConfigForFeature(uint32_t featureId, uint32_t configSize, getCurrentConfigForFeature_cb _cb) override {
        if (!m4) { _cb(E5::Result::NOT_INITIALIZED, hidl_vec<uint8_t>()); return Void(); }
        m4->getCurrentConfigForFeature(featureId, configSize, [&](E4::Result r, const hidl_vec<uint8_t>& data) { _cb(ec<E5::Result>(r), data); });
        return Void();
    }
    Return<E5::Result> setCurrentConfigForFeature(uint32_t featureId, const hidl_vec<uint8_t>& configData) override { return m4 ? convRet(m4->setCurrentConfigForFeature(featureId, configData)) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
    Return<E5::Result> close() override { return m4 ? convRet(m4->close()) : Return<E5::Result>(E5::Result::NOT_INITIALIZED); }
private:
    sp<E4::IEffect> m4;
};

// ================================================================================================
// 5.0 IEffectsFactory wrapper
// ================================================================================================
class BridgeEffectsFactory5 : public E5::IEffectsFactory {
public:
    Return<void> getAllDescriptors(getAllDescriptors_cb _cb) override {
        sp<E4::IEffectsFactory> e4 = getEff4(true);
        if (e4 == nullptr) { _cb(E5::Result::NOT_INITIALIZED, hidl_vec<E5::EffectDescriptor>()); return Void(); }
        e4->getAllDescriptors([&](E4::Result r, const hidl_vec<E4::EffectDescriptor>& v) {
            hidl_vec<E5::EffectDescriptor> out; out.resize(v.size());
            for (size_t i = 0; i < v.size(); ++i) out[i] = to5(v[i]);
            _cb(ec<E5::Result>(r), out);
        });
        return Void();
    }
    Return<void> getDescriptor(const C5::Uuid& uid, getDescriptor_cb _cb) override {
        sp<E4::IEffectsFactory> e4 = getEff4(true);
        if (e4 == nullptr) { _cb(E5::Result::NOT_INITIALIZED, E5::EffectDescriptor{}); return Void(); }
        e4->getDescriptor(to4(uid), [&](E4::Result r, const E4::EffectDescriptor& d) { _cb(ec<E5::Result>(r), to5(d)); });
        return Void();
    }
    Return<void> createEffect(const C5::Uuid& uid, int32_t session, int32_t ioHandle, createEffect_cb _cb) override {
        sp<E4::IEffectsFactory> e4 = getEff4(true);
        if (e4 == nullptr) { _cb(E5::Result::NOT_INITIALIZED, nullptr, 0); return Void(); }
        e4->createEffect(to4(uid), session, ioHandle, [&](E4::Result r, const sp<E4::IEffect>& effect, uint64_t effectId) {
            sp<E5::IEffect> out;
            if (r == E4::Result::OK && effect != nullptr) out = new BridgeEffect5(effect);
            _cb(ec<E5::Result>(r), out, effectId);
        });
        return Void();
    }
};

// ================================================================================================
// 5.0 IDevicesFactory wrapper
// ================================================================================================
static sp<A5::IDevice> wrapDevice4(const sp<A4::IDevice>& dev, const std::string& name) {
    if (dev == nullptr) return nullptr;
    if (name == "primary") {
        sp<A4::IPrimaryDevice> p4 = A4::IPrimaryDevice::castFrom(dev);
        if (p4 != nullptr) return new BridgePrimaryDevice5(p4);
    }
    return new BridgeDevice5(dev);
}

class BridgeDevicesFactory5 : public A5::IDevicesFactory {
public:
    Return<void> openDevice(const hidl_string& device, openDevice_cb _cb) override {
        sp<A4::IDevicesFactory> d4 = getDev4(true);
        if (d4 == nullptr) { _cb(A5::Result::NOT_INITIALIZED, nullptr); return Void(); }
        std::string name(device.c_str());
        d4->openDevice(device, [&](A4::Result r, const sp<A4::IDevice>& dev) {
            sp<A5::IDevice> w;
            if (r == A4::Result::OK) w = wrapDevice4(dev, name);
            _cb(ec<A5::Result>(r), w);
        });
        return Void();
    }
    Return<void> openPrimaryDevice(openPrimaryDevice_cb _cb) override {
        sp<A4::IDevicesFactory> d4 = getDev4(true);
        if (d4 == nullptr) { _cb(A5::Result::NOT_INITIALIZED, nullptr); return Void(); }
        d4->openPrimaryDevice([&](A4::Result r, const sp<A4::IPrimaryDevice>& p4) {
            sp<A5::IPrimaryDevice> w;
            if (r == A4::Result::OK && p4 != nullptr) w = new BridgePrimaryDevice5(p4);
            _cb(ec<A5::Result>(r), w);
        });
        return Void();
    }
};


// --check-transport: directly ask hwservicemanager (IServiceManager@1.1::getTransport)
// what transport it resolves for the 4.0 and 5.0 audio services.  HWBINDER == 1.
static int runCheckTransport() {
    sp<::android::hidl::manager::V1_1::IServiceManager> sm = ::android::hardware::defaultServiceManager1_1();
    if (sm == nullptr) { std::printf("CHECK: defaultServiceManager1_1() == null\n"); return 2; }
    const char* names[] = {
        "android.hardware.audio@4.0::IDevicesFactory",
        "android.hardware.audio.effect@4.0::IEffectsFactory",
        "android.hardware.audio@5.0::IDevicesFactory",
        "android.hardware.audio.effect@5.0::IEffectsFactory",
    };
    int rc = 0;
    for (const char* n : names) {
        auto tr = sm->getTransport(n, "default");
        int v = tr.isOk() ? (int)tr.withDefault(::android::hidl::manager::V1_0::IServiceManager::Transport::EMPTY) : -1;
        std::printf("CHECK: getTransport(%s/default) = %d (%s) ok=%d\n", n, v,
                    v == 1 ? "HWBINDER" : (v == 0 ? "EMPTY" : (v == 2 ? "PASSTHROUGH" : "ERROR")), (int)tr.isOk());
        if (v != 1) rc = 1;
    }
    return rc;
}

// ================================================================================================
// Probe mode (non-destructive, used on v5 before flashing): no 5.0 registration, only 4.0 access
// and in-process 5.0 wrapper calls.
// ================================================================================================
static int runProbe(bool doOpen) {
    std::printf("PROBE: connecting to vendor 4.0 services...\n");
    sp<A4::IDevicesFactory> d4 = getDev4(true);
    sp<E4::IEffectsFactory> e4 = getEff4(true);
    std::printf("PROBE: dev4=%s eff4=%s\n", d4 != nullptr ? "OK" : "NULL", e4 != nullptr ? "OK" : "NULL");
    if (d4 == nullptr) return 2;

    sp<BridgeDevicesFactory5> f5 = new BridgeDevicesFactory5();
    A5::Result openRc = A5::Result::NOT_INITIALIZED;
    A5::Result initRc = A5::Result::NOT_INITIALIZED;
    bool patches = false;
    bool opened = false;
    f5->openDevice("primary", [&](A5::Result r, const sp<A5::IDevice>& dev) {
        openRc = r;
        if (r == A5::Result::OK && dev != nullptr) {
            initRc = dev->initCheck().withDefault(A5::Result::NOT_INITIALIZED);
            patches = dev->supportsAudioPatches().withDefault(false);
            std::printf("PROBE: 5.0 wrapper openDevice(primary)=OK initCheck=%d supportsAudioPatches=%d\n",
                        (int)initRc, (int)patches);
            if (doOpen) {
                C5::DeviceAddress addr{}; addr.device = C5::AudioDevice::OUT_SPEAKER;
                C5::AudioConfig cfg{};
                cfg.sampleRateHz = 48000;
                cfg.channelMask = static_cast<hidl_bitfield<C5::AudioChannelMask>>(C5::AudioChannelMask::OUT_STEREO);
                cfg.format = C5::AudioFormat::PCM_16_BIT;
                cfg.frameCount = 0;
                C5::SourceMetadata meta{};
                const auto flags = static_cast<hidl_bitfield<C5::AudioOutputFlag>>(C5::AudioOutputFlag::PRIMARY) |
                                   static_cast<hidl_bitfield<C5::AudioOutputFlag>>(C5::AudioOutputFlag::FAST);
                int32_t ioHandle = 1;
                dev->openOutputStream(ioHandle, addr, cfg, flags, meta, [&](A5::Result r2, const sp<A5::IStreamOut>& out, const C5::AudioConfig& suggested) {
                    std::printf("PROBE: 5.0 wrapper openOutputStream retval=%d stream=%s rate=%u fmt=%d\n",
                                (int)r2, out != nullptr ? "non-null" : "null", suggested.sampleRateHz, (int)suggested.format);
                    if (r2 == A5::Result::OK && out != nullptr) {
                        opened = true;
                        auto cr = out->close();
                        std::printf("PROBE: 5.0 wrapper stream close retval=%d\n", cr.withDefault(A5::Result::NOT_INITIALIZED));
                    }
                });
            }
        } else {
            std::printf("PROBE: 5.0 wrapper openDevice(primary) FAILED retval=%d\n", (int)r);
        }
    });
    std::printf("PROBE: result openDevice=%d initCheck=%d patches=%d opened=%d\n", (int)openRc, (int)initRc, (int)patches, (int)opened);

    if (e4 != nullptr) {
        sp<BridgeEffectsFactory5> e5f = new BridgeEffectsFactory5();
        int n = -1; bool ok = false;
        e5f->getAllDescriptors([&](E5::Result r, const hidl_vec<E5::EffectDescriptor>& v) {
            ok = (r == E5::Result::OK); n = (int)v.size();
        });
        std::printf("PROBE: 5.0 effects wrapper getAllDescriptors ok=%d count=%d\n", (int)ok, n);
    }
    if (openRc != A5::Result::OK || initRc != A5::Result::OK) return 3;
    if (doOpen && !opened) return 4;
    std::printf("PROBE: PASS\n");
    return 0;
}

int main(int argc, char** argv) {
    bool probe = false, doOpen = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--probe") == 0) probe = true;
        else if (std::strcmp(argv[i], "--open") == 0) doOpen = true;
        else if (std::strcmp(argv[i], "--check-transport") == 0) return runCheckTransport();
        else { std::fprintf(stderr, "usage: %s [--probe [--open]] [--check-transport]\n", argv[0]); return 64; }
    }
    if (probe) return runProbe(doOpen);

    ALOGI("starting: registering HIDL 5.0 audio + audio.effect bridge services");
    android::hardware::configureRpcThreadpool(4, false /*callerWillJoin*/);
    android::hardware::ProcessState::self()->startThreadPool();

    sp<BridgeDevicesFactory5> fDev = new BridgeDevicesFactory5();
    android::status_t st = fDev->registerAsService("default");
    if (st != android::OK) {
        ALOGE("register android.hardware.audio@5.0::IDevicesFactory/default failed: %d (VINTF manifest?)", (int)st);
        return 1;
    }
    ALOGI("registered android.hardware.audio@5.0::IDevicesFactory/default");
    sp<BridgeEffectsFactory5> fEff = new BridgeEffectsFactory5();
    st = fEff->registerAsService("default");
    if (st != android::OK) {
        ALOGE("register android.hardware.audio.effect@5.0::IEffectsFactory/default failed: %d (VINTF manifest?)", (int)st);
        return 2;
    }
    ALOGI("registered android.hardware.audio.effect@5.0::IEffectsFactory/default");

    // Best-effort warm-up; wrappers also lazily wait for 4.0 if needed.
    (void)getDev4(false);
    (void)getEff4(false);
    ALOGI("bridge ready (uid=%u)", (unsigned)getuid());

    for (;;) {
        if (g_dead.load()) {
            ALOGW("vendor 4.0 service death observed; exiting so init restarts the bridge");
            return 0;
        }
        usleep(200000);
    }
}
