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
 * A tap sensor for phones whose touchscreen stays on for "double tap to wake", for the multihal.
 *
 * Android's "Tap to check phone" needs a sensor that reports a single tap while the screen is off.
 * Newer phones have one in the touch controller. Here the kernel leaves the touchscreen on if double
 * tap to wake is on, and its touches arrive at the input device as usual, only that nobody in Android
 * looks at them while the screen is off. This sensor does, and only while Android asks for it: with
 * the screen on, the input device isn't even open here. For the first tap, the kernel's double tap
 * driver keeps the phone awake for half a second. A second tap soon after the first is that driver's: it wakes the phone. If this
 * sensor told Android about the first one at once, the display would go on just then, and the second one would get lost.
 */

#define LOG_TAG "TapSensor"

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
constexpr int kType = SENSOR_TYPE_DEVICE_PRIVATE_BASE + 0x5440;
constexpr char kTypeString[] = "com.samsung.sensor.tap";
constexpr char kTouchscreen[] = "touchscreen";

// What counts as a tap: one finger, this short, hardly moved, and not at the edges where a hand holds the phone
constexpr int64_t kLongestTapMs = 400;
constexpr int64_t kSecondTapMs = 250;  // that long after a tap another one makes it a double tap
constexpr int kLongestWay = 50;
constexpr int kEdgePercent = 9;
constexpr int kSlots = 16;

const sensor_t kSensor = {
        .name = "Touchscreen tap",
        .vendor = "Synaptics",
        .version = 1,
        .handle = kHandle,
        .type = kType,
        .maxRange = 4096.0f,
        .resolution = 1.0f,
        .power = 0.1f,
        .minDelay = -1,
        .fifoReservedEventCount = 0,
        .fifoMaxEventCount = 0,
        .stringType = kTypeString,
        .requiredPermission = "",
        .maxDelay = 0,
        .flags = SENSOR_FLAG_ONE_SHOT_MODE | SENSOR_FLAG_WAKE_UP,
        .reserved = {},
};

/** Follows the fingers on the touchscreen. */
struct Fingers {
    int slot;
    int fingers;
    bool down[kSlots];
    int x[kSlots], y[kSlots];  // the kernel leaves out values that haven't changed since the last touch
    bool candidate;            // the present touch can still become a tap
    bool started;
    int tapSlot, startX, startY;
    int64_t startMs;
};

/** State of the sensor. */
struct TapDevice {
    sensors_poll_device_1 device;  // must be first
    pthread_mutex_t lock;
    int wake;     // eventfd: the sensor was switched on or off
    bool active;  // guarded by lock
    int touch;    // the touchscreen, -1 while the sensor is off; only for the thread in pollEvents()
    int width;
    int64_t dueMs;  // when the last tap is reported, 0 if there is none; the same thread
    int tapX, tapY;
    Fingers f;
};

/** Returns the time in milliseconds. */
int64_t nowMs() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

/**
 * Opens the touchscreen and learns where the last touches were.
 *
 * @param dev the sensor
 */
void openTouchscreen(TapDevice* dev) {
    memset(&dev->f, 0, sizeof(dev->f));
    dev->dueMs = 0;
    for (int i = 0; i < 32; i++) {
        char path[32];
        char name[64] = "";
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        input_absinfo width = {};
        if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0 || !strstr(name, kTouchscreen) ||
            ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &width) < 0 || width.maximum <= 0) {
            close(fd);
            continue;
        }
        struct {
            uint32_t code;
            int32_t values[kSlots];
        } last = {.code = ABS_MT_POSITION_X, .values = {}};
        if (ioctl(fd, EVIOCGMTSLOTS(sizeof(last)), &last) >= 0) memcpy(dev->f.x, last.values, sizeof(dev->f.x));
        last = {.code = ABS_MT_POSITION_Y, .values = {}};
        if (ioctl(fd, EVIOCGMTSLOTS(sizeof(last)), &last) >= 0) memcpy(dev->f.y, last.values, sizeof(dev->f.y));
        input_absinfo slot = {};
        if (ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &slot) >= 0) dev->f.slot = slot.value;
        dev->touch = fd;
        dev->width = width.maximum + 1;
        return;
    }
    ALOGE("No touchscreen");
}

/**
 * Takes in one event of the touchscreen.
 *
 * @param dev the sensor
 * @param e the event
 * @return true if it completes a tap; its place is in f.x and f.y of f.tapSlot
 */
bool handleTouch(TapDevice* dev, const input_event& e) {
    Fingers& f = dev->f;
    const int64_t now = e.time.tv_sec * 1000LL + e.time.tv_usec / 1000;
    if (e.type == EV_SYN) {
        if (e.code == SYN_DROPPED) {
            // Something is missing: wait for the next touch
            f.fingers = 0;
            f.candidate = false;
            memset(f.down, 0, sizeof(f.down));
        } else if (e.code == SYN_REPORT && f.candidate) {
            const int x = f.x[f.tapSlot], y = f.y[f.tapSlot];
            if (!f.started) {
                f.started = true;
                f.startX = x;
                f.startY = y;
            } else if (abs(x - f.startX) > kLongestWay || abs(y - f.startY) > kLongestWay) {
                f.candidate = false;
            }
        }
        return false;
    }
    if (e.type != EV_ABS) return false;
    if (e.code == ABS_MT_SLOT) f.slot = e.value;
    if (f.slot < 0 || f.slot >= kSlots) return false;
    if (e.code == ABS_MT_POSITION_X) f.x[f.slot] = e.value;
    if (e.code == ABS_MT_POSITION_Y) f.y[f.slot] = e.value;
    if (e.code != ABS_MT_TRACKING_ID) return false;

    if (e.value >= 0) {
        if (!f.down[f.slot]) f.fingers++;
        f.down[f.slot] = true;
        // A second finger makes it something else
        f.candidate = f.fingers == 1;
        f.started = false;
        f.tapSlot = f.slot;
        f.startMs = now;
        return false;
    }
    if (!f.down[f.slot]) return false;  // it was there before the sensor was switched on
    f.down[f.slot] = false;
    f.fingers--;
    if (!f.candidate || f.fingers != 0) return false;
    f.candidate = false;
    const int edge = dev->width * kEdgePercent / 100;
    return now - f.startMs <= kLongestTapMs && f.x[f.tapSlot] >= edge && f.x[f.tapSlot] < dev->width - edge;
}

/**
 * Switches the sensor on or off. The thread in pollEvents() opens and closes the touchscreen.
 *
 * @param d the device
 * @param enabled 1 or 0
 * @return 0
 */
int activate(sensors_poll_device_t* d, int /* handle */, int enabled) {
    auto dev = reinterpret_cast<TapDevice*>(d);
    pthread_mutex_lock(&dev->lock);
    dev->active = enabled;
    pthread_mutex_unlock(&dev->lock);
    eventfd_write(dev->wake, 1);
    return 0;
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
 * Waits for a tap.
 *
 * @param d the device
 * @param events gets the event: the place of the tap in data[0] and data[1]
 * @param count room for so many
 * @return 1
 */
int pollEvents(sensors_poll_device_t* d, sensors_event_t* events, int count) {
    auto dev = reinterpret_cast<TapDevice*>(d);
    if (count < 1) return -EINVAL;
    while (true) {
        pthread_mutex_lock(&dev->lock);
        const bool active = dev->active;
        pthread_mutex_unlock(&dev->lock);
        if (active && dev->touch < 0) openTouchscreen(dev);
        if (!active && dev->touch >= 0) {
            close(dev->touch);
            dev->touch = -1;
            dev->dueMs = 0;
        }

        pollfd p[] = {{dev->wake, POLLIN, 0}, {dev->touch, POLLIN, 0}};
        const int64_t left = dev->dueMs ? dev->dueMs - nowMs() : -1;
        if (poll(p, dev->touch >= 0 ? 2 : 1, dev->dueMs ? (left > 0 ? left : 0) : -1) < 0) continue;
        eventfd_t ignored;
        if (p[0].revents) eventfd_read(dev->wake, &ignored);
        if (dev->touch < 0) continue;
        if (p[1].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            close(dev->touch);
            dev->touch = -1;
            usleep(500000);
            continue;
        }

        input_event e;
        while (p[1].revents && read(dev->touch, &e, sizeof(e)) == sizeof(e)) {
            if (handleTouch(dev, e)) {
                dev->dueMs = nowMs() + kSecondTapMs;
                dev->tapX = dev->f.x[dev->f.tapSlot];
                dev->tapY = dev->f.y[dev->f.tapSlot];
            } else if (dev->f.fingers > 0) {
                dev->dueMs = 0;  // the next one follows already
            }
        }
        if (!dev->dueMs || nowMs() < dev->dueMs) continue;
        dev->dueMs = 0;

        // One-shot: off until Android asks for the next one, unless it has switched it off already
        pthread_mutex_lock(&dev->lock);
        const bool wanted = dev->active;
        dev->active = false;
        pthread_mutex_unlock(&dev->lock);
        if (!wanted) continue;
        timespec t;
        clock_gettime(CLOCK_BOOTTIME, &t);
        memset(events, 0, sizeof(*events));
        events->version = sizeof(*events);
        events->sensor = kHandle;
        events->type = kType;
        events->timestamp = t.tv_sec * 1000000000LL + t.tv_nsec;
        events->data[0] = dev->tapX;
        events->data[1] = dev->tapY;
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
    auto dev = reinterpret_cast<TapDevice*>(d);
    if (dev->touch >= 0) close(dev->touch);
    close(dev->wake);
    free(dev);
    return 0;
}

/**
 * Opens the sensor.
 *
 * @param module this module
 * @param device gets the device
 * @return 0, or a negative error
 */
int openDevice(const hw_module_t* module, const char* /* name */, hw_device_t** device) {
    int wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wake < 0) return -errno;
    auto dev = static_cast<TapDevice*>(calloc(1, sizeof(TapDevice)));
    pthread_mutex_init(&dev->lock, nullptr);
    dev->wake = wake;
    dev->touch = -1;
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
 * @return one
 */
int getSensorsList(sensors_module_t*, sensor_t const** list) {
    *list = &kSensor;
    return 1;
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
                        .name = "Tap sensor from the touchscreen",
                        .author = "SpinStudios77",
                        .methods = &gMethods,
                },
        .get_sensors_list = getSensorsList,
};
