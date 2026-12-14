// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_power.h
// Created:     2026-12-14
// Description: hal::Power from an ADC1 reading of the 4xAA pack through the
//              120k/100k divider. Averages eight samples; uses the factory
//              calibration when the chip has it. No charging detection on this
//              board (alkaline/NiMH cells), so charging is always false.
// ---------------------------------------------------------------------------
#pragma once
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_oneshot.h"
#include "hal/power.h"

namespace phone::esp {

class EspPower final : public hal::Power {
 public:
  bool init();
  hal::BatteryStatus read() const override;

 private:
  adc_oneshot_unit_handle_t unit_{nullptr};
  adc_cali_handle_t cali_{nullptr};
  adc_channel_t channel_{ADC_CHANNEL_6};
};

}  // namespace phone::esp
