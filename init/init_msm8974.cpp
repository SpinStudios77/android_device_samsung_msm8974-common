/*
   Copyright (c) 2016, The CyanogenMod Project. All rights reserved.
   Copyright (c) 2017-2020, The LineageOS Project. All rights reserved.

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are
   met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above
      copyright notice, this list of conditions and the following
      disclaimer in the documentation and/or other materials provided
      with the distribution.
    * Neither the name of The Linux Foundation nor the names of its
      contributors may be used to endorse or promote products derived
      from this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED "AS IS" AND ANY EXPRESS OR IMPLIED
   WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT
   ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS
   BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
   CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
   SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
   BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
   WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
   OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
   IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <string.h>

#include <android-base/strings.h>

#define _REALLY_INCLUDE_SYS__SYSTEM_PROPERTIES_H_
#include <sys/_system_properties.h>

#include "property_service.h"

#include "init_msm8974.h"

// copied from build/tools/releasetools/ota_from_target_files.py
// but with "." at the end and empty entry
std::vector<std::string> ro_product_props_default_source_order = {
    "",
    "product.",
    "product_services.",
    "odm.",
    "system.",
    "system_ext.",
    "vendor.",
    "odm_dlkm.",
    "vendor_dlkm.",
};

void set_rild_libpath(char const variant[])
{
    std::string libpath("/system/vendor/lib/libsec-ril.");
    libpath += variant;
    libpath += ".so";

    property_override("vendor.rild.libpath", libpath.c_str());
}

void cdma_properties(char const operator_alpha[],
        char const operator_numeric[],
        char const default_cdma_sub[],
        char const default_network[],
        char const rild_lib_variant[])
{
    // Dynamic CDMA Properties
    property_override("ro.cdma.home.operator.alpha", operator_alpha);
    property_override("ro.cdma.home.operator.numeric", operator_numeric);
    property_override("ro.telephony.default_cdma_sub", default_cdma_sub);
    property_override("ro.telephony.default_network", default_network);
    set_rild_libpath(rild_lib_variant);

    // Static CDMA Properties
    property_override("ril.subscription.types", "NV,RUIM");
    property_override("telephony.lteOnCdmaDevice", "1");
}

void gsm_properties(const char default_network[],
        char const rild_lib_variant[])
{
    set_rild_libpath(rild_lib_variant);

    // Dynamic GSM Properties
    property_override("ro.telephony.default_network", default_network);

    // Static GSM Properties
    property_override("telephony.lteOnGsmDevice", "1");
}

void property_override(char const prop[], char const value[], bool add)
{
    auto pi = (prop_info *) __system_property_find(prop);

    if (pi != nullptr) {
        __system_property_update(pi, value, strlen(value));
    } else if (add) {
        __system_property_add(prop, strlen(prop), value, strlen(value));
    }
}

/**
 * Sets a name of the original software in the properties of every partition.
 *
 * @param prop end of the property's name, such as "device", or "fingerprint"
 * @param value the name
 */
void set_ro_product_prop(char const prop[], char const value[])
{
    // The fingerprint of the partitions is in ro.<partition>.build.fingerprint. The build writes
    // the one of the SM-N9005 there for all variants.
    if (strcmp(prop, "fingerprint") == 0) {
        for (const auto &source : ro_product_props_default_source_order) {
            auto prop_name = "ro." + source + "build.fingerprint";
            property_override(prop_name.c_str(), value, false);
        }
        property_override("ro.bootimage.build.fingerprint", value, false);
    }

    for (const auto &source : ro_product_props_default_source_order) {
        auto prop_name = "ro.product." + source + prop;
        property_override(prop_name.c_str(), value, false);
    }
}
