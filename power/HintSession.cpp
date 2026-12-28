/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.power-service.msm8974"

#include "HintSession.h"

#include "CpuBoost.h"

using namespace std::chrono_literals;

namespace aidl::android::hardware::power::impl::msm8974 {

/** @return a number no other session has */
static int64_t nextId() {
    static std::atomic<int64_t> id = 0;
    return ++id;
}

HintSession::HintSession(int64_t targetNanos) : mTargetNanos(targetNanos), mId(nextId()) {}

ndk::ScopedAStatus HintSession::updateTargetWorkDuration(int64_t targetNanos) {
    if (targetNanos <= 0) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    mTargetNanos = targetNanos;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::reportActualWorkDuration(
        const std::vector<WorkDuration>& durations) {
    const int64_t target = mTargetNanos;
    if (durations.empty() || target <= 0 || !mActive) return ndk::ScopedAStatus::ok();

    // Late frames come in groups, for example at the start of an animation: help the next few.
    const int64_t last = durations.back().durationNanos;
    if (last > target + target / 2) {
        boostCpu(kFullKhz, 100ms);
    } else if (last > target) {
        boostCpu(kFastKhz, 100ms);
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::pause() {
    mActive = false;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::resume() {
    mActive = true;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::close() {
    mActive = false;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::sendHint(SessionHint hint) {
    if (!mActive) return ndk::ScopedAStatus::ok();

    switch (hint) {
        case SessionHint::CPU_LOAD_RESET:  // first frame after a pause: the governor has slowed down
            boostCpu(kFastKhz, 50ms);
            break;
        case SessionHint::CPU_LOAD_UP:
        case SessionHint::CPU_LOAD_SPIKE:
            boostCpu(kFastKhz, 100ms);
            break;
        default:
            break;
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::setThreads(const std::vector<int32_t>& threadIds) {
    if (threadIds.empty()) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::setMode(SessionMode /*mode*/, bool /*enabled*/) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus HintSession::getSessionConfig(SessionConfig* config) {
    config->id = mId;
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::power::impl::msm8974