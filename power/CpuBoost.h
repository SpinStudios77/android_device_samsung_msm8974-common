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
/** Only for the fast steps of the performance slider. */
constexpr int kOverclockedKhz = 2496000;

/** The kernel takes no longer request. */
constexpr std::chrono::milliseconds kLongestBoost{3000};

/**
 * Raises the speed of all processor cores at once for a short time. A stronger or longer request that is
 * running isn't weakened. The step of the performance slider can make it stronger, see adaptBoost().
 *
 * @param khz lowest speed
 * @param time how long, up to 3 s
 */
void boostCpu(int khz, std::chrono::milliseconds time);

/** Ends a running request before its time. */
void endCpuBoost();

/**
 * Switches all processor cores on at once and keeps them on. By itself the kernel does that one by
 * one, after the load was high for a while: too late for an app that opens.
 *
 * @param time how long, up to 5 s; a later request replaces it
 */
void keepCoresOn(std::chrono::milliseconds time);

}  // namespace aidl::android::hardware::power::impl::msm8974