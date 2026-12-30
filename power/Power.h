/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/power/BnPower.h>

namespace aidl::android::hardware::power::impl::msm8974 {

/** What Android asks the hardware for to be fast or to save power. Of that, this chip's service does the start of apps, late frames and the battery saver. */
class Power : public BnPower {
  public:
    /** Fast processor while an app starts, slower chip with the battery saver. @param type mode  @param enabled begin or end */
    ndk::ScopedAStatus setMode(Mode type, bool enabled) override;
    /** @param type mode  @param supported receives true for the start of apps and the battery saver */
    ndk::ScopedAStatus isModeSupported(Mode type, bool* supported) override;
    /** Touching alone doesn't make the processor faster, to save power. */
    ndk::ScopedAStatus setBoost(Boost type, int32_t durationMs) override;
    /** @param type boost  @param supported receives false */
    ndk::ScopedAStatus isBoostSupported(Boost type, bool* supported) override;
    /** @param threadIds threads that draw together  @param durationNanos their time for a frame  @param session receives the session */
    ndk::ScopedAStatus createHintSession(int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds, int64_t durationNanos, std::shared_ptr<IPowerHintSession>* session) override;
    /** The same with the kind of session. @param tag kind; SurfaceFlinger gets none  @param config receives the session's id */
    ndk::ScopedAStatus createHintSessionWithConfig(int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds, int64_t durationNanos, SessionTag tag, SessionConfig* config, std::shared_ptr<IPowerHintSession>* session) override;
    /** Frames in time are reported in groups; late ones always come at once. @param nanos receives the time between two reports */
    ndk::ScopedAStatus getHintSessionPreferredRate(int64_t* nanos) override;
    ndk::ScopedAStatus getSessionChannel(int32_t tgid, int32_t uid, ChannelConfig* config) override;
    ndk::ScopedAStatus closeSessionChannel(int32_t tgid, int32_t uid) override;
    /** @param info receives what of all this is supported */
    ndk::ScopedAStatus getSupportInfo(SupportInfo* info) override;
    ndk::ScopedAStatus getCpuHeadroom(const CpuHeadroomParams& params, CpuHeadroomResult* result) override;
    ndk::ScopedAStatus getGpuHeadroom(const GpuHeadroomParams& params, GpuHeadroomResult* result) override;
    ndk::ScopedAStatus sendCompositionData(const std::vector<CompositionData>& data) override;
    ndk::ScopedAStatus sendCompositionUpdate(const CompositionUpdate& update) override;
};

}  // namespace aidl::android::hardware::power::impl::msm8974