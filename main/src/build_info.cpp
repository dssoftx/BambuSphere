#include "printsphere/build_info.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"

extern "C" const char printsphere_build_tag[];  // "PSBUILD=<epoch>;", build_stamp.c

namespace printsphere {
namespace {

std::string format_label(const char* version, long long epoch) {
  std::string label = version;
  const std::time_t built = static_cast<std::time_t>(epoch);
  std::tm local{};
  if (epoch > 0 && localtime_r(&built, &local) != nullptr) {
    char buffer[24] = {};
    std::snprintf(buffer, sizeof(buffer), " (%02d.%02d.%02d %02d:%02d)", local.tm_mday % 100,
                  (local.tm_mon + 1) % 100, local.tm_year % 100, local.tm_hour % 100,
                  local.tm_min % 100);
    label += buffer;
  }
  return label;
}

// Finds "PSBUILD=<digits>;" (build_stamp.c) in an app image and returns the
// epoch, or 0. The pattern is assembled at run time so this code's own
// string constant is not what gets found.
long long read_build_epoch(const esp_partition_t* part, size_t image_size) {
  char key[9];
  std::memcpy(key, "PSBUILC=", 9);
  key[6] = 'D';
  constexpr size_t kKeyLen = 8;
  constexpr size_t kChunk = 4096;
  constexpr size_t kTail = 32;
  std::unique_ptr<char[]> buf(new (std::nothrow) char[kChunk + kTail]);
  if (!buf) {
    return 0;
  }
  size_t carry = 0;
  for (size_t offset = 0; offset < image_size; offset += kChunk) {
    const size_t len = std::min(kChunk, image_size - offset);
    if (esp_partition_read(part, offset, buf.get() + carry, len) != ESP_OK) {
      return 0;
    }
    const size_t total = carry + len;
    for (size_t i = 0; i + kKeyLen + 11 < total; ++i) {
      if (std::memcmp(buf.get() + i, key, kKeyLen) != 0) {
        continue;
      }
      char* end = nullptr;
      const long long epoch = std::strtoll(buf.get() + i + kKeyLen, &end, 10);
      if (end != nullptr && *end == ';' && epoch > 1700000000LL) {
        return epoch;
      }
    }
    carry = std::min(kTail, total);
    std::memmove(buf.get(), buf.get() + total - carry, carry);
  }
  return 0;
}

}  // namespace

void confirm_running_firmware() {
  esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (running != nullptr && esp_ota_get_state_partition(running, &state) == ESP_OK &&
      state == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI("printsphere.ota", "Firmware in %s confirmed before a requested restart",
             running->label);
  }
}

std::string firmware_label() {
  // Read through the tag (not a separate number) so the linker keeps it in
  // the image, where the next firmware can find it.
  const char* digits = std::strchr(printsphere_build_tag, '=');
  const long long epoch = digits != nullptr ? std::strtoll(digits + 1, nullptr, 10) : 0;
  return format_label(esp_app_get_description()->version, epoch);
}

std::string failed_update_version() {
  static bool checked = false;
  static std::string cached;
  if (checked) {
    return cached;
  }
  checked = true;
  const esp_partition_t* failed = esp_ota_get_last_invalid_partition();
  if (failed == nullptr) {
    return cached;
  }
  esp_app_desc_t desc = {};
  if (esp_ota_get_partition_description(failed, &desc) != ESP_OK || desc.version[0] == '\0') {
    cached = "?";
    return cached;
  }
  cached = format_label(desc.version, read_build_epoch(failed, failed->size));
  return cached;
}

}  // namespace printsphere
