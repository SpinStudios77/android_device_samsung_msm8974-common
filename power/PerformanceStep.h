/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <chrono>

namespace aidl::android::hardware::power::impl::msm8974 {

/** The steps of the performance slider in Settings. */
constexpr int kStepSaving = 0;
constexpr int kStepEfficient = 1;
constexpr int kStepBalanced = 2;
constexpr int kStepFast = 3;
constexpr int kStepMaximum = 4;

/**
 * Starts following the slider, on a thread of its own. Android stores the step in the property
 * persist.sys.performance_level. Nothing is changed before the start of the phone is complete,
 * and nothing at all as long as the slider stays in the middle.
 */
void followPerformanceStep();

/**
 * While the battery saver is on, the lowest step is used, whatever the slider says.
 *
 * @param on whether it is on
 */
void setBatterySaver(bool on);

/** @return the step in use, the lowest one with the battery saver */
int performanceStep();

/**
 * Adapts a request for more speed to the step: the two fast steps also use the clocks that are
 * overclocked, and the highest one keeps the speed for longer.
 *
 * @param khz the speed, changed if needed
 * @param time how long, changed if needed
 */
void adaptBoost(int& khz, std::chrono::milliseconds& time);

}  // namespace aidl::android::hardware::power::impl::msm8974
