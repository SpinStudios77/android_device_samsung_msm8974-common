/*
 * Copyright (C) 2026 SpinStudios77
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * A pick-up sensor for phones with Samsung's sensor hub, for the multihal.
 *
 * Samsung's sensor library only offers what Android 5 knew. The hub itself has more programs, for
 * example "flat motion", which reports when the phone is put down flat and when it isn't lying
 * flat any more. That is what happens when somebody lifts it from a table, however gently. The
 * kernel passes commands and answers through /dev/ssp_sensorhub, announces an answer with an event
 * of the input device "ssp_context" and keeps the phone awake for three seconds then.
 */

#define LOG_TAG "PickUpSensor"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <hardware/sensors.h>
#include <log/log.h>

namespace {

constexpr int kHandle = 1;
constexpr char kHub[] = "/dev/ssp_sensorhub";
constexpr char kNotifier[] = "ssp_context";

// Commands and answers of the hub
constexpr uint8_t kAddLibrary = 0xB1;
constexpr uint8_t kRemoveLibrary = 0xB2;
constexpr uint8_t kFlatMotion = 21;
constexpr uint8_t kFlat = 1;
constexpr uint8_t kNotFlat = 2;
constexpr uint8_t kReset = 0xD5;

const sensor_t kSensor = {
        .name = "Sensor hub pick-up",
        .vendor = "LineageOS",
        .version = 1,
        .handle = kHandle,
        .type = SENSOR_TYPE_PICK_UP_GESTURE,
        .maxRange = 1.0f,
        .resolution = 1.0f,
        .power = 0.1f,
        .minDelay = -1,
        .fifoReservedEventCount = 0,
        .fifoMaxEventCount = 0,
        .stringType = SENSOR_STRING_TYPE_PICK_UP_GESTURE,
        .requiredPermission = "",
        .maxDelay = 0,
        .flags = SENSOR_FLAG_ONE_SHOT_MODE | SENSOR_FLAG_WAKE_UP,
        .reserved = {},
};

/** State of the sensor. */
struct PickUpDevice {
    sensors_poll_device_1 device;  // must be first
    pthread_mutex_t lock;
    int hub;
    int notifier;
    bool active;
    bool flat;
};

/**
 * Finds the input device that announces answers of the hub.
 *
 * @return the open device, -1 if there's none
 */
int openNotifier() {
    for (int i = 0; i < 32; i++) {
        char path[32];
        char name[64] = "";
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) >= 0 && !strcmp(name, kNotifier)) return fd;
        close(fd);
    }
    return -1;
}

/**
 * Switches the program for flat motion on or off.
 *
 * @param dev the sensor, locked
 * @param command kAddLibrary or kRemoveLibrary
 * @return 0 if it worked, a negative error otherwise
 */
int sendCommand(PickUpDevice* dev, uint8_t command) {
    const uint8_t data[] = {command, kFlatMotion};
    if (TEMP_FAILURE_RETRY(write(dev->hub, data, sizeof(data))) != sizeof(data)) {
        ALOGE("The sensor hub refused command 0x%x: %s", command, strerror(errno));
        return -errno;
    }
    return 0;
}

/**
 * Switches the sensor on or off.
 *
 * @param d the device
 * @param enabled 1 or 0
 * @return 0 if it worked
 */
int activate(sensors_poll_device_t* d, int /* handle */, int enabled) {
    auto dev = reinterpret_cast<PickUpDevice*>(d);
    int ret = 0;
    pthread_mutex_lock(&dev->lock);
    if (dev->active != static_cast<bool>(enabled)) {
        // The hub reports at once if the phone is lying flat now
        dev->flat = false;
        ret = sendCommand(dev, enabled ? kAddLibrary : kRemoveLibrary);
        if (ret == 0 || !enabled) dev->active = enabled;
    }
    pthread_mutex_unlock(&dev->lock);
    return ret;
}

/** A one-shot sensor has no rate. @return 0 */
int setDelay(sensors_poll_device_t*, int, int64_t) {
    return 0;
}

/** A one-shot sensor has no rate. @return 0 */
int batch(sensors_poll_device_1*, int, int, int64_t, int64_t) {
    return 0;
}

/** Android doesn't flush one-shot sensors. @return -EINVAL */
int flush(sensors_poll_device_1*, int) {
    return -EINVAL;
}

/**
 * Reads everything the hub has to say.
 *
 * @param dev the sensor, locked
 * @return true if somebody lifted the phone from a flat place
 */
bool readAnswers(PickUpDevice* dev) {
    bool lifted = false;
    uint8_t data[512];
    for (int i = 0; i < 8; i++) {
        ssize_t n = TEMP_FAILURE_RETRY(read(dev->hub, data, sizeof(data)));
        if (n <= 0) break;
        // Kind of the message, kind of the data, number of the program, its value
        if (n < 4 || data[0] != 1 || data[1] != 1 || data[2] != kFlatMotion) continue;
        if (data[3] == kNotFlat && dev->flat) lifted = true;
        if (data[3] == kFlat || data[3] == kNotFlat) dev->flat = data[3] == kFlat;
    }
    return lifted;
}

/**
 * Waits until somebody lifts the phone.
 *
 * @param d the device
 * @param events gets the event
 * @param count room for so many
 * @return 1
 */
int pollEvents(sensors_poll_device_t* d, sensors_event_t* events, int count) {
    auto dev = reinterpret_cast<PickUpDevice*>(d);
    if (count < 1) return -EINVAL;
    while (true) {
        pollfd p = {dev->notifier, POLLIN, 0};
        if (poll(&p, 1, -1) < 0) continue;
        input_event e;
        bool lifted = false;
        while (read(dev->notifier, &e, sizeof(e)) == sizeof(e)) {
            if (e.type != EV_REL) continue;
            pthread_mutex_lock(&dev->lock);
            if (e.code == REL_RX) {
                lifted |= readAnswers(dev) && dev->active;
            } else if (e.code == REL_RZ && static_cast<uint8_t>(e.value) == kReset && dev->active) {
                // The hub has restarted and forgotten the program
                sendCommand(dev, kAddLibrary);
            }
            pthread_mutex_unlock(&dev->lock);
        }
        if (!lifted) continue;

        // One-shot: off again until Android asks for the next one
        activate(d, kHandle, 0);
        timespec t;
        clock_gettime(CLOCK_BOOTTIME, &t);
        memset(events, 0, sizeof(*events));
        events->version = sizeof(*events);
        events->sensor = kHandle;
        events->type = SENSOR_TYPE_PICK_UP_GESTURE;
        events->timestamp = t.tv_sec * 1000000000LL + t.tv_nsec;
        events->data[0] = 1.0f;
        return 1;
    }
}

/**
 * Closes the sensor.
 *
 * @param d the device
 * @return 0
 */
int closeDevice(hw_device_t* d) {
    auto dev = reinterpret_cast<PickUpDevice*>(d);
    activate(reinterpret_cast<sensors_poll_device_t*>(d), kHandle, 0);
    close(dev->hub);
    close(dev->notifier);
    free(dev);
    return 0;
}

/**
 * Opens the sensor.
 *
 * @param module this module
 * @param device gets the device
 * @return 0, or a negative error on phones without the hub
 */
int openDevice(const hw_module_t* module, const char* /* name */, hw_device_t** device) {
    int hub = open(kHub, O_RDWR | O_CLOEXEC);
    if (hub < 0) {
        ALOGE("No sensor hub: %s", strerror(errno));
        return -errno;
    }
    int notifier = openNotifier();
    if (notifier < 0) {
        ALOGE("No input device %s", kNotifier);
        close(hub);
        return -ENODEV;
    }
    auto dev = static_cast<PickUpDevice*>(calloc(1, sizeof(PickUpDevice)));
    pthread_mutex_init(&dev->lock, nullptr);
    dev->hub = hub;
    dev->notifier = notifier;
    dev->device.common.tag = HARDWARE_DEVICE_TAG;
    dev->device.common.version = SENSORS_DEVICE_API_VERSION_1_3;
    dev->device.common.module = const_cast<hw_module_t*>(module);
    dev->device.common.close = closeDevice;
    dev->device.activate = activate;
    dev->device.setDelay = setDelay;
    dev->device.poll = pollEvents;
    dev->device.batch = batch;
    dev->device.flush = flush;
    *device = &dev->device.common;
    return 0;
}

/**
 * Lists the sensors of this module.
 *
 * @param list gets the list
 * @return how many: one if the phone has the hub
 */
int getSensorsList(sensors_module_t*, sensor_t const** list) {
    *list = &kSensor;
    return access(kHub, F_OK) == 0 ? 1 : 0;
}

hw_module_methods_t gMethods = {.open = openDevice};

}  // namespace

extern "C" sensors_module_t HAL_MODULE_INFO_SYM = {
        .common =
                {
                        .tag = HARDWARE_MODULE_TAG,
                        .version_major = 1,
                        .version_minor = 0,
                        .id = SENSORS_HARDWARE_MODULE_ID,
                        .name = "Pick-up sensor of the Samsung sensor hub",
                        .author = "SpinStudios77",
                        .methods = &gMethods,
                },
        .get_sensors_list = getSensorsList,
};
