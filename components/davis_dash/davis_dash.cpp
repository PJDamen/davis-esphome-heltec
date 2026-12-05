#include "davis_dash.h"
#include "dash_html.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome {
namespace davis_dash {

static const char *const TAG = "davis_dash";

static constexpr uint32_t RAIN_MAGIC = 0xDA515A01;
static constexpr uint32_t HIST_MAGIC = 0xDA515B01;
static constexpr uint32_t PREF_KEY_RAIN = 0xDA510010;
static constexpr uint32_t PREF_KEY_TIER = 0xDA510020;

// Phantom-rain filter (same rules as the Universal Weather Node: at most 8 tips per packet,
// at most 50 tips per minute for a confirmed jump).
static constexpr int MAX_TIPS_PER_PACKET = 8;
static constexpr int MAX_TIPS_PER_MINUTE = 50;

enum Kind : uint8_t { K_MEAN, K_MAX, K_SUM };
static const Kind KIND[NSER] = {K_MEAN, K_MEAN, K_MEAN, K_MAX, K_SUM, K_MEAN};
static const float SCALE[NSER] = {100.0f, 100.0f, 100.0f, 100.0f, 100.0f, 100.0f};
static const float OFFSET[NSER] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 900.0f};

float DavisDash::decode_(int s, int16_t v) const {
  if (v == INT16_MIN)
    return NAN;
  return v / SCALE[s] + OFFSET[s];
}

int16_t DavisDash::encode_(int s, float v) const {
  if (std::isnan(v))
    return INT16_MIN;
  float x = roundf((v - OFFSET[s]) * SCALE[s]);
  if (x > 32767.0f)
    x = 32767.0f;
  if (x < -32767.0f)
    x = -32767.0f;
  return (int16_t) x;
}

bool DavisDash::local_time_(uint32_t *lepoch) const {
  if (this->time_ == nullptr)
    return false;
  ESPTime now = this->time_->now();
  if (!now.is_valid())
    return false;
  uint32_t epoch = (uint32_t) now.timestamp;
  int sod = now.hour * 3600 + now.minute * 60 + now.second;
  int diff = sod - (int) (epoch % 86400);
  if (diff < -43200)
    diff += 86400;
  if (diff > 50400)
    diff -= 86400;
  *lepoch = epoch + diff;
  return true;
}

void DavisDash::setup() {
  this->tiers_[0].data = &this->d0_[0][0];
  this->tiers_[1].data = &this->d1_[0][0];
  this->tiers_[2].data = &this->d2_[0][0];
  this->tiers_[3].data = &this->d3_[0][0];
  for (int ti = 0; ti < NTIER; ti++) {
    Tier &t = this->tiers_[ti];
    t.step = TIER_STEP[ti];
    t.n = TIER_N[ti];
    for (int i = 0; i < NSER * t.n; i++)
      t.data[i] = INT16_MIN;
    for (int s = 0; s < NSER; s++) {
      t.acc[s] = 0;
      t.cnt[s] = 0;
    }
  }

  // Rain state
  this->rain_pref_ = global_preferences->make_preference<RainState>(PREF_KEY_RAIN);
  RainState loaded{};
  if (this->rain_pref_.load(&loaded) && loaded.magic == RAIN_MAGIC) {
    this->rain_ = loaded;
    ESP_LOGI(TAG, "Rain state restored: total %.1f mm, today %.1f mm", this->rain_total_mm(),
             this->rain_today_mm());
  } else {
    memset(&this->rain_, 0, sizeof(this->rain_));
    this->rain_.magic = RAIN_MAGIC;
    this->rain_.last_tips = -1;
    ESP_LOGI(TAG, "No stored rain state; starting at 0 mm");
  }

  // History tiers: blob = magic, cur, data
  for (int ti = 0; ti < NTIER; ti++) {
    Tier &t = this->tiers_[ti];
    size_t bytes = 8 + sizeof(int16_t) * NSER * t.n;
    this->tier_pref_[ti] = global_preferences->make_preference(bytes, PREF_KEY_TIER + ti);
    std::vector<uint8_t> buf(bytes);
    if (this->tier_pref_[ti].load(buf.data(), bytes)) {
      uint32_t magic, cur;
      memcpy(&magic, buf.data(), 4);
      memcpy(&cur, buf.data() + 4, 4);
      if (magic == HIST_MAGIC) {
        memcpy(t.data, buf.data() + 8, sizeof(int16_t) * NSER * t.n);
        t.cur = cur;
        // The partly filled bucket was lost with the reboot
        for (int s = 0; s < NSER; s++)
          t.data[s * t.n + (t.cur % t.n)] = INT16_MIN;
        ESP_LOGI(TAG, "History tier %d restored", ti);
      }
    }
  }

  web_server_base::global_web_server_base->add_handler(this);
  this->last_hist_save_ = millis();
  this->last_rain_save_ = millis();
}

void DavisDash::on_shutdown() {
  this->save_rain_();
  this->save_all_();
}

void DavisDash::save_rain_() {
  this->rain_.magic = RAIN_MAGIC;
  this->rain_pref_.save(&this->rain_);
  global_preferences->sync();
  this->rain_dirty_ = false;
  this->last_rain_save_ = millis();
}

void DavisDash::save_all_() {
  for (int ti = 0; ti < NTIER; ti++) {
    Tier &t = this->tiers_[ti];
    size_t bytes = 8 + sizeof(int16_t) * NSER * t.n;
    std::vector<uint8_t> buf(bytes);
    uint32_t magic = HIST_MAGIC;
    memcpy(buf.data(), &magic, 4);
    memcpy(buf.data() + 4, &t.cur, 4);
    memcpy(buf.data() + 8, t.data, sizeof(int16_t) * NSER * t.n);
    this->tier_pref_[ti].save(buf.data(), bytes);
  }
  global_preferences->sync();
  this->hist_dirty_ = false;
  this->last_hist_save_ = millis();
}

void DavisDash::loop() {
  uint32_t now = millis();
  if (now - this->last_sample_ >= 30000) {
    this->last_sample_ = now;
    this->sample_();
  }
  if (now - this->last_minute_ >= 60000) {
    this->last_minute_ = now;
    this->rain_roll_();
  }
  // Rain: at most one flash write per 10 minutes (and one before every planned reboot)
  if (this->rain_dirty_ && now - this->last_rain_save_ > 600000)
    this->save_rain_();
  // History: once per hour
  if (this->hist_dirty_ && now - this->last_hist_save_ > 3600000)
    this->save_all_();
}

// ---------------------------------------------------------------- rain

void DavisDash::rain_roll_() {
  uint32_t le;
  if (!this->local_time_(&le))
    return;
  RainState &r = this->rain_;
  uint32_t days = le / 86400;
  time_t tt = le;
  struct tm tmv;
  gmtime_r(&tt, &tmv);
  uint32_t wk = (days + 3) / 7;  // weeks start on Monday
  uint32_t mk = tmv.tm_year * 12 + tmv.tm_mon;
  uint32_t yk = tmv.tm_year;

  if (r.day_key == 0) {
    r.today_start = r.yesterday_start = r.week_start = r.month_start = r.year_start = r.total_tips;
    r.day_key = days;
    r.week_key = wk;
    r.month_key = mk;
    r.year_key = yk;
    this->rain_dirty_ = true;
  }
  if (days != r.day_key) {
    r.yesterday_start = (days == r.day_key + 1) ? r.today_start : r.total_tips;
    r.today_start = r.total_tips;
    r.day_key = days;
    this->rain_dirty_ = true;
  }
  if (wk != r.week_key) {
    r.week_start = r.total_tips;
    r.week_key = wk;
    this->rain_dirty_ = true;
  }
  if (mk != r.month_key) {
    r.month_start = r.total_tips;
    r.month_key = mk;
    this->rain_dirty_ = true;
  }
  if (yk != r.year_key) {
    r.year_start = r.total_tips;
    r.year_key = yk;
    this->rain_dirty_ = true;
  }

  // Minute ring for "rain in the last hour"
  uint32_t minute = le / 60;
  if (r.ring_minute == 0 || minute < r.ring_minute) {
    r.ring_minute = minute;
  } else if (minute != r.ring_minute) {
    uint32_t steps = std::min<uint32_t>(minute - r.ring_minute, 60);
    for (uint32_t k = 1; k <= steps; k++)
      r.ring[(r.ring_minute + k) % 60] = 0;
    r.ring_minute = minute;
    this->rain_dirty_ = true;
  }
}

float DavisDash::rain_hour_mm() const {
  uint32_t sum = 0;
  for (int i = 0; i < 60; i++)
    sum += this->rain_.ring[i];
  return sum * 0.2f;
}

float DavisDash::rain_tips(uint8_t raw) {
  RainState &r = this->rain_;
  int t = raw & 0x7F;
  if (r.last_tips < 0) {
    r.last_tips = t;
    this->rain_dirty_ = true;
    return 0.0f;
  }
  uint32_t now = millis();
  int d = (t - r.last_tips) & 0x7F;
  int add = 0;

  if (this->held_ >= 0) {
    int dh = (t - this->held_) & 0x7F;
    if (dh <= MAX_TIPS_PER_PACKET) {
      // The counter continues from the held value: the jump was real (rain) or a counter reset
      int jump = (this->held_ - r.last_tips) & 0x7F;
      uint32_t minutes = std::max<uint32_t>(1, (now - this->held_ms_ + 59999) / 60000);
      if (jump <= 64 && jump <= (int) (MAX_TIPS_PER_MINUTE * minutes)) {
        add += jump;
        ESP_LOGW(TAG, "Rain jump of %d tips confirmed", jump);
      } else {
        ESP_LOGW(TAG, "Rain counter jump of %d tips treated as counter reset", jump);
      }
      add += dh;
      r.last_tips = t;
      this->held_ = -1;
    } else if (d <= MAX_TIPS_PER_PACKET) {
      // The counter continues from the old value: the held value was corrupt
      ESP_LOGW(TAG, "Held rain counter value %d dropped as corrupt", this->held_);
      add += d;
      r.last_tips = t;
      this->held_ = -1;
    } else {
      this->held_ = t;
      this->held_ms_ = now;
    }
  } else if (d <= MAX_TIPS_PER_PACKET) {
    add = d;
    r.last_tips = t;
  } else {
    ESP_LOGW(TAG, "Implausible rain counter jump %d -> %d held until the next packet", r.last_tips, t);
    this->held_ = t;
    this->held_ms_ = now;
  }

  if (add > 0) {
    r.total_tips += add;
    int slot = r.ring_minute % 60;
    r.ring[slot] = (uint8_t) std::min<int>(255, r.ring[slot] + add);
    this->rain_dirty_ = true;
  }
  return add * 0.2f;
}

// ---------------------------------------------------------------- wind (10 minutes)

void DavisDash::wind_sample(float speed_ms, float dir_deg) {
  if (std::isnan(speed_ms))
    return;
  if (!std::isnan(dir_deg))
    this->last_dir_ = dir_deg;
  uint32_t minute = millis() / 60000 + 1;  // +1 so that minute 0 never equals the initial value
  WindBucket &b = this->wind_[minute % 10];
  if (b.minute != minute) {
    b = WindBucket();
    b.minute = minute;
  }
  b.sum += speed_ms;
  b.n++;
  if (speed_ms > b.mx)
    b.mx = speed_ms;
  if (!std::isnan(dir_deg)) {
    float rad = dir_deg * (float) M_PI / 180.0f;
    b.sx += speed_ms * sinf(rad);
    b.sy += speed_ms * cosf(rad);
  }
}

float DavisDash::wind10_avg() const {
  uint32_t minute = millis() / 60000 + 1;
  float sum = 0;
  uint32_t n = 0;
  for (const auto &b : this->wind_) {
    if (b.n > 0 && minute - b.minute < 10) {
      sum += b.sum;
      n += b.n;
    }
  }
  return n ? sum / n : NAN;
}

float DavisDash::wind10_dir() const {
  uint32_t minute = millis() / 60000 + 1;
  float sx = 0, sy = 0;
  for (const auto &b : this->wind_) {
    if (b.n > 0 && minute - b.minute < 10) {
      sx += b.sx;
      sy += b.sy;
    }
  }
  if (fabsf(sx) < 0.01f && fabsf(sy) < 0.01f)
    return this->last_dir_;  // windstil: laatste vaanrichting (NAN als nog nooit ontvangen)
  float deg = atan2f(sx, sy) * 180.0f / (float) M_PI;
  if (deg < 0)
    deg += 360.0f;
  return deg;
}

float DavisDash::wind10_gust() const {
  uint32_t minute = millis() / 60000 + 1;
  float mx = NAN;
  for (const auto &b : this->wind_) {
    if (b.n > 0 && minute - b.minute < 10) {
      if (std::isnan(mx) || b.mx > mx)
        mx = b.mx;
    }
  }
  return mx;
}

// ---------------------------------------------------------------- history

void DavisDash::accumulate_(Tier &t, int s, float v) {
  switch (KIND[s]) {
    case K_MEAN:
      t.acc[s] += v;
      t.cnt[s]++;
      break;
    case K_MAX:
      if (t.cnt[s] == 0 || v > t.acc[s])
        t.acc[s] = v;
      t.cnt[s] = 1;
      break;
    case K_SUM:
      t.acc[s] += v;
      t.cnt[s] = 1;
      break;
  }
}

float DavisDash::aggregate_(const Tier &t, int s) const {
  if (t.cnt[s] == 0)
    return NAN;
  if (KIND[s] == K_MEAN)
    return t.acc[s] / t.cnt[s];
  return t.acc[s];
}

void DavisDash::roll_(int ti, uint32_t bucket) {
  Tier &t = this->tiers_[ti];
  if (t.cur == 0 || bucket < t.cur) {
    if (t.cur == 0) {
      t.cur = bucket;
      for (int s = 0; s < NSER; s++) {
        t.acc[s] = 0;
        t.cnt[s] = 0;
      }
    }
    return;
  }
  if (bucket == t.cur)
    return;

  // Close the current bucket
  float agg[NSER];
  bool any = false;
  for (int s = 0; s < NSER; s++) {
    agg[s] = this->aggregate_(t, s);
    t.data[s * t.n + (t.cur % t.n)] = this->encode_(s, agg[s]);
    if (!std::isnan(agg[s]))
      any = true;
  }
  this->hist_dirty_ = true;
  if (ti + 1 < NTIER && any)
    this->push_(ti + 1, agg, t.cur * t.step);

  // Gap: empty buckets
  uint32_t gap = bucket - t.cur - 1;
  if (gap > t.n)
    gap = t.n;
  for (uint32_t k = 1; k <= gap; k++)
    for (int s = 0; s < NSER; s++)
      t.data[s * t.n + ((t.cur + k) % t.n)] = INT16_MIN;

  for (int s = 0; s < NSER; s++) {
    t.acc[s] = 0;
    t.cnt[s] = 0;
  }
  t.cur = bucket;
}

void DavisDash::push_(int ti, const float *agg, uint32_t lepoch) {
  Tier &t = this->tiers_[ti];
  this->roll_(ti, lepoch / t.step);
  for (int s = 0; s < NSER; s++)
    if (!std::isnan(agg[s]))
      this->accumulate_(t, s, agg[s]);
}

void DavisDash::sample_() {
  uint32_t le;
  if (!this->local_time_(&le))
    return;
  for (int ti = 0; ti < NTIER; ti++)
    this->roll_(ti, le / this->tiers_[ti].step);
  Tier &t0 = this->tiers_[0];

  for (int s = 0; s < NSER; s++) {
    if (s == 4)
      continue;
    sensor::Sensor *src = this->src_[s];
    if (src == nullptr || !src->has_state() || std::isnan(src->state))
      continue;
    this->accumulate_(t0, s, src->state);
  }
  // Rain per bucket = tips since the previous sample
  static uint32_t last_tips = UINT32_MAX;
  if (last_tips != UINT32_MAX && this->rain_.total_tips >= last_tips)
    this->accumulate_(t0, 4, (this->rain_.total_tips - last_tips) * 0.2f);
  last_tips = this->rain_.total_tips;
}

float DavisDash::slot_value_(int ti, int s, uint32_t bucket) const {
  const Tier &t = this->tiers_[ti];
  if (t.cur == 0 || bucket > t.cur || t.cur - bucket >= t.n)
    return NAN;
  if (bucket == t.cur)
    return this->aggregate_(t, s);
  return this->decode_(s, t.data[s * t.n + (bucket % t.n)]);
}

float DavisDash::series_ago(int series, int minutes) const {
  const Tier &t = this->tiers_[0];
  if (t.cur == 0)
    return NAN;
  uint32_t back = minutes / 5;
  if (back > t.cur)
    return NAN;
  return this->slot_value_(0, series, t.cur - back);
}

// ---------------------------------------------------------------- web

bool DavisDash::canHandle(AsyncWebServerRequest *request) const {
  char buf[AsyncWebServerRequest::URL_BUF_SIZE];
  StringRef u = request->url_to(buf);
  std::string url(u.c_str(), u.size());
  if (request->method() == HTTP_POST)
    return url == "/api/press";
  if (request->method() != HTTP_GET)
    return false;
  return url == "/dash" || url == "/api/data" || url == "/api/hist";
}

static void append_num(std::string &out, float v, int dec) {
  if (std::isnan(v) || std::isinf(v)) {
    out += "null";
    return;
  }
  char b[24];
  snprintf(b, sizeof(b), "%.*f", dec, v);
  out += b;
}

static void append_str(std::string &out, const std::string &s) {
  out += '"';
  for (char c : s) {
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if ((unsigned char) c >= 0x20) {
      out += c;
    }
  }
  out += '"';
}

std::string DavisDash::data_json_() {
  std::string o;
  o.reserve(1024);
  o += "{\"title\":";
  append_str(o, this->title_);
  o += ",\"tiles\":[";
  bool first = true;
  for (auto &t : this->tiles_) {
    if (!first)
      o += ',';
    first = false;
    o += "{\"l\":";
    append_str(o, t.label);
    o += ",\"u\":";
    append_str(o, t.unit);
    o += ",\"v\":";
    append_num(o, t.s->has_state() ? t.s->state : NAN, t.decimals);
    o += '}';
  }
  o += "],\"txt\":[";
  first = true;
  for (auto &t : this->text_tiles_) {
    if (!first)
      o += ',';
    first = false;
    o += "{\"l\":";
    append_str(o, t.label);
    o += ",\"v\":";
    append_str(o, t.s->has_state() ? t.s->state : std::string("-"));
    o += '}';
  }
  o += "],\"warn\":[";
  first = true;
  for (auto &w : this->warnings_) {
    if (!first)
      o += ',';
    first = false;
    o += "{\"l\":";
    append_str(o, w.label);
    o += ",\"on\":";
    o += (w.s->has_state() && w.s->state) ? "true" : "false";
    o += '}';
  }
  o += "],\"btn\":[";
  first = true;
  for (auto &b : this->buttons_) {
    if (!first)
      o += ',';
    first = false;
    append_str(o, b.label);
  }
  o += "]}";
  return o;
}

std::string DavisDash::hist_json_(int ti) {
  uint32_t le;
  if (this->local_time_(&le))
    for (int i = 0; i < NTIER; i++)
      this->roll_(i, le / this->tiers_[i].step);
  const Tier &t = this->tiers_[ti];
  std::string o;
  o.reserve(NSER * t.n * 7 + 128);
  o += "{\"step\":";
  o += std::to_string(t.step);
  o += ",\"n\":";
  o += std::to_string(t.n);
  o += ",\"end\":";
  o += std::to_string(t.cur * t.step);
  o += ",\"s\":[";
  for (int s = 0; s < NSER; s++) {
    if (s)
      o += ',';
    o += '[';
    for (int i = 0; i < t.n; i++) {
      if (i)
        o += ',';
      int64_t bucket = (int64_t) t.cur + 1 + i - t.n;  // oldest first
      float v = (t.cur == 0 || bucket < 1) ? NAN : this->slot_value_(ti, s, (uint32_t) bucket);
      append_num(o, v, 2);
    }
    o += ']';
  }
  o += "]}";
  return o;
}

void DavisDash::handleRequest(AsyncWebServerRequest *request) {
  char buf[AsyncWebServerRequest::URL_BUF_SIZE];
  StringRef u = request->url_to(buf);
  std::string url(u.c_str(), u.size());

  if (url == "/api/press") {
    std::string a = request->arg("i");
    int i = a.empty() ? -1 : atoi(a.c_str());
    if (i < 0 || i >= (int) this->buttons_.size()) {
      request->send(request->beginResponse(400, "text/plain", "bad index"));
      return;
    }
    this->buttons_[i].b->press();
    request->send(request->beginResponse(200, "text/plain", "ok"));
    return;
  }
  if (url == "/dash") {
    AsyncWebServerResponse *resp =
        request->beginResponse(200, "text/html", reinterpret_cast<const uint8_t *>(DASH_HTML), sizeof(DASH_HTML) - 1);
    request->send(resp);
    return;
  }
  if (url == "/api/data") {
    request->send(request->beginResponse(200, "application/json", this->data_json_()));
    return;
  }
  // /api/hist?r=d|w|m|y
  std::string r = request->arg("r");
  int ti = 0;
  if (r == "w")
    ti = 1;
  else if (r == "m")
    ti = 2;
  else if (r == "y")
    ti = 3;
  request->send(request->beginResponse(200, "application/json", this->hist_json_(ti)));
}

}  // namespace davis_dash
}  // namespace esphome
