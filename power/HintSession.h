/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/power/BnPowerHintSession.h>

#include <atomic>
#include <vector>

namespace aidl::android::hardware::power::impl::msm8974 {

/**
 * Threads of an app that draw together. Android reports how long they needed for a frame and how long they
 * may need; the processor is made faster only when they were late, or when a heavy frame is coming.
 */
class HintSession : public BnPowerHintSession {
  public:
    /** @param targetNanos time the threads have for a frame, 0 if not known yet */
    explicit HintSession(int64_t targetNanos);

    /** @param targetNanos new time for a frame */
    ndk::ScopedAStatus updateTargetWorkDuration(int64_t targetNanos) override;
    /** Makes the next frames faster if the last one was late. @param durations the last frames */
    ndk::ScopedAStatus reportActualWorkDuration(const std::vector<WorkDuration>& durations) override;
    /** The app went to the background: nothing is done until resume(). */
    ndk::ScopedAStatus pause() override;
    ndk::ScopedAStatus resume() override;
    ndk::ScopedAStatus close() override;
    /** Android knows that the next frame will be heavy. @param hint what changes */
    ndk::ScopedAStatus sendHint(SessionHint hint) override;
    /** All cores are made faster, so the threads don't matter. */
    ndk::ScopedAStatus setThreads(const std::vector<int32_t>& threadIds) override;
    ndk::ScopedAStatus setMode(SessionMode mode, bool enabled) override;
    /** @param config receives an id; there is no message queue */
    ndk::ScopedAStatus getSessionConfig(SessionConfig* config) override;

  private:
    std::atomic<int64_t> mTargetNanos;
    std::atomic<bool> mActive = true;
    const int64_t mId;
};

}  // namespace aidl::android::hardware::power::impl::msm8974