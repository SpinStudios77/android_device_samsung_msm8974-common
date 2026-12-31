# Speed profiles for 32 bit

A speed profile (AutoFDO) tells the compiler which functions run often. It makes those faster (more inlining, better
order) and keeps the others small. Google collects the profiles on 64 bit phones and ships them in
`toolchain/pgo-profiles`. On a 32 bit phone they go wrong in two ways:

* **No profile at all** for `libhwui`, `libjpeg`, `libz` (only declared for arm64) and
  `libharfbuzz_ng` (not declared).
* **A profile that doesn't fit** for the others. A profile finds functions by their mangled names, but `size_t` and
  `int64_t` are other types on 32 bit, so all functions with such parameters have other names. Static functions have a
  hash of their file's path in the name, which can differ as well. With `-fprofile-sample-accurate`, a function that
  isn't found counts as *rarely used* and is compiled for size. Of SQLite, 542 of 556 kB were compiled that way.

`convert.py` changes the names in the profiles to ours. Share of the samples that belong to a function we have:

| Library | before | after |
|---|---|---|
| libsqlite | 1 % | 100 % |
| liblog | 28 % | 100 % |
| libsensorservice | 51 % | 100 % |
| libinput | 71 % | 100 % |
| libui | 71 % | 100 % |
| surfaceflinger | 66 % | 86 % |
| libinputflinger | 77 % | 95 % |
| libgui | 83 % | 94 % |
| libbinder | 86 % | 100 % |

Measured on a Galaxy Note 3 (Snapdragon 800): SQLite needs 19 % less CPU time, drawing with hwui 4 to 19 % less.

To use them on another 32 bit device, take over the `PRODUCT_AFDO_PROFILES` lines of `msm8974.mk`. After an update of
Google's profiles, run `convert.sh`.

`libart` has a profile as well, but it stays without: it comes from phones with another garbage collector. Checking and
compiling apps got 4 % faster with it, but programs ran slower while garbage was collected. The
`linker` has one, too, but programs didn't start faster with it.
