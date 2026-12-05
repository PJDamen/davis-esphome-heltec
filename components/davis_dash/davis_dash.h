#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/button/button.h"
#include "esphome/components/time/real_time_clock.h"
#include "esphome/components/web_server_base/web_server_base.h"

namespace esphome {
namespace davis_dash {

static constexpr int NSER = 6;   // temperature, humidity, wind, gust, rain, pressure
static constexpr int NTIER = 4;  // day (5 min), week (30 min), month (2 h), year (1 day)

static constexpr uint16_t TIER_N[NTIER] = {288, 336, 360, 365};
static constexpr uint32_t TIER_STEP[NTIER] = {300, 1800, 7200, 86400};

// Rain statistics that survive a reboot / power cut (counted in bucket tips, 0.2 mm each).
struct RainState {
  uint32_t magic;
  uint32_t total_tips;
  uint32_t today_start, yesterday_start, week_start, month_start, year_start;
  uint32_t day_key, week_key, month_key, year_key;
  uint32_t ring_minute;  // local minute number of the newest ring slot
  uint8_t ring[60];      // tips per minute
  int16_t last_tips;     // last accepted value of the 7-bit counter (-1 = unknown)
};

struct WindBucket {
  uint32_t minute{0};
  float sum{0};
  uint16_t n{0};
  float sx{0}, sy{0};
  float mx{0};
};

struct Tier {
  uint32_t step{0};
  uint16_t n{0};
  int16_t *data{nullptr};  // [NSER][n]
  uint32_t cur{0};
  float acc[NSER];
  uint16_t cnt[NSER];
};

class DavisDash : public Component, public AsyncWebHandler {
 public:
  void set_time(time::RealTimeClock *t) { this->time_ = t; }
  void set_title(const std::string &t) { this->title_ = t; }
  void set_temperature(sensor::Sensor *s) { this->src_[0] = s; }
  void set_humidity(sensor::Sensor *s) { this->src_[1] = s; }
  void set_wind_speed(sensor::Sensor *s) { this->src_[2] = s; }
  void set_wind_gust(sensor::Sensor *s) { this->src_[3] = s; }
  void set_pressure(sensor::Sensor *s) { this->src_[5] = s; }
  void add_tile(sensor::Sensor *s, const std::string &label, const std::string &unit, int decimals) {
    this->tiles_.push_back({s, label, unit, decimals});
  }
  void add_text_tile(text_sensor::TextSensor *s, const std::string &label) {
    this->text_tiles_.push_back({s, label});
  }
  void add_warning(binary_sensor::BinarySensor *s, const std::string &label) {
    this->warnings_.push_back({s, label});
  }

  void add_button(button::Button *b, const std::string &label) { this->buttons_.push_back({b, label}); }

  void setup() override;
  void loop() override;
  void on_shutdown() override;
  float get_setup_priority() const override { return setup_priority::LATE; }

  // --- Called from the radio packet handler ---
  // Feeds the 7-bit rain counter of the ISS through the phantom-rain filter.
  // Returns the rain (mm) that was accepted by this packet (0 when nothing was added).
  float rain_tips(uint8_t tips);
  // Feeds one wind packet (speed m/s, direction degrees).
  void wind_sample(float speed_ms, float dir_deg);

  // --- Rain statistics (mm) ---
  float rain_total_mm() const { return this->rain_.total_tips * 0.2f; }
  float rain_hour_mm() const;
  float rain_today_mm() const { return (this->rain_.total_tips - this->rain_.today_start) * 0.2f; }
  float rain_yesterday_mm() const { return (this->rain_.today_start - this->rain_.yesterday_start) * 0.2f; }
  float rain_week_mm() const { return (this->rain_.total_tips - this->rain_.week_start) * 0.2f; }
  float rain_month_mm() const { return (this->rain_.total_tips - this->rain_.month_start) * 0.2f; }
  float rain_year_mm() const { return (this->rain_.total_tips - this->rain_.year_start) * 0.2f; }

  // --- 10-minute wind values (NAN when there is no data) ---
  float wind10_avg() const;
  float wind10_dir() const;
  float last_dir_{NAN};
  float wind10_gust() const;

  // Value of a history series (scaled back) N minutes ago, NAN when unknown.
  float series_ago(int series, int minutes) const;

  // --- Web handler ---
  bool canHandle(AsyncWebServerRequest *request) const override;
  void handleRequest(AsyncWebServerRequest *request) override;

 protected:
  struct TileDef {
    sensor::Sensor *s;
    std::string label, unit;
    int decimals;
  };
  struct TextTileDef {
    text_sensor::TextSensor *s;
    std::string label;
  };
  struct BtnDef {
    button::Button *b;
    std::string label;
  };
  struct WarnDef {
    binary_sensor::BinarySensor *s;
    std::string label;
  };

  bool local_time_(uint32_t *lepoch) const;
  void roll_(int ti, uint32_t bucket);
  void push_(int ti, const float *agg, uint32_t lepoch);
  void accumulate_(Tier &t, int s, float v);
  float aggregate_(const Tier &t, int s) const;
  void sample_();
  void rain_roll_();
  void save_all_();
  void save_rain_();
  float decode_(int s, int16_t v) const;
  int16_t encode_(int s, float v) const;
  float slot_value_(int ti, int s, uint32_t bucket) const;

  std::string data_json_();
  std::string hist_json_(int ti);

  time::RealTimeClock *time_{nullptr};
  std::string title_;
  sensor::Sensor *src_[NSER]{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
  std::vector<TileDef> tiles_;
  std::vector<TextTileDef> text_tiles_;
  std::vector<WarnDef> warnings_;
  std::vector<BtnDef> buttons_;

  Tier tiers_[NTIER];
  int16_t d0_[NSER][288];
  int16_t d1_[NSER][336];
  int16_t d2_[NSER][360];
  int16_t d3_[NSER][365];

  RainState rain_{};
  ESPPreferenceObject rain_pref_;
  ESPPreferenceObject tier_pref_[NTIER];
  bool rain_dirty_{false};
  uint32_t last_rain_save_{0};
  uint32_t last_hist_save_{0};
  bool hist_dirty_{false};

  // phantom-rain filter
  int held_{-1};
  uint32_t held_ms_{0};

  // 10-minute wind window, one bucket per minute (millis based)
  WindBucket wind_[10];

  uint32_t last_sample_{0};
  uint32_t last_minute_{0};
};

}  // namespace davis_dash
}  // namespace esphome
