/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.power-service.msm8974"

#include "PerformanceStep.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "CpuBoost.h"

using ::android::base::ReadFileToString;
using ::android::base::Trim;
using ::android::base::WriteStringToFile;
using namespace std::chrono_literals;

namespace aidl::android::hardware::power::impl::msm8974 {

static constexpr char kStepProperty[] = "persist.sys.performance_level";
/** With the number of the setting: its original value, for this service after a restart of its own. */
static constexpr char kOriginalProperty[] = "vendor.power.original.";
static constexpr int kSteps = 5;

#define GOVERNOR "/sys/devices/system/cpu/cpufreq/interactive/"
#define GPU "/sys/class/kgsl/kgsl-3d0/"

/** A file of the kernel that depends on the step. */
struct Setting {
    /** its path */
    const char* path;
    /** what it gets in each step; in the middle, nothing is written */
    const char* values[kSteps];
    /** the value of the ROM or the user, if this service has replaced it */
    std::optional<std::string> original;
    /** what the file said after this service had written it */
    std::string written;
};

/**
 * What the steps change. Measured on a Galaxy Note 3, against the middle:
 *
 *   step                    0       1       2       3       4
 *   an app opens         +46 %   +16 %      -    same    same
 *   late frames, shade    46 %    29 %    26 %    17 %    17 %
 *   late frames, apps     33 %    10 %     7 %     7 %     5 %
 *   battery sags by      11 mV    2 mV      -    -5 mV  -12 mV   less than in the middle
 *
 * The limits because of heat, and the lower ones while the screen is off, stay in force.
 */
static Setting sSettings[] = {
        // the highest clock while the screen is on
        {"/sys/kernel/msm_limiter/resume_max_freq",
         {"1267200", "1728000", nullptr, "2496000", "2496000"}, {}, {}},
        // how busy the processor has to be at which clock to get the next one
        {GOVERNOR "target_loads",
         {"85 1036800:92", "80 1267200:85 1497600:90", nullptr,
          "72 1497600:78 1958400:88 2265600:94", "60 1497600:65 1958400:75 2265600:85"}, {}, {}},
        // how long it waits before it goes beyond the clock for sudden work
        {GOVERNOR "above_hispeed_delay",
         {"40000 1036800:80000", "30000 1267200:50000 1497600:60000", nullptr,
          "20000 1728000:20000 2265600:40000", "10000 2265600:20000"}, {}, {}},
        // the clock for sudden work, and how busy the processor has to be for it
        {GOVERNOR "hispeed_freq", {"883200", "1190400", nullptr, "1497600", "1958400"}, {}, {}},
        {GOVERNOR "go_hispeed_load", {"90", "88", nullptr, "80", "65"}, {}, {}},
        // how long a clock is kept at least
        {GOVERNOR "min_sample_time", {"40000", "40000", nullptr, "60000", "80000"}, {}, {}},
        // cores that are never switched off
        {"/sys/module/blu_plug/parameters/min_online", {"2", "2", nullptr, "3", "4"}, {}, {}},
        // fastest and slowest level of the graphics chip, 0 is the fastest
        {GPU "max_pwrlevel", {"2", "1", nullptr, "0", "0"}, {}, {}},
        {GPU "min_pwrlevel", {"3", "3", nullptr, "3", "2"}, {}, {}},
};

static std::mutex sLock;           // for all of the following and sSettings
static bool sStarted = false;      // the start of the phone is complete
static bool sBatterySaver = false;
static int sSlider = kStepBalanced;
static std::atomic<int> sStep = kStepBalanced;  // the one in use

/**
 * Reads a file of the kernel in a form that can be written back.
 *
 * @param path the file
 * @return its value, empty if it doesn't exist. Of a list for each core ("0:2496000 1:...") the
 *         value of the first core: a single number is for all of them.
 */
static std::string readSetting(const char* path) {
    std::string text;
    if (!ReadFileToString(path, &text)) return "";
    text = Trim(text);
    if (text.starts_with("0:")) text = text.substr(2, text.find(' ') - 2);
    return text;
}

/**
 * Keeps the original value of a setting until the phone is started again. Without that, this service
 * would take the values of a step for the original ones if it had to start again.
 *
 * @param setting the setting
 */
static void keepOriginal(const Setting& setting) {
    const std::string name = kOriginalProperty + std::to_string(&setting - sSettings);
    const std::string value = setting.original.value_or("");
    if (::android::base::GetProperty(name, "") == value) return;
    if (!::android::base::SetProperty(name, value)) LOG(WARNING) << "Can't keep " << setting.path;
}

/** Takes over the original values that this service has kept before it was started again. */
static void restoreOriginals() {
    for (Setting& setting : sSettings) {
        const std::string value = ::android::base::GetProperty(
                kOriginalProperty + std::to_string(&setting - sSettings), "");
        if (value.empty()) continue;
        setting.original = value;
        setting.written = readSetting(setting.path);
    }
}

/**
 * Brings one file of the kernel to a step.
 *
 * Somebody else may have changed it in the meantime, for example an app for kernel settings. That
 * is then the value to go back to.
 *
 * @param setting the file
 * @param step the step
 */
static void applySetting(Setting& setting, int step) {
    const std::string now = readSetting(setting.path);
    if (now.empty()) return;  // another governor or another kernel

    const bool ours = setting.original && now == setting.written;
    if (step == kStepBalanced) {
        if (ours && !WriteStringToFile(*setting.original, setting.path)) {
            PLOG(ERROR) << "Can't put " << setting.path << " back";
        }
        setting.original.reset();
        keepOriginal(setting);
        return;
    }
    if (!ours) setting.original = now;
    keepOriginal(setting);
    if (!WriteStringToFile(setting.values[step], setting.path)) {
        PLOG(ERROR) << "Can't write " << setting.path;
    }
    setting.written = readSetting(setting.path);
}

/** Uses the step that the slider and the battery saver ask for. sLock has to be held. */
static void applyStep() {
    if (!sStarted) return;
    const int step = sBatterySaver ? kStepSaving : sSlider;
    if (step == sStep) return;

    LOG(INFO) << "Performance step " << step << (sBatterySaver ? " (battery saver)" : "");
    for (Setting& setting : sSettings) applySetting(setting, step);
    sStep = step;
}

/**
 * Takes over the slider's position.
 *
 * @param text the property
 */
static void setSlider(const std::string& text) {
    int step;
    if (!::android::base::ParseInt(text, &step, 0, kSteps - 1)) step = kStepBalanced;
    std::lock_guard lock(sLock);
    sSlider = step;
    applyStep();
}

void followPerformanceStep() {
    std::thread([] {
        // The ROM and the drivers write their values at the end of the start.
        while (!::android::base::WaitForProperty("sys.boot_completed", "1")) {
        }
        std::this_thread::sleep_for(3s);
        {
            std::lock_guard lock(sLock);
            restoreOriginals();
            if (std::any_of(std::begin(sSettings), std::end(sSettings),
                            [](const Setting& s) { return s.original.has_value(); })) {
                sStep = -1;  // some step is in use already
            }
            sStarted = true;
        }
        ::android::base::CachedProperty property(kStepProperty);
        setSlider(property.Get());
        while (true) {
            if (const char* value = property.WaitForChange()) setSlider(value);
        }
    }).detach();
}

void setBatterySaver(bool on) {
    std::lock_guard lock(sLock);
    sBatterySaver = on;
    applyStep();
}

int performanceStep() {
    return sStep;
}

void adaptBoost(int& khz, std::chrono::milliseconds& time) {
    const int step = sStep;
    if (step >= kStepFast && khz >= kFullKhz) khz = kOverclockedKhz;
    if (step == kStepMaximum) {
        khz = std::max(khz, kFullKhz);
        time = std::min(time * 2, kLongestBoost);
    }
}

}  // namespace aidl::android::hardware::power::impl::msm8974
