# Vulkan driver for the Adreno 330 (a3v)

Qualcomm never released a Vulkan driver for the Adreno 3xx. This one is built from Mesa 25.3:

* the shader compiler (ir3) and the Gallium driver (freedreno) by Rob Clark, Ilia Mirkin and many others,
  extended for this ROM with compute shaders, storage buffers and images, register spilling and texture gather
  on the Adreno 3xx, and with fixes for hangs and wrong results,
* a backend for Qualcomm's KGSL kernel driver,
* a Vulkan 1.1 front end on Mesa's common Vulkan code.

`vulkan.msm8974.so` is the stripped library. Nothing in Android uses it by itself: only applications that ask for
Vulkan load it.

Known limits: no antialiasing (multisampled images are accepted, but have one sample per pixel), no geometry or
tessellation shaders, no cube map arrays, 8 KB of shared memory in compute shaders, 8192 elements in texel buffers,
at most 511 bytes per vertex and buffer. It is not a conformant implementation.

To make applications fall back to OpenGL ES:

    adb root
    adb shell setprop persist.graphics.vulkan.disable true

Compiled shaders are kept in the cache folder of each application, at most 32 MB.

The code is under the MIT license, see `LICENSE`.
