#pragma once

#include <string>

namespace printsphere {

/// The running firmware's release version, e.g. "v1.8.4".
std::string firmware_label();

/// Version of an update that was rejected (it did not confirm itself, so the
/// bootloader went back to the running firmware); empty when there is none.
std::string failed_update_version();

/// Keep the running firmware (cancel a pending rollback check). Needs a
/// stack in internal RAM: it writes flash.
void confirm_running_firmware();

}  // namespace printsphere
