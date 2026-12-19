#pragma once

#include "esphome/components/ds3231/ds3231.h"
#include "esphome/components/time/real_time_clock.h"
#include "esphome/core/component.h"
#include "pico/time.h"

#include <string>

namespace esphome {
namespace pico_clock_green {

enum class ButtonAction : uint8_t {
  HOUR_FORMAT,
  ALARM_TOGGLE,
  BRIGHTNESS_UP,
  BRIGHTNESS_DOWN,
  BRIGHTNESS_AUTO,
  SHOW_DATE,
  READ_LAST_MESSAGE,
  CHECK_WEATHER,
};

class PicoClockGreen : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;

  void set_rtc_hub(ds3231::DS3231Component *rtc) { this->rtc_ = rtc; }
  void set_12_hour(bool enabled) { this->use_12_hour_ = enabled; }
  bool is_12_hour() const { return this->use_12_hour_; }
  void set_auto_brightness(bool enabled) { this->auto_brightness_ = enabled; }
  bool auto_brightness_enabled() const { return this->auto_brightness_; }
  void set_manual_brightness(uint8_t value);
  uint8_t manual_brightness() const { return this->manual_brightness_; }
  uint8_t effective_brightness() const { return this->effective_brightness_; }
  void set_alarm_enabled(bool enabled);
  bool alarm_enabled() const { return this->alarm_enabled_; }
  void set_alarm_hour(uint8_t hour);
  uint8_t alarm_hour() const { return this->alarm_hour_; }
  void set_alarm_minute(uint8_t minute);
  uint8_t alarm_minute() const { return this->alarm_minute_; }
  bool alarm_ringing() const { return this->alarm_ringing_; }
  void snooze();
  void set_button_action(uint8_t index, ButtonAction action) { this->button_actions_[index] = action; }
  void send_message(const std::string &message);
  void read_last_message();
  void set_weather_condition(const std::string &condition);
  void set_weather_temperature(float temperature);
  void set_weather_temperature_unit(const std::string &unit);
  void set_temperature_unit_fahrenheit(bool enabled);
  void show_weather();

 protected:
  struct ButtonState {
    bool raw_pressed{false};
    bool pressed{false};
    bool consumed_by_alarm{false};
    uint32_t raw_changed_ms{0};
  };

  void update_clock_();
  void update_display_(const ESPTime &now);
  void render_time_(const ESPTime &now);
  void render_date_(const ESPTime &now);
  void clear_frame_();
  void draw_character_(uint8_t x, char character);
  void draw_pixel_(uint8_t x, uint8_t y);
  void publish_frame_();
  static bool scan_callback_(repeating_timer_t *timer);
  void refresh_display_();
  void update_buttons_(uint32_t now_ms);
  void handle_button_release_(uint8_t index);
  void update_brightness_();
  void start_alarm_();
  void start_marquee_(const std::string &text);
  void update_marquee_(uint32_t now_ms);
  void render_marquee_();
  static std::string sanitize_message_(const std::string &text);
  static std::string format_weather_condition_(const std::string &condition);

  ds3231::DS3231Component *rtc_{nullptr};
  uint8_t frame_[4][8]{};
  uint8_t scan_frame_[4][8]{};
  repeating_timer_t scan_timer_{};
  ButtonState buttons_[3]{};
  ButtonAction button_actions_[3]{
      ButtonAction::SHOW_DATE, ButtonAction::ALARM_TOGGLE, ButtonAction::BRIGHTNESS_AUTO};
  std::string last_message_;
  std::string marquee_text_;
  std::string weather_condition_;
  float weather_temperature_{0.0f};
  bool weather_temperature_valid_{false};
  bool weather_source_fahrenheit_{false};
  uint8_t scan_row_{0};
  uint8_t manual_brightness_{60};
  volatile uint8_t effective_brightness_{60};
  uint8_t alarm_hour_{7};
  uint8_t alarm_minute_{0};
  bool use_12_hour_{false};
  bool auto_brightness_{false};
  bool alarm_enabled_{false};
  bool alarm_ringing_{false};
  bool snooze_pending_{false};
  uint32_t last_button_poll_ms_{0};
  uint32_t last_clock_update_ms_{0};
  uint32_t last_light_sample_ms_{0};
  uint32_t date_overlay_until_ms_{0};
  uint32_t snooze_deadline_ms_{0};
  uint32_t last_marquee_step_ms_{0};
  int16_t marquee_offset_{0};
  bool marquee_active_{false};
  bool temperature_unit_fahrenheit_{false};
  int32_t last_alarm_date_{-1};
  int64_t last_checked_alarm_minute_{-1};
};

}  // namespace pico_clock_green
}  // namespace esphome
