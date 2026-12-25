# Copyright (C) 2012 The CyanogenMod Project
# Copyright (C) 2017-2019,2021 The LineageOS Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

# inherit from qcom-common
include device/samsung/qcom-common/BoardConfigCommon.mk

BUILD_BROKEN_DUP_RULES := true
BUILD_BROKEN_ELF_PREBUILT_PRODUCT_COPY_FILES := true

# Platform
TARGET_BOARD_PLATFORM := msm8974
# qcom_boards.mk (hardware/qcom-caf/common) no longer lists msm8974; the qcom
# power HAL and the msm8974 display HAL check is-vendor-board-platform,QCOM.
QCOM_BOARD_PLATFORMS += msm8974
TARGET_BOARD_PLATFORM_GPU := qcom-adreno330

# Architecture
# krait instead of generic: the compiler may use the processor's divide and
# multiply-add instructions, which any ARMv7 processor doesn't have to have.
TARGET_CPU_VARIANT := krait
TARGET_CPU_VARIANT_RUNTIME := krait

# Audio
AUDIO_FEATURE_ENABLED_COMPRESS_VOIP := true
AUDIO_FEATURE_ENABLED_EXTN_FORMATS := true
AUDIO_FEATURE_ENABLED_EXTN_POST_PROC := true
AUDIO_FEATURE_ENABLED_FLUENCE := true
AUDIO_FEATURE_ENABLED_HFP := true
AUDIO_FEATURE_ENABLED_PROXY_DEVICE := true
BOARD_USES_ALSA_AUDIO := true

# Audio HAL variant
TARGET_AUDIOHAL_VARIANT := samsung

# Bluetooth
BOARD_HAVE_BLUETOOTH := true

# Bootloader
TARGET_BOOTLOADER_BOARD_NAME := msm8974

# Camera: HALv1 devices (device@1.0) in cameraserver, frameworks/av fork
TARGET_HAS_LEGACY_CAMERA_HAL1 := true
$(call soong_config_set,camera,legacy_hal1,true)
MALLOC_SVELTE_FOR_LIBC32 := true

# Charger
BOARD_BATTERY_DEVICE_NAME := "battery"
BOARD_CHARGING_CMDLINE_NAME := "androidboot.bootchg"
BOARD_CHARGING_CMDLINE_VALUE := "true"

# Dexpreopt
ifeq ($(HOST_OS),linux)
  ifneq ($(TARGET_BUILD_VARIANT),eng)
    WITH_DEXPREOPT_BOOT_IMG_AND_SYSTEM_SERVER_ONLY ?= false
    WITH_DEXPREOPT := true
  endif
endif

# Display
TARGET_ADDITIONAL_GRALLOC_10_USAGE_BITS := 0x02000000U
TARGET_DISABLE_POSTRENDER_CLEANUP := true

# Shader cache config options
# Maximum size of the  GLES Shaders that can be cached for reuse.
# Increase the size if shaders of size greater than 12KB are used.
MAX_EGL_CACHE_KEY_SIZE := 12*1024

# Maximum GLES shader cache size for each app to store the compiled shader
# binaries. Decrease the size if RAM or Flash Storage size is a limitation
# of the device.
MAX_EGL_CACHE_SIZE := 2048*1024

# Filesystem
TARGET_FS_CONFIG_GEN := device/samsung/msm8974-common/config.fs

# HIDL
DEVICE_MANIFEST_FILE := device/samsung/msm8974-common/manifest.xml
DEVICE_MATRIX_FILE := device/samsung/msm8974-common/compatibility_matrix.xml

# Legacy memfd
TARGET_HAS_MEMFD_BACKPORT := true

# SELinux
include device/samsung/msm8974-common/sepolicy/sepolicy.mk

# Netd
TARGET_NEEDS_NETD_DIRECT_CONNECT_RULE := true

# Media: the video encoder takes camera frames as native handles, which is how today's media
# service sends them. Without this it only knows the way of Android 5.
TARGET_USES_MEDIA_EXTENSIONS := true

# Power
TARGET_USES_INTERACTION_BOOST := true
BOARD_POWER_CUSTOM_BOARD_LIB := libpower_msm8974

# Properties
TARGET_SYSTEM_PROP += device/samsung/msm8974-common/system.prop

# Recovery
TARGET_RECOVERY_DEVICE_DIRS += device/samsung/msm8974-common
# qcom-common sets it quoted ("RGBX_8888"); the quotes end up in soong JSON.
TARGET_RECOVERY_PIXEL_FORMAT := RGBX_8888

# Time services
BOARD_USES_QC_TIME_SERVICES := true

# inherit from the proprietary version
include vendor/samsung/msm8974-common/BoardConfigVendor.mk
