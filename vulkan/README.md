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
tessellation shaders, no cube map arrays, at most 256 invocations and 8 KB of shared memory per compute workgroup,
8192 elements in texel buffers, at most 511 bytes per vertex and buffer. Derivatives have about 11 bits, and
textureQueryLod() doesn't know about the sampler's bias and whether it rounds to whole levels. It is not a conformant
implementation.

What makes it fast on this GPU:

* Textures are kept in blocks of 4x4 texels, unless they are used as storage images, can be viewed with another order
  of the components, or are too wide. Reading them is 1.5 to 3 times as fast as with rows of texels.
* Render passes in a row that draw to the same picture stay in the GPU's own memory, instead of being written out and
  loaded again, even if only some of them use the depth buffer.
* What the application doesn't need after a render pass (`VK_ATTACHMENT_STORE_OP_DONT_CARE`) isn't written to memory.
* Textures, samplers, buffers and pipelines are only set up again if they changed, which matters for emulators.

To make applications fall back to OpenGL ES:

    adb root
    adb shell setprop persist.graphics.vulkan.disable true

Compiled shaders are kept in the cache folder of each application, at most 32 MB.

The code is under the MIT license, see `LICENSE`.
