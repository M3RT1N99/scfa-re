// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (issue #542): this phone's details for the lobby's unique_id (FafUid.h). Android
// gives an app no serial number of the phone, so what tells one phone from another is the id the system makes for each
// app on it, ANDROID_ID. The rest is what android.os.Build says of the phone; everything else is "invalid", faf-uid's
// word for a value it can't read.

#include "online/FafUid.h"

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>

#include <sys/system_properties.h>

namespace scfa::online
{
  namespace
  {
    const std::string kInvalid = "invalid";

    /** A system property, as android.os.Build reads its fields. */
    std::string Property(
      const char* const name
    )
    {
      std::string value;
      if (const prop_info* const info = ::__system_property_find(name); info != nullptr) {
        const auto read = [](void* const into, const char*, const char* const text, std::uint32_t) {
          *static_cast<std::string*>(into) = text;
        };
        ::__system_property_read_callback(info, read, &value);
      }
      return value.empty() ? kInvalid : value;
    }

    /** The processor: the property is there since Android 12, but not on every phone that came with an older one. */
    std::string Processor()
    {
      const std::string soc = Property("ro.soc.model");
      if (soc != kInvalid) {
        return soc;
      }
      std::ifstream cpuinfo("/proc/cpuinfo");
      for (std::string line; std::getline(cpuinfo, line);) {
        if (line.starts_with("Hardware")) {
          const std::size_t text = line.find_first_not_of(" \t", line.find(':') + 1);
          return text == std::string::npos ? kInvalid : line.substr(text);
        }
      }
      return kInvalid;
    }
  } // namespace

  FafUidMachine FafUid_ReadMachine()
  {
    FafUidMachine m;
    const char* const id = std::getenv("SCFA_ANDROID_ID"); // only Java can ask for it: android/app's GameActivity
    m.uuid = id == nullptr || *id == '\0' ? kInvalid : id;
    m.model = Property("ro.product.model");
    m.manufacturer = Property("ro.product.manufacturer");
    m.displayWidth = kInvalid;
    m.displayHeight = kInvalid;
    m.memorySerial0 = kInvalid;
    m.motherboardVendor = Property("ro.product.brand");
    m.motherboardName = Property("ro.product.board");
    m.disksControllerId = kInvalid;
    m.disksVolumeSerial = kInvalid;
    m.biosManufacturer = kInvalid;
    m.biosVersion = kInvalid;
    m.biosSmbiosVersion = kInvalid;
    m.biosSerial = kInvalid;
    m.biosDescription = kInvalid;
    m.biosDate = kInvalid;
    m.processorName = Processor();
    m.processorId = kInvalid;
    m.osType = "Android";
    m.osVersion = Property("ro.build.version.release");
    return m;
  }
} // namespace scfa::online
