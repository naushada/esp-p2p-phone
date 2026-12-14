#include "esp_power.h"

#include "esp_log.h"
#include "pins.h"

namespace phone::esp {

bool EspPower::init() {
  adc_unit_t unit;
  if (adc_oneshot_io_to_channel(kBatteryAdc, &unit, &channel_) != ESP_OK || unit != ADC_UNIT_1) return false;
  adc_oneshot_unit_init_cfg_t u{};
  u.unit_id = ADC_UNIT_1;
  if (adc_oneshot_new_unit(&u, &unit_) != ESP_OK) return false;
  adc_oneshot_chan_cfg_t c{};
  c.atten = ADC_ATTEN_DB_12;
  c.bitwidth = ADC_BITWIDTH_DEFAULT;
  if (adc_oneshot_config_channel(unit_, channel_, &c) != ESP_OK) return false;
#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
  adc_cali_line_fitting_config_t cali{};
  cali.unit_id = ADC_UNIT_1;
  cali.atten = ADC_ATTEN_DB_12;
  cali.bitwidth = ADC_BITWIDTH_DEFAULT;
  if (adc_cali_create_scheme_line_fitting(&cali, &cali_) != ESP_OK) cali_ = nullptr;
#endif
  return true;
}

hal::BatteryStatus EspPower::read() const {
  hal::BatteryStatus s;
  if (!unit_) return s;
  long sum = 0;
  int n = 0;
  for (int i = 0; i < 8; ++i) {
    int raw = 0;
    if (adc_oneshot_read(unit_, channel_, &raw) == ESP_OK) {
      sum += raw;
      ++n;
    }
  }
  if (n == 0) return s;
  const int raw = static_cast<int>(sum / n);
  int pinMv = raw * 3300 / 4095;  // uncalibrated estimate
  if (cali_) adc_cali_raw_to_voltage(cali_, raw, &pinMv);
  s.millivolts = pinMv * kBatteryDividerNum / kBatteryDividerDen;
  return s;
}

}  // namespace phone::esp
