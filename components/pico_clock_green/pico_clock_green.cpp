// Display scanning is adapted from the Waveshare Pico-Clock-Green demo.
// Portions: Copyright (c) 2020 Raspberry Pi (Trading) Ltd., BSD-3-Clause.
// See THIRD_PARTY_NOTICES.md for the license terms.
#include "pico_clock_green.h"

#include <Arduino.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "esphome/core/log.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"

namespace esphome {
namespace pico_clock_green {

static const char *const TAG = "pico_clock_green";

static constexpr uint8_t PIN_SET = 2;
static constexpr uint8_t PIN_UP = 17;
static constexpr uint8_t PIN_DOWN = 15;
static constexpr uint8_t PIN_BUZZER = 14;
static constexpr uint8_t PIN_OE = 13;
static constexpr uint8_t PIN_DATA = 11;
static constexpr uint8_t PIN_CLOCK = 10;
static constexpr uint8_t PIN_LATCH = 12;
static constexpr uint8_t PIN_ROW_A0 = 16;
static constexpr uint8_t PIN_ROW_A1 = 18;
static constexpr uint8_t PIN_ROW_A2 = 22;
static constexpr uint8_t PIN_LIGHT = 26;
static constexpr uint32_t ROW_INTERVAL_US = 1000;
static constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;
static constexpr uint32_t ALARM_SNOOZE_MS = 9UL * 60UL * 1000UL;
static constexpr uint32_t CLOCK_UPDATE_INTERVAL_MS = 1000;
static constexpr uint32_t MARQUEE_STEP_MS = 100;
static constexpr size_t MAX_MESSAGE_LENGTH = 140;
static constexpr uint8_t DISPLAY_WIDTH = 32;
static constexpr uint8_t DISPLAY_HEIGHT = 7;
static constexpr uint8_t DISPLAY_OFFSET_X = 2;
static constexpr uint8_t FIRST_DIGIT_X = 3;
static constexpr uint8_t SECOND_DIGIT_X = 7;
static constexpr uint8_t SEPARATOR_X = 11;
static constexpr uint8_t THIRD_DIGIT_X = 13;
static constexpr uint8_t FOURTH_DIGIT_X = 17;
static constexpr uint16_t PWM_WRAP = 999;

void PicoClockGreen::setup() {
  const uint8_t output_pins[] = {PIN_BUZZER, PIN_OE, PIN_DATA, PIN_CLOCK, PIN_LATCH,
                                 PIN_ROW_A0, PIN_ROW_A1, PIN_ROW_A2};
  for (uint8_t pin : output_pins) {
    pinMode(pin, OUTPUT);
  }
  pinMode(PIN_SET, INPUT_PULLUP);
  pinMode(PIN_UP, INPUT_PULLUP);
  pinMode(PIN_DOWN, INPUT_PULLUP);
  analogReadResolution(12);

  digitalWrite(PIN_OE, HIGH);
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LATCH, LOW);
  const uint slice = pwm_gpio_to_slice_num(PIN_OE);
  pwm_config config = pwm_get_default_config();
  pwm_config_set_clkdiv(&config, 8.0f);
  pwm_config_set_wrap(&config, PWM_WRAP);
  pwm_config_set_output_polarity(&config, false, true);
  pwm_init(slice, &config, false);
  pwm_set_gpio_level(PIN_OE, 0);
  gpio_set_function(PIN_OE, GPIO_FUNC_PWM);
  pwm_set_enabled(slice, true);

  if (!add_repeating_timer_us(-static_cast<int64_t>(ROW_INTERVAL_US), scan_callback_, this, &this->scan_timer_)) {
    ESP_LOGE(TAG, "Failed to start display scan timer");
    this->mark_failed();
    return;
  }
  for (ButtonState &button : this->buttons_) {
    button.raw_changed_ms = millis();
  }

  ESP_LOGCONFIG(TAG, "Pico-Clock-Green display and buttons initialized");
}

void PicoClockGreen::loop() {
  const uint32_t now_ms = millis();
  if (now_ms - this->last_button_poll_ms_ >= 10) {
    this->last_button_poll_ms_ = now_ms;
    this->update_buttons_(now_ms);
  }
  if (now_ms - this->last_clock_update_ms_ >= CLOCK_UPDATE_INTERVAL_MS) {
    this->last_clock_update_ms_ = now_ms;
    this->update_clock_();
  }
  if (now_ms - this->last_light_sample_ms_ >= 1000) {
    this->last_light_sample_ms_ = now_ms;
    this->update_brightness_();
  }

  if (this->snooze_pending_ && static_cast<int32_t>(now_ms - this->snooze_deadline_ms_) >= 0) {
    this->snooze_pending_ = false;
    this->start_alarm_();
  }

  this->update_marquee_(now_ms);
  digitalWrite(PIN_BUZZER, this->alarm_ringing_ ? HIGH : LOW);
}

void PicoClockGreen::dump_config() {
  ESP_LOGCONFIG(TAG, "Pico-Clock-Green:");
  ESP_LOGCONFIG(TAG, "  DS3231 RTC: %s", this->rtc_ == nullptr ? "not configured" : "configured");
  ESP_LOGCONFIG(TAG, "  Display: GPIO 10-13, row select GPIO 16/18/22");
  ESP_LOGCONFIG(TAG, "  Buttons: SET GPIO 2, UP GPIO 17, DOWN GPIO 15");
  ESP_LOGCONFIG(TAG, "  Ambient light ADC: GPIO 26");
}

void PicoClockGreen::set_manual_brightness(uint8_t value) {
  this->manual_brightness_ = std::max<uint8_t>(10, std::min<uint8_t>(100, value));
  if (!this->auto_brightness_) {
    this->effective_brightness_ = this->manual_brightness_;
  }
}

void PicoClockGreen::set_alarm_enabled(bool enabled) {
  this->alarm_enabled_ = enabled;
  if (!enabled) {
    this->alarm_ringing_ = false;
    this->snooze_pending_ = false;
  }
}

void PicoClockGreen::set_alarm_hour(uint8_t hour) {
  if (hour <= 23) {
    this->alarm_hour_ = hour;
  }
}

void PicoClockGreen::set_alarm_minute(uint8_t minute) {
  if (minute <= 59) {
    this->alarm_minute_ = minute;
  }
}

void PicoClockGreen::snooze() {
  if (this->alarm_ringing_) {
    this->alarm_ringing_ = false;
    this->snooze_pending_ = true;
    this->snooze_deadline_ms_ = millis() + ALARM_SNOOZE_MS;
    ESP_LOGI(TAG, "Alarm snoozed for 9 minutes");
  }
}

void PicoClockGreen::send_message(const std::string &message) {
  this->last_message_ = sanitize_message_(message);
  this->read_last_message();
}

void PicoClockGreen::read_last_message() {
  if (this->last_message_.empty()) {
    this->start_marquee_("No message");
    return;
  }
  this->start_marquee_(this->last_message_);
}

void PicoClockGreen::set_weather_condition(const std::string &condition) {
  this->weather_condition_ = format_weather_condition_(condition);
}

void PicoClockGreen::set_weather_temperature(float temperature) {
  if (!std::isfinite(temperature)) {
    this->weather_temperature_valid_ = false;
    return;
  }
  this->weather_temperature_ = temperature;
  this->weather_temperature_valid_ = true;
}

void PicoClockGreen::set_weather_temperature_unit(const std::string &unit) {
  this->weather_source_fahrenheit_ = unit.find('F') != std::string::npos || unit.find('f') != std::string::npos;
}

void PicoClockGreen::set_temperature_unit_fahrenheit(bool enabled) {
  this->temperature_unit_fahrenheit_ = enabled;
}

void PicoClockGreen::show_weather() {
  std::string weather = this->weather_condition_.empty() ? "Weather unavailable" : this->weather_condition_;
  if (this->weather_temperature_valid_) {
    const float celsius =
        this->weather_source_fahrenheit_ ? (this->weather_temperature_ - 32.0f) * 5.0f / 9.0f
                                         : this->weather_temperature_;
    const float display_temperature =
        this->temperature_unit_fahrenheit_ ? celsius * 9.0f / 5.0f + 32.0f : celsius;
    char temperature[16];
    std::snprintf(temperature, sizeof(temperature), "%d%c%c",
                  static_cast<int>(std::lround(display_temperature)), 0xB0,
                  this->temperature_unit_fahrenheit_ ? 'F' : 'C');
    weather += " ";
    weather += temperature;
  }
  this->start_marquee_(weather);
}

void PicoClockGreen::update_clock_() {
  if (this->rtc_ == nullptr) {
    return;
  }

  uint8_t raw[ds3231::DS3231Component::CALENDAR_LEN];
  if (!this->rtc_->read_calendar(raw)) {
    this->clear_frame_();
    this->draw_character_(FIRST_DIGIT_X, '-');
    this->draw_character_(SECOND_DIGIT_X, '-');
    this->draw_character_(THIRD_DIGIT_X, '-');
    this->draw_character_(FOURTH_DIGIT_X, '-');
    this->draw_character_(SEPARATOR_X, ':');
    this->publish_frame_();
    return;
  }

  const ESPTime utc_time = time::decode_bcd_calendar<time::DS_BCD_CALENDAR>(raw);
  if (!utc_time.is_valid(false, false)) {
    this->clear_frame_();
    this->draw_character_(FIRST_DIGIT_X, '-');
    this->draw_character_(SECOND_DIGIT_X, '-');
    this->draw_character_(THIRD_DIGIT_X, '-');
    this->draw_character_(FOURTH_DIGIT_X, '-');
    this->draw_character_(SEPARATOR_X, ':');
    this->publish_frame_();
    return;
  }
  const ESPTime now = ESPTime::from_epoch_local(utc_time.timestamp);
  if (!now.is_valid()) {
    this->clear_frame_();
    this->draw_character_(FIRST_DIGIT_X, '-');
    this->draw_character_(SECOND_DIGIT_X, '-');
    this->draw_character_(THIRD_DIGIT_X, '-');
    this->draw_character_(FOURTH_DIGIT_X, '-');
    this->draw_character_(SEPARATOR_X, ':');
    this->publish_frame_();
    return;
  }

  const int32_t date = now.year * 10000 + now.month * 100 + now.day_of_month;
  const int64_t minute = static_cast<int64_t>(date) * 1440 + now.hour * 60 + now.minute;
  if (minute != this->last_checked_alarm_minute_) {
    this->last_checked_alarm_minute_ = minute;
    if (this->alarm_enabled_ && now.hour == this->alarm_hour_ && now.minute == this->alarm_minute_ &&
        date != this->last_alarm_date_) {
      this->last_alarm_date_ = date;
      this->snooze_pending_ = false;
      this->start_alarm_();
    }
  }

  this->update_display_(now);
  this->publish_frame_();
}

void PicoClockGreen::update_display_(const ESPTime &now) {
  if (this->marquee_active_) {
    this->render_marquee_();
    return;
  }

  const uint32_t now_ms = millis();
  if (static_cast<int32_t>(now_ms - this->date_overlay_until_ms_) < 0) {
    this->render_date_(now);
  } else {
    this->render_time_(now);
  }

  if (this->alarm_enabled_ && (!this->alarm_ringing_ || (now.second % 2 == 0))) {
    this->frame_[0][1] |= 0x03;
  }
  if (this->auto_brightness_) {
    this->frame_[0][7] |= 0x03;
  }
  switch (now.day_of_week) {
    case 1: this->frame_[2][0] |= 0x60; break;
    case 2: this->frame_[0][0] |= 0x18; break;
    case 3: this->frame_[0][0] |= 0xC0; break;
    case 4: this->frame_[1][0] |= 0x06; break;
    case 5: this->frame_[1][0] |= 0x30; break;
    case 6: this->frame_[1][0] |= 0x80; this->frame_[2][0] |= 0x01; break;
    case 7: this->frame_[2][0] |= 0x0C; break;
  }
}

void PicoClockGreen::render_time_(const ESPTime &now) {
  this->clear_frame_();
  uint8_t hour = now.hour;
  if (this->use_12_hour_) {
    hour %= 12;
    if (hour == 0) {
      hour = 12;
    }
  }

  this->draw_character_(FIRST_DIGIT_X, static_cast<char>('0' + hour / 10));
  this->draw_character_(SECOND_DIGIT_X, static_cast<char>('0' + hour % 10));
  this->draw_character_(SEPARATOR_X, ':');
  this->draw_character_(THIRD_DIGIT_X, static_cast<char>('0' + now.minute / 10));
  this->draw_character_(FOURTH_DIGIT_X, static_cast<char>('0' + now.minute % 10));

  if (this->use_12_hour_) {
    this->frame_[0][4] |= now.hour >= 12 ? 0x02 : 0x01;
  }
}

void PicoClockGreen::render_date_(const ESPTime &now) {
  this->clear_frame_();
  this->draw_character_(FIRST_DIGIT_X, static_cast<char>('0' + now.month / 10));
  this->draw_character_(SECOND_DIGIT_X, static_cast<char>('0' + now.month % 10));
  this->draw_pixel_(SEPARATOR_X + DISPLAY_OFFSET_X, 3);
  this->draw_character_(THIRD_DIGIT_X, static_cast<char>('0' + now.day_of_month / 10));
  this->draw_character_(FOURTH_DIGIT_X, static_cast<char>('0' + now.day_of_month % 10));
}

void PicoClockGreen::clear_frame_() {
  std::memset(this->frame_, 0, sizeof(this->frame_));
}

void PicoClockGreen::draw_character_(uint8_t x, char character) {
  static const uint8_t digit_rows[10][5] = {
      {0x07, 0x05, 0x05, 0x05, 0x07},
      {0x02, 0x06, 0x02, 0x02, 0x07},
      {0x07, 0x01, 0x07, 0x04, 0x07},
      {0x07, 0x01, 0x07, 0x01, 0x07},
      {0x05, 0x05, 0x07, 0x01, 0x01},
      {0x07, 0x04, 0x07, 0x01, 0x07},
      {0x07, 0x04, 0x07, 0x05, 0x07},
      {0x07, 0x01, 0x02, 0x02, 0x02},
      {0x07, 0x05, 0x07, 0x05, 0x07},
      {0x07, 0x05, 0x07, 0x01, 0x07},
  };

  const uint8_t *rows = nullptr;
  static const uint8_t dash_rows[5] = {0, 0, 0x07, 0, 0};
  if (character >= '0' && character <= '9') {
    rows = digit_rows[character - '0'];
  } else if (character == '-') {
    rows = dash_rows;
  }

  const uint8_t origin = x + DISPLAY_OFFSET_X;
  if (character == ':') {
    this->draw_pixel_(origin, 2);
    this->draw_pixel_(origin, 4);
    return;
  }
  if (rows == nullptr) {
    return;
  }

  for (uint8_t y = 0; y < 5; y++) {
    for (uint8_t column = 0; column < 3; column++) {
      if ((rows[y] & (1U << (2 - column))) != 0) {
        this->draw_pixel_(origin + column, y + 1);
      }
    }
  }
}

void PicoClockGreen::start_marquee_(const std::string &text) {
  this->marquee_text_ = text;
  this->marquee_offset_ = DISPLAY_WIDTH;
  this->marquee_active_ = !text.empty();
  this->last_marquee_step_ms_ = millis();
  if (this->marquee_active_) {
    this->render_marquee_();
    this->publish_frame_();
  }
}

void PicoClockGreen::update_marquee_(uint32_t now_ms) {
  if (!this->marquee_active_ || now_ms - this->last_marquee_step_ms_ < MARQUEE_STEP_MS) {
    return;
  }
  this->last_marquee_step_ms_ = now_ms;
  this->marquee_offset_--;
  const int16_t text_width = static_cast<int16_t>(this->marquee_text_.size() * 6);
  if (this->marquee_offset_ < -text_width) {
    this->marquee_active_ = false;
    this->last_clock_update_ms_ = 0;
    return;
  }
  this->render_marquee_();
  this->publish_frame_();
}

void PicoClockGreen::render_marquee_() {
  static const uint8_t font[37][5] = {
      {0x00, 0x00, 0x00, 0x00, 0x00},
      {0x3E, 0x51, 0x49, 0x45, 0x3E},
      {0x00, 0x42, 0x7F, 0x40, 0x00},
      {0x42, 0x61, 0x51, 0x49, 0x46},
      {0x21, 0x41, 0x45, 0x4B, 0x31},
      {0x18, 0x14, 0x12, 0x7F, 0x10},
      {0x27, 0x45, 0x45, 0x45, 0x39},
      {0x3C, 0x4A, 0x49, 0x49, 0x30},
      {0x01, 0x71, 0x09, 0x05, 0x03},
      {0x36, 0x49, 0x49, 0x49, 0x36},
      {0x06, 0x49, 0x49, 0x29, 0x1E},
      {0x7E, 0x11, 0x11, 0x11, 0x7E},
      {0x7F, 0x49, 0x49, 0x49, 0x36},
      {0x3E, 0x41, 0x41, 0x41, 0x22},
      {0x7F, 0x41, 0x41, 0x22, 0x1C},
      {0x7F, 0x49, 0x49, 0x49, 0x41},
      {0x7F, 0x09, 0x09, 0x09, 0x01},
      {0x3E, 0x41, 0x49, 0x49, 0x7A},
      {0x7F, 0x08, 0x08, 0x08, 0x7F},
      {0x00, 0x41, 0x7F, 0x41, 0x00},
      {0x20, 0x40, 0x41, 0x3F, 0x01},
      {0x7F, 0x08, 0x14, 0x22, 0x41},
      {0x7F, 0x40, 0x40, 0x40, 0x40},
      {0x7F, 0x02, 0x0C, 0x02, 0x7F},
      {0x7F, 0x04, 0x08, 0x10, 0x7F},
      {0x3E, 0x41, 0x41, 0x41, 0x3E},
      {0x7F, 0x09, 0x09, 0x09, 0x06},
      {0x3E, 0x41, 0x51, 0x21, 0x5E},
      {0x7F, 0x09, 0x19, 0x29, 0x46},
      {0x46, 0x49, 0x49, 0x49, 0x31},
      {0x01, 0x01, 0x7F, 0x01, 0x01},
      {0x3F, 0x40, 0x40, 0x40, 0x3F},
      {0x1F, 0x20, 0x40, 0x20, 0x1F},
      {0x3F, 0x40, 0x38, 0x40, 0x3F},
      {0x63, 0x14, 0x08, 0x14, 0x63},
      {0x07, 0x08, 0x70, 0x08, 0x07},
      {0x61, 0x51, 0x49, 0x45, 0x43},
  };
  static const uint8_t degree[5] = {0x00, 0x05, 0x07, 0x05, 0x00};

  this->clear_frame_();
  for (size_t index = 0; index < this->marquee_text_.size(); index++) {
    const uint8_t raw = static_cast<uint8_t>(this->marquee_text_[index]);
    const char character = raw >= 'a' && raw <= 'z' ? static_cast<char>(raw - 'a' + 'A') : static_cast<char>(raw);
    const uint8_t *columns = nullptr;
    if (character >= '0' && character <= '9') {
      columns = font[character - '0' + 1];
    } else if (character >= 'A' && character <= 'Z') {
      columns = font[character - 'A' + 11];
    } else if (raw == 0xB0) {
      columns = degree;
    }
    if (columns == nullptr) {
      continue;
    }
    const int16_t origin = this->marquee_offset_ + static_cast<int16_t>(index * 6);
    for (uint8_t column = 0; column < 5; column++) {
      for (uint8_t y = 0; y < 7; y++) {
        const int16_t x = origin + column;
        if (x >= 0 && x < DISPLAY_WIDTH && (columns[column] & (1U << y)) != 0) {
          this->draw_pixel_(static_cast<uint8_t>(x), y);
        }
      }
    }
  }
}

std::string PicoClockGreen::sanitize_message_(const std::string &text) {
  std::string sanitized;
  sanitized.reserve(std::min(text.size(), MAX_MESSAGE_LENGTH));
  for (char value : text.substr(0, MAX_MESSAGE_LENGTH)) {
    const uint8_t character = static_cast<uint8_t>(value);
    if (character == ' ' || (character >= '0' && character <= '9') ||
        (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z')) {
      sanitized.push_back(value);
    }
  }
  return sanitized;
}

std::string PicoClockGreen::format_weather_condition_(const std::string &condition) {
  static const struct {
    const char *state;
    const char *label;
  } conditions[] = {
      {"clear-night", "Clear night"},  {"cloudy", "Cloudy"},
      {"fog", "Foggy"},                {"hail", "Hail"},
      {"lightning", "Lightning"},      {"lightning-rainy", "Thunderstorms"},
      {"partlycloudy", "Mostly cloudy"},
      {"pouring", "Heavy rain"},       {"rainy", "Rainy"},
      {"snowy", "Snowy"},              {"snowy-rainy", "Wintry mix"},
      {"sunny", "Sunny"},              {"windy", "Windy"},
      {"windy-variant", "Windy"},      {"exceptional", "Weather alert"},
  };
  for (const auto &mapping : conditions) {
    if (condition == mapping.state) {
      return mapping.label;
    }
  }
  if (condition == "unknown" || condition == "unavailable") {
    return "Weather unavailable";
  }

  std::string result = sanitize_message_(condition);
  if (!result.empty()) {
    result[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(result[0])));
  }
  return result;
}

void PicoClockGreen::draw_pixel_(uint8_t x, uint8_t y) {
  if (x >= DISPLAY_WIDTH || y >= DISPLAY_HEIGHT) {
    return;
  }
  this->frame_[x / 8][y + 1] |= static_cast<uint8_t>(1U << (x % 8));
}

void PicoClockGreen::publish_frame_() {
  // The timer interrupt must never scan a partially rendered frame.
  const uint32_t interrupts = save_and_disable_interrupts();
  std::memcpy(this->scan_frame_, this->frame_, sizeof(this->frame_));
  restore_interrupts(interrupts);
}

bool PicoClockGreen::scan_callback_(repeating_timer_t *timer) {
  static_cast<PicoClockGreen *>(timer->user_data)->refresh_display_();
  return true;
}

void PicoClockGreen::refresh_display_() {
  // SIO keeps OE high while the next row is shifted and selected.
  gpio_set_function(PIN_OE, GPIO_FUNC_SIO);
  for (uint8_t group = 0; group < 4; group++) {
    uint8_t value = this->scan_frame_[group][this->scan_row_];
    for (uint8_t bit = 0; bit < 8; bit++) {
      gpio_put(PIN_CLOCK, false);
      gpio_put(PIN_DATA, (value & 0x01) != 0);
      value >>= 1;
      gpio_put(PIN_CLOCK, true);
    }
  }
  gpio_put(PIN_LATCH, true);
  gpio_put(PIN_LATCH, false);
  gpio_put(PIN_ROW_A0, (this->scan_row_ & 0x01) != 0);
  gpio_put(PIN_ROW_A1, (this->scan_row_ & 0x02) != 0);
  gpio_put(PIN_ROW_A2, (this->scan_row_ & 0x04) != 0);
  pwm_set_gpio_level(PIN_OE, (PWM_WRAP + 1) * this->effective_brightness_ / 100);
  gpio_set_function(PIN_OE, GPIO_FUNC_PWM);
  this->scan_row_ = (this->scan_row_ + 1) & 0x07;
}

void PicoClockGreen::update_buttons_(uint32_t now_ms) {
  const uint8_t pins[3] = {PIN_SET, PIN_UP, PIN_DOWN};
  const bool alarm_was_ringing = this->alarm_ringing_;
  for (uint8_t index = 0; index < 3; index++) {
    ButtonState &button = this->buttons_[index];
    const bool raw_pressed = digitalRead(pins[index]) == LOW;
    if (raw_pressed != button.raw_pressed) {
      button.raw_pressed = raw_pressed;
      button.raw_changed_ms = now_ms;
    }
    if (raw_pressed == button.pressed || now_ms - button.raw_changed_ms < BUTTON_DEBOUNCE_MS) {
      continue;
    }

    button.pressed = raw_pressed;
    if (button.pressed) {
      button.consumed_by_alarm = alarm_was_ringing;
      if (button.consumed_by_alarm) {
        this->snooze();
      }
    } else if (!button.consumed_by_alarm) {
      this->handle_button_release_(index);
    }
  }
}

void PicoClockGreen::handle_button_release_(uint8_t index) {
  if (this->alarm_ringing_) {
    this->snooze();
    return;
  }

  switch (this->button_actions_[index]) {
    case ButtonAction::HOUR_FORMAT:
      this->set_12_hour(!this->is_12_hour());
      break;
    case ButtonAction::ALARM_TOGGLE:
      this->set_alarm_enabled(!this->alarm_enabled());
      break;
    case ButtonAction::BRIGHTNESS_UP:
      this->set_auto_brightness(false);
      this->set_manual_brightness(std::min<int>(100, this->manual_brightness_ + 10));
      break;
    case ButtonAction::BRIGHTNESS_DOWN:
      this->set_auto_brightness(false);
      this->set_manual_brightness(std::max<int>(10, this->manual_brightness_ - 10));
      break;
    case ButtonAction::BRIGHTNESS_AUTO:
      this->set_auto_brightness(!this->auto_brightness_);
      if (!this->auto_brightness_) {
        this->effective_brightness_ = this->manual_brightness_;
      }
      break;
    case ButtonAction::SHOW_DATE:
      this->date_overlay_until_ms_ = millis() + 5000;
      break;
    case ButtonAction::READ_LAST_MESSAGE:
      this->read_last_message();
      break;
    case ButtonAction::CHECK_WEATHER:
      this->show_weather();
      break;
  }
}

void PicoClockGreen::update_brightness_() {
  if (!this->auto_brightness_) {
    this->effective_brightness_ = this->manual_brightness_;
    return;
  }

  const uint16_t reading = analogRead(PIN_LIGHT);
  this->effective_brightness_ = static_cast<uint8_t>(10 + ((4095UL - reading) * 90UL) / 4095UL);
}

void PicoClockGreen::start_alarm_() {
  if (this->alarm_enabled_) {
    this->alarm_ringing_ = true;
    ESP_LOGI(TAG, "Alarm is ringing");
  }
}

}  // namespace pico_clock_green
}  // namespace esphome
