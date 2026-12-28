/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <chrono>

namespace aidl::android::hardware::power::impl::msm8974 {

/** Speeds in kHz that the kernel is asked for. Its own limits (user, heat) still count. */
constexpr int kFastKhz = 1958400;
constexpr int kFullKhz = 2265600;

/**
 * Raises the speed of all processor cores at once for a short time. A stronger or longer request that is
 * running isn't weakened.
 *
 * @param khz lowest speed
 * @param time how long, up to 3 s
 */
void boostCpu(int khz, std::chrono::milliseconds time);

/** Ends a running request before its time. */
void endCpuBoost();

}  // namespace aidl::android::hardware::power::impl::msm8974