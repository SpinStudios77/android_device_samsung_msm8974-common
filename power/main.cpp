/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.power-service.msm8974"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include "PerformanceStep.h"
#include "Power.h"

using aidl::android::hardware::power::impl::msm8974::followPerformanceStep;
using aidl::android::hardware::power::impl::msm8974::Power;

/** Starts the service. @return never, unless it can't be registered */
int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    const auto power = ndk::SharedRefBase::make<Power>();
    const std::string instance = std::string(Power::descriptor) + "/default";
    CHECK_EQ(AServiceManager_addService(power->asBinder().get(), instance.c_str()), STATUS_OK);
    followPerformanceStep();

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}