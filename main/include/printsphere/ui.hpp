#pragma once

#include <ctime>

#include "printsphere/hardware_buttons.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "lvgl.h"
#include "esp_err.h"
#include "printsphere/config_store.hpp"
#include "printsphere/printer_state.hpp"

namespace printsphere {

enum class ScreenPowerMode : uint8_t {
  kAwake,
  kDimmed,
  kOff,
};

class Ui {
 public:
  // Page layout (left → right):
  //   0:                            printer-selector
  //   1 .. kMaxAmsUnits:            AMS unit pages (only present units enabled)
  //   kPageIdxMain:                 main dashboard
  //   kPageIdxPreview:              clock page (formerly cloud cover preview)
  //   kPageIdxSelfSettings:         display-brightness control + device IP
  static constexpr int kPageIdxPrinterSelect = 0;
  static constexpr int kPageIdxAmsFirst = 1;
  static constexpr int kPageIdxAmsLast = kPageIdxAmsFirst + kMaxAmsUnits - 1;
  static constexpr int kPageIdxMain = kPageIdxAmsLast + 1;
  static constexpr int kPageIdxPreview = kPageIdxMain + 1;
  static constexpr int kPageIdxSelfSettings = kPageIdxPreview + 1;
  static constexpr int kPageIdxLast = kPageIdxSelfSettings;

  void set_display_rotation(DisplayRotation rotation);
  esp_err_t initialize();
  void set_arc_color_scheme(const ArcColorScheme& colors);
  // Wall-clock display format for the ETA row and the big page-2 clock.
  void set_clock_format_24h(bool use_24h);
  // Optional "Layer: X / Y" line under the printer name on the main page.
  void set_show_layer_lines(bool show);
  // side: 0 = auto (right on H2D/X2D), 1 = left, 2 = right.
  void set_ext_spool_prefs(int side, bool show_loaded);
  // Clock page a minute after a print ends; print view while a print runs
  // (immediately when it starts, after a minute without touches otherwise).
  void set_auto_page_enabled(bool enabled) { auto_page_enabled_ = enabled; }
  void set_done_time_enabled(bool enabled) { done_time_enabled_ = enabled; }
  void set_clock_date_enabled(bool enabled) { clock_date_enabled_ = enabled; }
  void set_pause_info_enabled(bool enabled) { pause_info_enabled_ = enabled; }
  void set_error_alert_enabled(bool enabled) { error_alert_enabled_ = enabled; }
  // Tab shown after boot. Must be called before initialize().
  void set_default_screen(DefaultScreen screen);
  void apply_snapshot(const PrinterSnapshot& snapshot);
  // keep_awake: hard wake-lock (provisioning / page transition) —
  //             blocks both dimming and screen-off.
  // print_active: selects the "during print" timeouts instead of the idle
  //               timeouts; dimming/screen-off stay allowed per policy.
  void update_power_save(bool on_battery, bool keep_awake, bool print_active);
  void set_battery_display_policy(const BatteryDisplayPolicy& policy);
  bool is_low_power_mode_active() const;
  ScreenPowerMode screen_power_mode() const { return screen_power_mode_; }
  bool is_config_page_active() const {
    return !page_scrolling_snapshot_.load(std::memory_order_relaxed) &&
           active_page_snapshot_.load(std::memory_order_relaxed) == kPageIdxPrinterSelect;
  }
  bool is_page2_active() const {
    return !page_scrolling_snapshot_.load(std::memory_order_relaxed) &&
           active_page_snapshot_.load(std::memory_order_relaxed) == kPageIdxPreview;
  }
  bool is_page_transition_active() const {
    return page_scrolling_snapshot_.load(std::memory_order_relaxed);
  }
  void set_portal_access_state(bool lock_enabled, bool request_authorized, bool session_active,
                               bool pin_active, const std::string& pin_code,
                               uint32_t pin_remaining_s, uint32_t session_remaining_s);
  bool consume_chamber_light_toggle_request();
  bool has_chamber_light_toggle_request() const { return chamber_light_toggle_requested_.load(); }
  // Pause / resume / stop buttons on the preview page set this request.
  // Application::loop polls it every iteration and dispatches via the LAN /
  // Cloud client. Returns kNone when no command pending. Consuming clears
  // the request atomically.
  PrintCommand consume_print_command_request();
  bool has_print_command_request() const {
    return print_command_request_.load() != static_cast<uint8_t>(PrintCommand::kNone);
  }
  bool consume_portal_unlock_request();

  struct PrinterCardInfo {
    uint8_t index = 0;
    std::string name;
    std::string model;
    std::string host;
    bool active = false;
    bool connected = false;
  };
  void update_printer_cards(const std::vector<PrinterCardInfo>& cards);
  int consume_printer_switch_request();
  void request_wake_display();
  // A side-button action (main loop): next page, main page, screen off / on,
  // or chamber light.
  // A press on a dark screen only wakes it.
  void handle_hardware_button(HardwareButtonEvent event);
  // Applied the next time initialize() runs (i.e. must be called before it).
  // Lets Application seed the display with a brightness value persisted in
  // NVS instead of always booting to a fixed default.
  void set_initial_brightness_percent(int percent);
  // True once after a brightness drag on the self-settings page settles
  // (finger released). Application::loop polls this once per iteration and
  // persists the value via ConfigStore::save_display_brightness_percent().
  // Consuming clears the request.
  bool consume_brightness_save_request(int* out_percent);

 private:
  esp_err_t build_dashboard();
  void apply_ring_visual_locked(const PrinterSnapshot& snapshot);
  void apply_snapshot_locked(const PrinterSnapshot& snapshot, bool force_ring_refresh);
  void apply_page_visibility();
  void apply_logo_visibility();
  void update_page_availability_locked(const PrinterSnapshot& snapshot);
  void note_activity(bool wake_display);
  void wake_display();
  void apply_brightness_policy();
  void set_pager_scroll_locked(bool locked);
  void set_active_page(int page);
  void publish_page_state_snapshot();
  int clamp_enabled_page(int page) const;
  int next_enabled_page(int page, int direction) const;
  int nearest_enabled_page_for_scroll() const;
  bool page_enabled(int page) const;
  lv_obj_t* page_object(int page) const;
  void handle_pager_event(lv_event_t* event);
  void handle_screen_event(lv_event_t* event);
  void handle_logo_event(lv_event_t* event);
  void update_portal_access_visuals_locked();
  void compute_portal_texts_locked();
  void set_brightness_percent(int brightness_percent);
  void stop_ring_animations_locked();
  // Vertical-swipe printer cycling (page-agnostic, disabled on the printer
  // select page and the self-settings page — see handle_screen_event).
  // direction > 0 selects the next configured printer, < 0 the previous one.
  // Returns false (no-op, caller must not show any confirmation) when fewer
  // than two printers are configured.
  bool cycle_active_printer(int direction);
  // Display name of the currently-active entry in last_printer_cards_, or
  // empty when no printers are configured / the cache hasn't populated yet.
  std::string active_printer_name_locked() const;
  // Syncs the self-settings brightness fill bar + percentage label with
  // user_brightness_percent_. Safe to call before the widgets exist.
  void apply_brightness_fill_locked();
  // Build a single AMS-unit page (widgets attached to ams_pages_[unit_idx]).
  // unit_idx 0 also receives the external-spool widgets.
  void build_ams_page(int unit_idx);
  // Apply AMS rendering for a single unit. Called once per visible unit.
  void render_ams_unit(int unit_idx, const PrinterSnapshot& snapshot,
                      bool show_unit_label);
  // Compute per-tray HMS error flags from snapshot.hms_codes.
  // Sets ams_tray_error_[unit][slot] for AMS-class HMS codes.
  void compute_ams_tray_errors(const PrinterSnapshot& snapshot);
  static void ams_error_pulse_timer_cb(lv_timer_t* timer);
  void apply_ams_error_pulse_locked();
  static void pulse_anim_exec_cb(void* var, int32_t scale);
  static void pager_event_cb(lv_event_t* event);
  static void screen_event_cb(lv_event_t* event);
  static void logo_event_cb(lv_event_t* event);
  static void pause_button_event_cb(lv_event_t* event);
  static void stop_button_event_cb(lv_event_t* event);
  void handle_pause_button_event(lv_event_t* event);
  void handle_stop_button_event(lv_event_t* event);
  void update_print_buttons_locked(const PrinterSnapshot& snapshot);
  static void remaining_row_event_cb(lv_event_t* event);
  void handle_remaining_row_click();

  bool initialized_ = false;
  lv_display_t* display_ = nullptr;
  lv_obj_t* screen_ = nullptr;
  lv_obj_t* pager_ = nullptr;
  lv_obj_t* fixed_overlay_ = nullptr;
  lv_obj_t* page0_ = nullptr;
  lv_obj_t* page0_title_ = nullptr;
  lv_obj_t* page0_card_list_ = nullptr;
  lv_obj_t* page0_empty_note_ = nullptr;

  struct PrinterCardWidgets {
    lv_obj_t* card = nullptr;
    lv_obj_t* name_label = nullptr;
    lv_obj_t* model_label = nullptr;
    lv_obj_t* host_label = nullptr;
    lv_obj_t* status_dot = nullptr;
    uint8_t profile_index = 0;
  };
  std::vector<PrinterCardWidgets> page0_cards_;
  std::vector<PrinterCardInfo>    last_printer_cards_;  // change-detection cache
  int pending_printer_switch_ = -1;

  void rebuild_printer_cards_locked(const std::vector<PrinterCardInfo>& cards);
  void replay_card_animations_locked();
  void apply_page0_parallax(bool force = false);
  static void printer_card_click_cb(lv_event_t* event);

  // --- AMS pages (page indices 1..kMaxAmsUnits) ---
  // One page per AMS unit. ams_pages_[0] additionally hosts the external-spool
  // widgets (which dynamically shrink the AMS visualization). Pages 1..3 do not
  // host the external spool.
  lv_obj_t* ams_pages_[kMaxAmsUnits] = {};
  lv_obj_t* ams_unit_label_[kMaxAmsUnits] = {};   // "AMS 1/2/3/4" header (only when count>1)
  lv_obj_t* ams_tray_row_[kMaxAmsUnits] = {};
  lv_obj_t* ams_tray_col_[kMaxAmsUnits][kMaxAmsTrays] = {};
  lv_obj_t* ams_tray_rect_[kMaxAmsUnits][kMaxAmsTrays] = {};
  lv_obj_t* ams_tray_fill_[kMaxAmsUnits][kMaxAmsTrays] = {};   // dark overlay for empty portion
  lv_obj_t* ams_tray_pct_[kMaxAmsUnits][kMaxAmsTrays] = {};    // percentage label inside rect
  lv_obj_t* ams_tray_type_[kMaxAmsUnits][kMaxAmsTrays] = {};
  lv_obj_t* ams_tray_arrow_[kMaxAmsUnits][kMaxAmsTrays] = {};  // triangle indicator below pill
  lv_obj_t* ams_shelf_[kMaxAmsUnits] = {};                     // gray shelf behind upper pills
  lv_obj_t* ams_base_[kMaxAmsUnits] = {};                      // dark base behind lower pills
  lv_obj_t* ams_humidity_drop_[kMaxAmsUnits] = {};
  lv_obj_t* ams_humidity_label_[kMaxAmsUnits] = {};
  lv_obj_t* ams_temp_label_[kMaxAmsUnits] = {};
  lv_obj_t* ams_note_[kMaxAmsUnits] = {};
  // Per-tray HMS/Error indicator state (true → pill gets diamond overlay,
  // arrow shows pulsating red triangle).
  bool ams_tray_error_[kMaxAmsUnits][kMaxAmsTrays] = {};
  // External spool widgets (only on ams_pages_[0]).
  lv_obj_t* ams_ext_col_ = nullptr;
  lv_obj_t* ams_ext_rect_ = nullptr;
  lv_obj_t* ams_ext_type_ = nullptr;
  lv_obj_t* ams_ext_mat_ = nullptr;
  lv_obj_t* ams_ext_arrow_ = nullptr;
  bool ams_ext_spool_shown_ = false;
  // Per-page availability (true if this AMS unit is present on the printer).
  bool ams_unit_present_[kMaxAmsUnits] = {};
  // Pulse animation state for error indicators (single shared timer).
  lv_timer_t* ams_error_pulse_timer_ = nullptr;
  uint32_t ams_error_pulse_phase_ = 0;

  lv_obj_t* page1_ = nullptr;
  lv_obj_t* page2_ = nullptr;
  lv_obj_t* page4_ = nullptr;
  lv_obj_t* status_arc_ = nullptr;
  lv_obj_t* progress_label_ = nullptr;
  lv_obj_t* battery_icon_label_ = nullptr;
  lv_obj_t* battery_pct_label_ = nullptr;
  lv_obj_t* badge_slot_ = nullptr;
  lv_obj_t* logo_badge_ = nullptr;
  lv_obj_t* logo_image_ = nullptr;
  lv_obj_t* status_label_ = nullptr;
  lv_obj_t* detail_label_ = nullptr;
  // Dev-diagnostics build only (PRINTSPHERE_DEV_DIAGNOSTICS=1): CPU%/heap
  // (left) and MCU temperature (right), flanking detail_label_. Stay
  // nullptr and unused in every other build.
  lv_obj_t* dev_stats_left_label_ = nullptr;
  lv_obj_t* dev_stats_right_label_ = nullptr;
  lv_obj_t* layer_label_ = nullptr;
  lv_obj_t* layer_row_ = nullptr;
  lv_obj_t* filament_icon_label_ = nullptr;
  lv_obj_t* filament_value_label_ = nullptr;
  lv_obj_t* nozzle_prefix_label_ = nullptr;
  lv_obj_t* nozzle_value_label_ = nullptr;
  lv_obj_t* nozzle_aux_label_ = nullptr;
  lv_obj_t* bed_prefix_label_ = nullptr;
  lv_obj_t* bed_value_label_ = nullptr;
  lv_obj_t* bed_aux_label_ = nullptr;
  lv_obj_t* remaining_prefix_label_ = nullptr;
  lv_obj_t* remaining_label_ = nullptr;
  lv_obj_t* remaining_row_ = nullptr;
  lv_obj_t* brightness_overlay_ = nullptr;
  lv_obj_t* page2_shell_ = nullptr;
  // Clock page (formerly the cloud-cover preview page) widgets.
  lv_obj_t* page2_time_label_ = nullptr;
  lv_obj_t* page2_remaining_row_ = nullptr;
  lv_obj_t* page2_remaining_prefix_label_ = nullptr;
  lv_obj_t* page2_remaining_label_ = nullptr;
  lv_obj_t* page2_date_label_ = nullptr;
  lv_obj_t* settings_fw_label_ = nullptr;
  lv_obj_t* settings_fw_note_label_ = nullptr;
  // Print-control buttons on the preview page. Visible while a job is in
  // Printing/Paused/Preparing state. The pause button toggles between
  // pause/resume based on lifecycle. The stop button requires LV_EVENT_LONG_PRESSED
  // (~1.5s hold) so a stray tap can't kill a print.
  lv_obj_t* page2_pause_button_ = nullptr;
  lv_obj_t* page2_pause_button_label_ = nullptr;
  lv_obj_t* page2_stop_button_ = nullptr;
  lv_obj_t* page2_stop_button_label_ = nullptr;
  // Self-settings page (kPageIdxSelfSettings): brightness control + IP.
  lv_obj_t* brightness_track_ = nullptr;
  lv_obj_t* brightness_fill_ = nullptr;
  lv_obj_t* settings_brightness_label_ = nullptr;
  lv_obj_t* settings_ip_label_ = nullptr;
  lv_obj_t* portal_hint_label_ = nullptr;
  lv_obj_t* portal_overlay_card_ = nullptr;
  lv_obj_t* portal_overlay_title_ = nullptr;
  lv_obj_t* portal_overlay_value_ = nullptr;
  lv_obj_t* portal_overlay_detail_ = nullptr;
  lv_timer_t* ring_anim_timer_ = nullptr;  // unused, ambient sweep timer removed
  int user_brightness_percent_ = 80;
  int applied_brightness_percent_ = -1;
  // Seeded via set_initial_brightness_percent() before initialize() runs;
  // see that method's comment.
  int initial_brightness_percent_ = 80;
  bool brightness_save_pending_ = false;
  bool gesture_active_ = false;
  bool overlay_visible_ = false;
  bool scrolling_ = false;
  bool deferred_snapshot_pending_ = false;
  bool detail_visible_ = true;
  bool show_logo_ = false;
  bool accent_initialized_ = false;
  // Tracks which of the three progress_label_ styles (default/main/raised —
  // see apply_page_visibility()) is currently applied, so it's only
  // restyled on an actual page-settle transition, not every call.
  int progress_label_style_ = 0;
  bool nozzle_aux_visible_ = false;
  bool bed_aux_visible_ = false;
  bool ring_animation_active_ = false;
  bool swipe_switched_ = false;
  bool pager_scroll_locked_ = false;
  // Toggled by tapping the remaining-time row on page1: when true the row
  // shows the predicted finish wall-clock time instead of the remaining
  // duration. The clock-icon prefix is hidden in ETA mode to make room.
  bool show_eta_ = false;
  uint8_t active_ring_anim_kind_ = 0;
  uint32_t pulse_base_hex_ = 0;
  bool pulse_both_parts_ = false;
  lv_coord_t gesture_start_x_ = 0;
  lv_coord_t gesture_start_y_ = 0;
  int gesture_start_brightness_ = 80;
  bool brightness_bar_drag_ = false;  // finger went down on the brightness bar
  int brightness_bar_step_ = 0;       // -10 / +10 when it went down on - or +
  lv_obj_t* brightness_minus_label_ = nullptr;
  lv_obj_t* brightness_title_label_ = nullptr;
  lv_obj_t* brightness_plus_label_ = nullptr;
  void set_brightness_from_bar_x_locked(int x);
  int active_page_ = 0;
  // Page the current swipe gesture started on; used for the page-advance
  // threshold decision when the finger is released (handle_pager_event).
  int scroll_origin_page_ = 0;
  std::atomic<int> active_page_snapshot_{0};
  std::atomic<bool> page_scrolling_snapshot_{false};
  int last_parallax_clamped_ = -1;
  ArcColorScheme arc_colors_{};
  uint32_t last_accent_hex_ = 0;
  uint32_t last_ring_main_hex_ = UINT32_MAX;
  uint32_t last_ring_indicator_hex_ = UINT32_MAX;
  uint32_t last_ring_text_hex_ = UINT32_MAX;
  uint32_t last_rendered_ams_signature_ = UINT32_MAX;
  std::atomic<uint32_t> last_activity_tick_ms_{0};
  ScreenPowerMode screen_power_mode_ = ScreenPowerMode::kAwake;
  // Set by the PWR button; update_power_save keeps the screen off until a
  // touch, a button or a print-state change wakes it.
  std::atomic<bool> manual_screen_off_{false};
  std::string last_ui_status_;
  bool last_print_active_ = false;
  std::string last_diag_status_;
  std::string last_diag_detail_;
  std::string last_diag_stage_;
  bool logo_clickable_ = false;
  bool logo_recolor_enabled_ = false;
  uint32_t logo_recolor_hex_ = 0;
  bool portal_lock_enabled_ = true;
  bool portal_request_authorized_ = false;
  bool portal_session_active_ = false;
  bool portal_pin_active_ = false;
  uint64_t portal_hint_boot_ms_ = 0;
  uint32_t portal_pin_remaining_s_ = 0;
  uint32_t portal_session_remaining_s_ = 0;
  std::string portal_pin_code_;
  std::string portal_hint_text_;
  std::string portal_overlay_title_text_;
  std::string portal_overlay_value_text_;
  std::string portal_overlay_detail_text_;
  std::atomic<bool> chamber_light_toggle_requested_{false};
  std::atomic<uint8_t> print_command_request_{static_cast<uint8_t>(PrintCommand::kNone)};
  std::atomic<bool> portal_unlock_requested_{false};
  PrinterSnapshot deferred_snapshot_{};
  PrinterSnapshot last_snapshot_{};
  DisplayRotation display_rotation_ = DisplayRotation::k0;
  BatteryDisplayPolicy battery_display_policy_{};
  bool clock_format_24h_ = true;
  bool show_layer_lines_ = false;
  int ext_spool_side_pref_ = 0;
  bool ext_spool_show_loaded_ = true;
  bool ams_ext_spool_right_ = false;
  bool auto_page_enabled_ = false;
  bool done_time_enabled_ = false;
  bool clock_date_enabled_ = false;
  bool pause_info_enabled_ = true;
  uint16_t pace_layer_ = 0;  // layer pace for the planned-pause countdown
  std::time_t pace_time_ = 0;
  bool error_alert_enabled_ = false;
  bool error_alert_active_ = false;
  lv_obj_t* pause_label_ = nullptr;
  uint32_t pause_label_hex_ = 0;
  void error_alert_check_locked(const PrinterSnapshot& snapshot);
  std::time_t done_at_ = 0;          // when the current job was seen to finish
  bool done_seen_active_ = false;
  bool auto_page_was_active_ = false;
  uint32_t auto_page_finished_ms_ = 0;
  void auto_page_check_locked(const PrinterSnapshot& snapshot);
  DefaultScreen default_screen_ = DefaultScreen::kMain;
  // True while the configured default screen is the AMS tab but no AMS unit
  // has been reported yet (AMS pages only become enabled once the first
  // snapshot with AMS data arrives). Cleared on the first jump to the AMS
  // tab, on any user touch, or once kDefaultScreenAmsWaitMs has elapsed.
  bool default_screen_pending_ = false;
  uint64_t default_screen_deadline_ms_ = 0;
  int default_screen_page_locked() const;
};

}  // namespace printsphere
