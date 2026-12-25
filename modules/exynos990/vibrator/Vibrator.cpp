/*
 * Copyright (C) 2021-2026 The LineageOS Project
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * See Vibrator.h. The timed_output nodes, the callback threads and the strength handling follow
 * the LineageOS Samsung vibrator HAL; the wavetable, queue and configuration code is HyOS990's.
 */
#include "Vibrator.h"

#include <android-base/file.h>
#include <android-base/logging.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <thread>
#include <unistd.h>

namespace aidl {
namespace android {
namespace hardware {
namespace vibrator {

namespace {

// Local trim: the vendor libbase of an Android 17 vendor exports a templated Trim only.
std::string trim(const std::string& text) {
    size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

constexpr char kNode[] = "/sys/class/timed_output/vibrator/";
constexpr int kIntensityMax = 10000;   // driver intensity scale
constexpr int kIntensityMin = 1000;
constexpr int kIndexVibe = 0;          // continuous vibration
constexpr int kIndexQueue = 0xFFFE;    // CS40L2X_INDEX_PBQ: play cp_trigger_queue
constexpr int kSamplesPerMs = 48;      // cp_trigger_duration unit (firmware sample rate)
constexpr int kQueueDepthMax = 256;    // CS40L2X_PBQ_DEPTH_MAX (waves and delays)
constexpr int kQueueDelayMax = 10000;  // CS40L2X_PBQ_DELAY_MAX
constexpr int kComposeSizeMax = 64;

bool writeNode(const std::string& name, const std::string& value) {
    std::ofstream node(kNode + name);
    if (!node) {
        PLOG(ERROR) << "open " << name;
        return false;
    }
    node << value << std::endl;
    if (!node) {
        PLOG(ERROR) << "write " << name << " = " << value;
        return false;
    }
    return true;
}

bool writeNode(const std::string& name, int value) {
    return writeNode(name, std::to_string(value));
}

int readNode(const std::string& name, int fallback) {
    std::string text;
    if (!::android::base::ReadFileToString(kNode + name, &text)) return fallback;
    text = trim(text);
    // "intensity: 10000" style nodes carry a label.
    size_t colon = text.rfind(':');
    if (colon != std::string::npos) text = trim(text.substr(colon + 1));
    char* end = nullptr;
    long value = strtol(text.c_str(), &end, 10);
    return (end && end != text.c_str()) ? static_cast<int>(value) : fallback;
}

const std::map<std::string, CompositePrimitive> kPrimitiveNames{
        {"noop", CompositePrimitive::NOOP},
        {"click", CompositePrimitive::CLICK},
        {"thud", CompositePrimitive::THUD},
        {"spin", CompositePrimitive::SPIN},
        {"quick_rise", CompositePrimitive::QUICK_RISE},
        {"slow_rise", CompositePrimitive::SLOW_RISE},
        {"quick_fall", CompositePrimitive::QUICK_FALL},
        {"light_tick", CompositePrimitive::LIGHT_TICK},
        {"low_tick", CompositePrimitive::LOW_TICK},
};

const std::map<std::string, EffectStrength> kStrengthNames{
        {"light", EffectStrength::LIGHT},
        {"medium", EffectStrength::MEDIUM},
        {"strong", EffectStrength::STRONG},
};

}  // namespace

Vibrator::Vibrator(const std::string& config) {
    mNumWaves = readNode("num_waves", 0);
    loadConfig(config);
    LOG(INFO) << "cs40l2x wavetable: " << mNumWaves << " waves; " << mEffects.size()
              << " effects, " << mPrimitives.size() << " primitives";
}

/*
 * /vendor/etc/hyos_haptics.conf, one entry per line ('#' starts a comment):
 *   effect <id> <wave> [scale]        AOSP Effect value or HyperOS effect id
 *   primitive <name> <wave> [scale]   noop click thud spin quick_rise slow_rise quick_fall
 *                                     light_tick low_tick
 *   strength <light|medium|strong> <percent>
 * wave is a cs40l2x wavetable index (1..num_waves-1), scale a percent (1..100). Waves with no
 * duration in the firmware are dropped.
 */
void Vibrator::loadConfig(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        LOG(ERROR) << "no effect table at " << path;
        return;
    }
    std::string line;
    int number = 0;
    while (std::getline(file, line)) {
        ++number;
        line = line.substr(0, line.find('#'));
        std::istringstream words(line);
        std::string kind, key;
        Wave wave;
        if (!(words >> kind)) continue;
        if (kind == "strength") {
            int percent = 0;
            if (words >> key >> percent && kStrengthNames.count(key) && percent > 0 && percent <= 100)
                mStrength[kStrengthNames.at(key)] = percent;
            else
                LOG(WARNING) << path << ":" << number << ": bad strength";
            continue;
        }
        if (!(words >> key >> wave.index)) {
            LOG(WARNING) << path << ":" << number << ": incomplete entry";
            continue;
        }
        if (!(words >> wave.scale)) wave.scale = 100;
        wave.scale = std::clamp(wave.scale, 1, 100);
        if (kind == "primitive" && kPrimitiveNames.count(key)) {
            CompositePrimitive primitive = kPrimitiveNames.at(key);
            if (primitive == CompositePrimitive::NOOP || resolve(&wave)) mPrimitives[primitive] = wave;
        } else if (kind == "effect") {
            char* end = nullptr;
            long id = strtol(key.c_str(), &end, 10);
            if (end && *end == '\0' && id >= 0 && resolve(&wave)) mEffects[static_cast<int>(id)] = wave;
        } else {
            LOG(WARNING) << path << ":" << number << ": unknown entry " << kind << " " << key;
        }
    }
    writeNode("cp_trigger_index", kIndexVibe);
}

// Duration of a wavetable entry, as the firmware reports it (cp_trigger_duration).
int Vibrator::waveDurationMs(int index) {
    if (index <= 0 || index >= mNumWaves || !writeNode("cp_trigger_index", index)) return 0;
    int samples = readNode("cp_trigger_duration", 0);
    return samples > 0 ? (samples + kSamplesPerMs - 1) / kSamplesPerMs : 0;
}

bool Vibrator::resolve(Wave* wave) {
    wave->ms = waveDurationMs(wave->index);
    if (wave->ms <= 0) LOG(WARNING) << "wave " << wave->index << " has no duration; ignored";
    return wave->ms > 0;
}

void Vibrator::notifyLater(const std::shared_ptr<IVibratorCallback>& callback, int ms) {
    if (callback == nullptr) return;
    std::thread([callback, ms] {
        usleep(static_cast<useconds_t>(ms) * 1000);
        if (!callback->onComplete().isOk()) LOG(ERROR) << "onComplete failed";
    }).detach();
}

// Caller holds mMutex. index: a wave, kIndexVibe (continuous) or kIndexQueue. The IVibratorExt
// amplitude hints scale the intensity.
ndk::ScopedAStatus Vibrator::play(int index, int intensity, int ms) {
    intensity = static_cast<int>(std::lround(intensity * hintScale()));
    writeNode("enable", 0);
    bool ok = writeNode("intensity", std::clamp(intensity, kIntensityMin, kIntensityMax)) &&
              writeNode("cp_trigger_index", index) && writeNode("enable", ms);
    return ok ? ndk::ScopedAStatus::ok()
              : ndk::ScopedAStatus::fromExceptionCode(EX_SERVICE_SPECIFIC);
}

float Vibrator::hintScale() {
    float scale = 1.0f;
    for (const auto& [reason, value] : mAmplitudeHints) scale *= value;
    return scale;
}

void Vibrator::setExtStop(std::function<void()> stop) {
    std::lock_guard<std::mutex> lock(mMutex);
    mExtStop = std::move(stop);
}

void Vibrator::stopExt() {
    std::function<void()> stop;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        stop = mExtStop;
    }
    if (stop) stop();
}

// IVibratorExt.setAmplitudeExt: amplitude 0..1 (above 1 taken as 0..255), negative clears.
void Vibrator::setAmplitudeHint(int reason, float amplitude) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (amplitude < 0.0f || std::isnan(amplitude)) {
        mAmplitudeHints.erase(reason);
        return;
    }
    if (amplitude > 1.0f) amplitude = std::min(amplitude / 255.0f, 1.0f);
    mAmplitudeHints[reason] = amplitude;
}

// IVibratorExt.configStrengthForEffect: strength 0..1, negative clears.
void Vibrator::setEffectStrength(int effect, float strength) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (strength < 0.0f || std::isnan(strength)) {
        mEffectScale.erase(effect);
        return;
    }
    mEffectScale[effect] = std::min(strength, 1.0f);
}

/*
 * Clicks of a dynamic effect by sharpness: crisp ones on the CLICK wave, middle ones on
 * HEAVY_CLICK, soft ones on THUD (hyos_haptics.conf entries 0, 5 and 3), the first one present
 * otherwise.
 */
int Vibrator::extTap(int sharpness, int intensityPercent) {
    static const int kSharp[] = {0, 5, 3}, kMiddle[] = {5, 0, 3}, kSoft[] = {3, 5, 0};
    const int* order = sharpness >= 67 ? kSharp : (sharpness >= 34 ? kMiddle : kSoft);
    std::lock_guard<std::mutex> lock(mMutex);
    for (int i = 0; i < 3; ++i) {
        auto found = mEffects.find(order[i]);
        if (found == mEffects.end()) continue;
        const Wave& wave = found->second;
        int intensity = kIntensityMax * std::clamp(intensityPercent, 0, 100) / 100 * wave.scale / 100;
        return play(wave.index, intensity, wave.ms).isOk() ? wave.ms : 0;
    }
    return 0;
}

bool Vibrator::extContinuous(int ms, int intensityPercent) {
    if (ms <= 0) return false;
    std::lock_guard<std::mutex> lock(mMutex);
    return play(kIndexVibe, kIntensityMax * std::clamp(intensityPercent, 0, 100) / 100, ms).isOk();
}

bool Vibrator::extIntensity(int intensityPercent) {
    std::lock_guard<std::mutex> lock(mMutex);
    int intensity = static_cast<int>(
            std::lround(kIntensityMax * std::clamp(intensityPercent, 0, 100) / 100 * hintScale()));
    return writeNode("intensity", std::clamp(intensity, kIntensityMin, kIntensityMax));
}

void Vibrator::extOff() {
    std::lock_guard<std::mutex> lock(mMutex);
    writeNode("enable", 0);
}

ndk::ScopedAStatus Vibrator::getCapabilities(int32_t* _aidl_return) {
    *_aidl_return = IVibrator::CAP_ON_CALLBACK | IVibrator::CAP_PERFORM_CALLBACK |
                    IVibrator::CAP_AMPLITUDE_CONTROL | IVibrator::CAP_EXTERNAL_CONTROL |
                    IVibrator::CAP_EXTERNAL_AMPLITUDE_CONTROL;
    if (!mPrimitives.empty()) *_aidl_return |= IVibrator::CAP_COMPOSE_EFFECTS;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::off() {
    stopExt();
    std::lock_guard<std::mutex> lock(mMutex);
    return writeNode("enable", 0) ? ndk::ScopedAStatus::ok()
                                  : ndk::ScopedAStatus::fromExceptionCode(EX_SERVICE_SPECIFIC);
}

ndk::ScopedAStatus Vibrator::on(int32_t timeoutMs,
                                const std::shared_ptr<IVibratorCallback>& callback) {
    if (timeoutMs <= 0) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    stopExt();
    ndk::ScopedAStatus status = ndk::ScopedAStatus::ok();
    {
        std::lock_guard<std::mutex> lock(mMutex);
        status = play(kIndexVibe, static_cast<int>(std::lround(mAmplitude * kIntensityMax)), timeoutMs);
    }
    if (status.isOk()) notifyLater(callback, timeoutMs);
    return status;
}

ndk::ScopedAStatus Vibrator::perform(Effect effect, EffectStrength strength,
                                     const std::shared_ptr<IVibratorCallback>& callback,
                                     int32_t* _aidl_return) {
    auto found = mEffects.find(static_cast<int>(effect));
    auto level = mStrength.find(strength);
    if (found == mEffects.end() || level == mStrength.end())
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    const Wave& wave = found->second;
    int intensity = kIntensityMax * level->second / 100 * wave.scale / 100;
    stopExt();
    ndk::ScopedAStatus status = ndk::ScopedAStatus::ok();
    {
        std::lock_guard<std::mutex> lock(mMutex);
        // IVibratorExt.configStrengthForEffect (the WeType typing strength on effect 7).
        auto strength = mEffectScale.find(static_cast<int>(effect));
        if (strength != mEffectScale.end())
            intensity = static_cast<int>(std::lround(intensity * strength->second));
        status = play(wave.index, intensity, wave.ms);
    }
    if (!status.isOk()) return status;
    notifyLater(callback, wave.ms);
    *_aidl_return = wave.ms;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getSupportedEffects(std::vector<Effect>* _aidl_return) {
    _aidl_return->clear();
    for (const auto& [id, wave] : mEffects) _aidl_return->push_back(static_cast<Effect>(id));
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::setAmplitude(float amplitude) {
    if (amplitude <= 0.0f || amplitude > 1.0f)
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    std::lock_guard<std::mutex> lock(mMutex);
    mAmplitude = amplitude;
    return writeNode("intensity",
                     std::clamp(static_cast<int>(std::lround(amplitude * kIntensityMax)),
                                kIntensityMin, kIntensityMax))
                   ? ndk::ScopedAStatus::ok()
                   : ndk::ScopedAStatus::fromExceptionCode(EX_SERVICE_SPECIFIC);
}

ndk::ScopedAStatus Vibrator::setExternalControl(bool enabled) {
    std::lock_guard<std::mutex> lock(mMutex);
    mExternalControl = enabled;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getCompositionDelayMax(int32_t* _aidl_return) {
    *_aidl_return = kQueueDelayMax;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getCompositionSizeMax(int32_t* _aidl_return) {
    *_aidl_return = kComposeSizeMax;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getSupportedPrimitives(std::vector<CompositePrimitive>* _aidl_return) {
    _aidl_return->clear();
    for (const auto& [primitive, wave] : mPrimitives) _aidl_return->push_back(primitive);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getPrimitiveDuration(CompositePrimitive primitive,
                                                  int32_t* _aidl_return) {
    auto found = mPrimitives.find(primitive);
    if (found == mPrimitives.end())
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    *_aidl_return = found->second.ms;
    return ndk::ScopedAStatus::ok();
}

/*
 * The driver playback queue (cp_trigger_queue) takes "wave.scale" entries and plain delays in ms,
 * comma separated, and plays them in order when cp_trigger_index is CS40L2X_INDEX_PBQ.
 */
ndk::ScopedAStatus Vibrator::compose(const std::vector<CompositeEffect>& composite,
                                     const std::shared_ptr<IVibratorCallback>& callback) {
    if (composite.empty() || composite.size() > kComposeSizeMax)
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    stopExt();
    std::string queue;
    int depth = 0, total = 0;
    auto add = [&](const std::string& item) {
        queue += (queue.empty() ? "" : ",") + item;
        ++depth;
    };
    for (const CompositeEffect& entry : composite) {
        if (entry.delayMs < 0 || entry.delayMs > kQueueDelayMax || entry.scale < 0.0f ||
            entry.scale > 1.0f)
            return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        auto found = mPrimitives.find(entry.primitive);
        if (found == mPrimitives.end())
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        if (entry.delayMs > 0) {
            add(std::to_string(entry.delayMs));
            total += entry.delayMs;
        }
        const Wave& wave = found->second;
        if (entry.primitive == CompositePrimitive::NOOP) continue;
        int scale = static_cast<int>(std::lround(entry.scale * wave.scale));
        if (scale <= 0) {
            // Silent entry: keep its time as a delay.
            add(std::to_string(wave.ms));
        } else {
            add(std::to_string(wave.index) + "." + std::to_string(std::min(scale, 100)));
        }
        total += wave.ms;
    }
    if (depth > kQueueDepthMax) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    if (total <= 0) {
        notifyLater(callback, 0);
        return ndk::ScopedAStatus::ok();
    }
    {
        std::lock_guard<std::mutex> lock(mMutex);
        writeNode("enable", 0);
        bool ok = writeNode("cp_trigger_queue", queue) &&
                  writeNode("intensity", std::clamp(static_cast<int>(std::lround(kIntensityMax * hintScale())),
                                                    kIntensityMin, kIntensityMax)) &&
                  writeNode("cp_trigger_index", kIndexQueue) && writeNode("enable", total);
        if (!ok) return ndk::ScopedAStatus::fromExceptionCode(EX_SERVICE_SPECIFIC);
    }
    notifyLater(callback, total);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getSupportedAlwaysOnEffects(std::vector<Effect>* _aidl_return) {
    _aidl_return->clear();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::alwaysOnEnable(int32_t, Effect, EffectStrength) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::alwaysOnDisable(int32_t) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::getResonantFrequency(float*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::getQFactor(float*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::getFrequencyResolution(float*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::getFrequencyMinimum(float*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::getBandwidthAmplitudeMap(std::vector<float>*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::getPwlePrimitiveDurationMax(int32_t*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::getPwleCompositionSizeMax(int32_t*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::getSupportedBraking(std::vector<Braking>*) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Vibrator::composePwle(const std::vector<PrimitivePwle>&,
                                         const std::shared_ptr<IVibratorCallback>&) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

}  // namespace vibrator
}  // namespace hardware
}  // namespace android
}  // namespace aidl
