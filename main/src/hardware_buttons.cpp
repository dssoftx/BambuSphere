#include "printsphere/hardware_buttons.hpp"

#include "printsphere/pmu.hpp"

#include <initializer_list>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if defined(PRINTSPHERE_HW_VARIANT_AMOLED_1_75)
#include "driver/gpio.h"
#endif

namespace printsphere {

namespace {

constexpr char kTag[] = "printsphere.buttons";
constexpr uint32_t kPollMs = 20;
constexpr uint32_t kDebounceSamples = 2;      // 40 ms held = pressed
constexpr uint32_t kLongPressMs = 800;
constexpr uint32_t kPowerKeyPollMs = 250;     // the PMU latches the press; keep I2C traffic low

uint32_t bit_for(HardwareButtonEvent event) {
  return 1U << static_cast<uint32_t>(event);
}

}  // namespace

HardwareButtons& hardware_buttons() {
  static HardwareButtons instance;
  return instance;
}

void HardwareButtons::push(HardwareButtonEvent event) {
  pending_.fetch_or(bit_for(event));
}

HardwareButtonEvent HardwareButtons::consume() {
  for (const HardwareButtonEvent event :
       {HardwareButtonEvent::kScreenToggle, HardwareButtonEvent::kLightToggle,
        HardwareButtonEvent::kMainPage, HardwareButtonEvent::kNextPage}) {
    const uint32_t bit = bit_for(event);
    if ((pending_.fetch_and(~bit) & bit) != 0U) {
      return event;
    }
  }
  return HardwareButtonEvent::kNone;
}

void HardwareButtons::start(PmuManager* pmu) {
#if defined(PRINTSPHERE_HW_VARIANT_AMOLED_1_75)
  if (started_) {
    return;
  }
  pmu_ = pmu;
  gpio_config_t config = {};
  config.pin_bit_mask = 1ULL << GPIO_NUM_0;
  config.mode = GPIO_MODE_INPUT;
  config.pull_up_en = GPIO_PULLUP_ENABLE;
  config.pull_down_en = GPIO_PULLDOWN_DISABLE;
  config.intr_type = GPIO_INTR_DISABLE;
  if (gpio_config(&config) != ESP_OK) {
    ESP_LOGW(kTag, "BOOT button GPIO setup failed; side buttons disabled");
    return;
  }
  if (pmu_ != nullptr) {
    pmu_->enable_power_key_events();
  }
  started_ = xTaskCreate(&HardwareButtons::task_entry, "hw_buttons", 3072, this, 3, nullptr) == pdPASS;
  ESP_LOGI(kTag, "side buttons %s", started_ ? "active" : "task start failed");
#else
  (void)pmu;
#endif
}

void HardwareButtons::task_entry(void* arg) {
  static_cast<HardwareButtons*>(arg)->run();
}

void HardwareButtons::run() {
#if defined(PRINTSPHERE_HW_VARIANT_AMOLED_1_75)
  uint32_t low_samples = 0;
  uint32_t held_ms = 0;
  bool pressed = false;
  bool long_fired = false;
  uint32_t since_power_poll_ms = 0;
  while (true) {
    const bool low = gpio_get_level(GPIO_NUM_0) == 0;
    if (low) {
      if (!pressed && ++low_samples >= kDebounceSamples) {
        pressed = true;
        held_ms = 0;
        long_fired = false;
      }
      if (pressed) {
        held_ms += kPollMs;
        if (!long_fired && held_ms >= kLongPressMs) {
          long_fired = true;
          push(swapped_ ? HardwareButtonEvent::kMainPage : HardwareButtonEvent::kLightToggle);
        }
      }
    } else {
      if (pressed && !long_fired) {
        push(swapped_ ? HardwareButtonEvent::kNextPage : HardwareButtonEvent::kScreenToggle);
      }
      pressed = false;
      low_samples = 0;
    }

    since_power_poll_ms += kPollMs;
    if (pmu_ != nullptr && since_power_poll_ms >= kPowerKeyPollMs) {
      since_power_poll_ms = 0;
      const PowerKeyPress key = pmu_->consume_power_key_press();
      if (key == PowerKeyPress::kShort) {
        push(swapped_ ? HardwareButtonEvent::kScreenToggle : HardwareButtonEvent::kNextPage);
      } else if (key == PowerKeyPress::kLong) {
        push(swapped_ ? HardwareButtonEvent::kLightToggle : HardwareButtonEvent::kMainPage);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(kPollMs));
  }
#endif
}

}  // namespace printsphere
