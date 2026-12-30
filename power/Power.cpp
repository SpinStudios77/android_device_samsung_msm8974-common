/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.power-service.msm8974"

#include "Power.h"

#include <android-base/file.h>
#include <android-base/logging.h>

#include "CpuBoost.h"
#include "HintSession.h"
#include "PerformanceStep.h"

using namespace std::chrono_literals;

namespace aidl::android::hardware::power::impl::msm8974 {

#ifdef TAP_TO_WAKE_NODE
constexpr bool kTapToWake = true;
#else
constexpr bool kTapToWake = false;
#define TAP_TO_WAKE_NODE ""
#endif

/** @param value of an enum  @return its bit in SupportInfo */
template <class E>
static constexpr int64_t bit(E value) {
    return int64_t{1} << static_cast<int64_t>(value);
}

/** @return the answer for what this chip can't do */
static ndk::ScopedAStatus unsupported() {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus Power::setMode(Mode type, bool enabled) {
    if (type == Mode::LAUNCH) {
        if (enabled) {
            // Android says when the app has drawn. Some never do, so there is an end.
            keepCoresOn(2500ms);
            boostCpu(kFullKhz, 2000ms);
        } else {
            endCpuBoost();
            boostCpu(kFastKhz, 150ms);  // the first frames after the start
            keepCoresOn(500ms);
        }
    } else if (type == Mode::LOW_POWER) {
        setBatterySaver(enabled);
    } else if (type == Mode::DOUBLE_TAP_TO_WAKE && kTapToWake) {
        if (!::android::base::WriteStringToFile(enabled ? "1" : "0", TAP_TO_WAKE_NODE)) {
            PLOG(ERROR) << "can't switch double tap to wake " << (enabled ? "on" : "off");
        }
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::isModeSupported(Mode type, bool* supported) {
    *supported = type == Mode::LAUNCH || type == Mode::LOW_POWER ||
                 (type == Mode::DOUBLE_TAP_TO_WAKE && kTapToWake);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::setBoost(Boost /*type*/, int32_t /*durationMs*/) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::isBoostSupported(Boost /*type*/, bool* supported) {
    *supported = false;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::createHintSession(int32_t /*tgid*/, int32_t /*uid*/,
                                            const std::vector<int32_t>& threadIds,
                                            int64_t durationNanos,
                                            std::shared_ptr<IPowerHintSession>* session) {
    if (threadIds.empty()) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    *session = ndk::SharedRefBase::make<HintSession>(durationNanos);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::createHintSessionWithConfig(
        int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds, int64_t durationNanos,
        SessionTag tag, SessionConfig* config, std::shared_ptr<IPowerHintSession>* session) {
    // It would report every frame of every app once more.
    if (tag == SessionTag::SURFACEFLINGER) return unsupported();

    auto status = createHintSession(tgid, uid, threadIds, durationNanos, session);
    if (status.isOk()) status = (*session)->getSessionConfig(config);
    return status;
}

ndk::ScopedAStatus Power::getHintSessionPreferredRate(int64_t* nanos) {
    *nanos = std::chrono::nanoseconds(100ms).count();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::getSessionChannel(int32_t, int32_t, ChannelConfig*) {
    return unsupported();
}

ndk::ScopedAStatus Power::closeSessionChannel(int32_t, int32_t) {
    return unsupported();
}

ndk::ScopedAStatus Power::getSupportInfo(SupportInfo* info) {
    *info = SupportInfo{};
    info->usesSessions = true;
    info->modes = bit(Mode::LAUNCH) | bit(Mode::LOW_POWER);
    if (kTapToWake) info->modes |= bit(Mode::DOUBLE_TAP_TO_WAKE);
    info->sessionHints = bit(SessionHint::CPU_LOAD_UP) | bit(SessionHint::CPU_LOAD_RESET) |
                         bit(SessionHint::CPU_LOAD_SPIKE);
    info->sessionTags = bit(SessionTag::OTHER) | bit(SessionTag::HWUI) | bit(SessionTag::GAME) |
                        bit(SessionTag::APP) | bit(SessionTag::SYSUI);
    info->compositionData.maxBatchSize = 1;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Power::getCpuHeadroom(const CpuHeadroomParams&, CpuHeadroomResult*) {
    return unsupported();
}

ndk::ScopedAStatus Power::getGpuHeadroom(const GpuHeadroomParams&, GpuHeadroomResult*) {
    return unsupported();
}

ndk::ScopedAStatus Power::sendCompositionData(const std::vector<CompositionData>&) {
    return unsupported();
}

ndk::ScopedAStatus Power::sendCompositionUpdate(const CompositionUpdate&) {
    return unsupported();
}

}  // namespace aidl::android::hardware::power::impl::msm8974