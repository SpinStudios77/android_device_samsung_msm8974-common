/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.power-service.msm8974"

#include "CpuBoost.h"

#include <android-base/logging.h>
#include <fcntl.h>
#include <unistd.h>

#include <string>

namespace aidl::android::hardware::power::impl::msm8974 {

/** Parameter of the interactive governor: "kHz ms" */
static constexpr char kNode[] = "/sys/module/cpufreq_interactive/parameters/frame_boost";

/**
 * Writes a request into the kernel's parameter, which stays open.
 *
 * @param text "kHz ms"
 */
static void writeNode(const std::string& text) {
    static const int fd = [] {
        const int node = open(kNode, O_WRONLY | O_CLOEXEC);
        if (node < 0) PLOG(ERROR) << "No boosts, can't open " << kNode;
        return node;
    }();

    if (fd >= 0 && pwrite(fd, text.c_str(), text.size(), 0) < 0) {
        PLOG(ERROR) << "Can't write " << text;
    }
}

void boostCpu(int khz, std::chrono::milliseconds time) {
    writeNode(std::to_string(khz) + " " + std::to_string(time.count()));
}

void endCpuBoost() {
    writeNode("0 0");
}

}  // namespace aidl::android::hardware::power::impl::msm8974