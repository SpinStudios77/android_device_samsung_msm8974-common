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

#include "PerformanceStep.h"

namespace aidl::android::hardware::power::impl::msm8974 {

/** Parameter of the interactive governor: "kHz ms" */
static constexpr char kSpeedNode[] = "/sys/module/cpufreq_interactive/parameters/frame_boost";
/** Parameter of the driver that switches cores on and off: ms */
static constexpr char kCoresNode[] = "/sys/module/blu_plug/parameters/boost_ms";

/**
 * Opens a parameter of the kernel.
 *
 * @param path its file
 * @return file descriptor, or -1; then this kind of request does nothing
 */
static int openNode(const char* path) {
    const int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) PLOG(ERROR) << "No boosts, can't open " << path;
    return fd;
}

/**
 * Writes a request into an open parameter.
 *
 * @param fd file descriptor, or -1
 * @param text the request
 */
static void writeNode(int fd, const std::string& text) {
    if (fd >= 0 && pwrite(fd, text.c_str(), text.size(), 0) < 0) {
        PLOG(ERROR) << "Can't write " << text;
    }
}

/** @return the governor's parameter, which stays open */
static int speedNode() {
    static const int fd = openNode(kSpeedNode);
    return fd;
}

void boostCpu(int khz, std::chrono::milliseconds time) {
    adaptBoost(khz, time);
    writeNode(speedNode(), std::to_string(khz) + " " + std::to_string(time.count()));
}

void endCpuBoost() {
    writeNode(speedNode(), "0 0");
}

void keepCoresOn(std::chrono::milliseconds time) {
    static const int fd = openNode(kCoresNode);
    writeNode(fd, std::to_string(time.count()));
}

}  // namespace aidl::android::hardware::power::impl::msm8974