// Copyright 2024 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

/**
 * @brief This example demonstrates Zigbee temperature and humidity sensor Sleepy device.
 *
 * The example demonstrates how to use Zigbee library to create an end device temperature and humidity sensor.
 * The sensor is a Zigbee end device, which is reporting data to the Zigbee network.
 *
 * Proper Zigbee mode must be selected in Tools->Zigbee mode
 * and also the correct partition scheme must be selected in Tools->Partition Scheme.
 *
 * Please check the README.md for instructions and more detailed description.
 *
 * Created by Jan Procházka (https://github.com/P-R-O-C-H-Y/)
 */

// Modified Gary Oliver <go@aerodesic.com> to use DHT11 sensor

#ifndef ZIGBEE_MODE_ED
#error "Zigbee end device mode is not selected in Tools->Zigbee mode"
#endif

#include "Zigbee.h"
#include "DHTesp.h"

#define USE_GLOBAL_ON_RESPONSE_CALLBACK 1  // Set to 0 to use local callback specified directly for the endpoint.

#define ENABLE_EXTERNAL_ANTENNA 1

#define BATTERY_LION            1
#define BATTERY_LIFEPO4         2
#define BATTERY_TYPE            BATTERY_LION
//#define BATTERY_TYPE            BATTERY_LIFEPO4

/* Zigbee temperature + humidity sensor configuration */
#define TEMP_SENSOR_ENDPOINT_NUMBER 10

#define uS_TO_S_FACTOR 1000000ULL /* Conversion factor for micro seconds to seconds */
#define TIME_TO_SLEEP  355        /* Every6 minutes (.1 hour) */
#define REPORT_TIMEOUT 1000       /* Timeout for response from coordinator in ms */

#define BUTTON  BOOT_PIN

ZigbeeTempSensor zbTempSensor = ZigbeeTempSensor(TEMP_SENSOR_ENDPOINT_NUMBER);

uint8_t dataToSend = 2;  // Temperature and humidity values are reported in same endpoint, so 2 values are reported
bool resend = false;

/************************ Callbacks *****************************/
#if USE_GLOBAL_ON_RESPONSE_CALLBACK
void onGlobalResponse(zb_cmd_type_t command, esp_zb_zcl_status_t status, uint8_t endpoint, uint16_t cluster) {
#ifdef DEBUG_TRACE
  Serial.printf("Global response command: %d, status: %s, endpoint: %d, cluster: 0x%04x\r\n", command, esp_zb_zcl_status_to_name(status), endpoint, cluster);
#endif
  if ((command == ZB_CMD_REPORT_ATTRIBUTE) && (endpoint == TEMP_SENSOR_ENDPOINT_NUMBER)) {
    switch (status) {
      case ESP_ZB_ZCL_STATUS_SUCCESS: dataToSend--; break;
      case ESP_ZB_ZCL_STATUS_FAIL:    resend = true; break;
      default:                        break;  // add more statuses like ESP_ZB_ZCL_STATUS_INVALID_VALUE, ESP_ZB_ZCL_STATUS_TIMEOUT etc.
    }
  }
}
#else
void onResponse(zb_cmd_type_t command, esp_zb_zcl_status_t status) {
#ifdef DEBUG_TRACE
  Serial.printf("Response command: %d, status: %s\r\n", command, esp_zb_zcl_status_to_name(status));
#endif
  if (command == ZB_CMD_REPORT_ATTRIBUTE) {
    switch (status) {
      case ESP_ZB_ZCL_STATUS_SUCCESS: dataToSend--; break;
      case ESP_ZB_ZCL_STATUS_FAIL:    resend = true; break;
      default:                        break;  // add more statuses like ESP_ZB_ZCL_STATUS_INVALID_VALUE, ESP_ZB_ZCL_STATUS_TIMEOUT etc.
    }
  }
}
#endif


/************************ Temp sensor *****************************/
#define DHT_PIN   17
bool readDHT(float *temperature, float *humidity) {
  bool success;

#if 1
  DHTesp dht;

  dht.setup(DHT_PIN, DHTesp::DHT22);
#ifdef DEBUG_TRACE
	Serial.println("DHT initiated");
#endif

  TempAndHumidity values = dht.getTempAndHumidity();
  
  // Check if any reads failed and exit early (to try again).
	if (dht.getStatus() != 0) {
		Serial.println("DHT22 error status: " + String(dht.getStatusString()));

		success = false;
	} else {
    *temperature = values.temperature;
    *humidity = values.humidity;
    success = true;
  }
#else
  // Replace with I2C reading code...
  *temperature = 35.0;
  *humidity = 55.5;
  success = true;
#endif

  return success;
}

#define BATPIN 0 // Or the appropriate ADC pin you're using

#if BATTERY_TYPE == BATTERY_LION
  // 3.7 V Li-Ion battery voltage
  const float minVoltage = 3.0;
  const float maxVoltage = 4.0;
#elif BATTERY_TYPE == BATTERY_LIFEPO4
  // 3.6 V LiFePO4 battery voltage
  const float minVoltage = 3.0;
  const float maxVoltage = 3.6;
#else
  #error Battery type is not specified
#endif

// Mapp float values to percentage
uint8_t mapFloat(float x, float in_min, float in_max) {
  float val = ((x - in_min) * 100.0) / (in_max - in_min);
  if (val < 0) {
    val = 0;
  } else if (val > 100) {
    val = 100;
  }
  return (uint8_t) val;
}


// Get battery voltage en V
float getVbatt() {
  uint32_t Vbatt = 0;

  analogSetPinAttenuation(BATPIN, ADC_11db);

  for (int i = 0; i < 16; i++) {
    Vbatt += analogReadMilliVolts(BATPIN);  // Read and accumulate ADC voltage
  }

  return ((2.0 * ((Vbatt  + 8)/ 16)) / 1000.0);  // Adjust for 1:2 divider and convert to volts
}

static void meausureAndSleep(void *arg) {
  // Measure temperature sensor value
  float temperature;
  float humidity;

  if (!readDHT(&temperature, &humidity)) {
    // If error, return as -1 values
    temperature = -1;
    humidity = -1;
  }

  // Measure battery voltage
  float vBat = getVbatt();
  uint8_t percentage = mapFloat(vBat, minVoltage, maxVoltage);

#ifdef DEBUG_TRACE
  Serial.printf("Battery: %.2fV (%d%%)\n", vBat, percentage);
#endif

  // Update battery percentage
  zbTempSensor.setBatteryPercentage(percentage);

  // Update temperature and humidity values in Temperature sensor EP
  zbTempSensor.setTemperature(temperature);
  zbTempSensor.setHumidity(humidity);

  // Report temperature and humidity values
  zbTempSensor.report();  // reports temperature and humidity values (if humidity sensor is not added, only temperature is reported)
  zbTempSensor.reportBatteryPercentage();

#ifdef DEBUG_TRACE
  Serial.printf("Reported temperature: %.2f°C, Humidity: %.2f%%\r\n", temperature, humidity);
#endif


  // Report the battery percentage to the network
  unsigned long startTime = millis();
  const unsigned long timeout = REPORT_TIMEOUT;

#ifdef DEBUG_TRACE
  Serial.printf("Waiting for data report to be confirmed \r\n");
#endif
  // Wait until data was successfully sent
  int tries = 0;
  const int maxTries = 3;
  while (dataToSend != 0 && tries < maxTries) {
    if (resend) {
#ifdef DEBUG_TRACE
      Serial.println("Resending data on failure!");
#endif
      resend = false;
      dataToSend = 2;
      zbTempSensor.report();  // report again
      zbTempSensor.reportBatteryPercentage();
    }
    if (millis() - startTime >= timeout) {
#ifdef DEBUG_TRACE
      Serial.println("\nReport timeout! Report Again");
#endif
      dataToSend = 2;
      zbTempSensor.report();  // report again
      zbTempSensor.reportBatteryPercentage();
      startTime = millis();
      tries++;
    }
#ifdef DEBUG_TRACE
    Serial.printf(".");
#endif
    delay(50);  // 50ms delay to avoid busy-waiting
  }

  // Put device to deep sleep after data was sent successfully or timeout
#ifdef DEBUG_TRACE
  Serial.println("Going to sleep now");
#endif
  esp_deep_sleep_start();
}

/********************* Arduino functions **************************/
void setup() {
  Serial.begin(115200);

  // Init button switch
  pinMode(BUTTON, INPUT_PULLUP);
 
  // Configure A0 as ADC input for reading battery voltage
  pinMode(BATPIN, INPUT);

  // Configure the wake up source and set to wake up every 5 seconds
  esp_sleep_enable_timer_wakeup(TIME_TO_SLEEP * uS_TO_S_FACTOR);

  // Optional: set Zigbee device name and model
  zbTempSensor.setManufacturerAndModel("Aerodesic", "DHT22 Temp/Rh");

  // Set minimum and maximum temperature measurement value (10-50°C is default range for chip temperature measurement)
  zbTempSensor.setMinMaxValue(-40, 80);

  // Set tolerance for temperature measurement in °C (lowest possible value is 0.01°C)
  zbTempSensor.setTolerance(0.5);

  // Set power source to battery, battery percentage and battery voltage (now 100% and 3.5V for demonstration)
  // The value can be also updated by calling zbTempSensor.setBatteryPercentage(percentage) or zbTempSensor.setBatteryVoltage(voltage) anytime after Zigbee.begin()
  zbTempSensor.setPowerSource(ZB_POWER_SOURCE_BATTERY, 100, (int) (maxVoltage*10));

  // Add humidity cluster to the temperature sensor device with min, max and tolerance values
  zbTempSensor.addHumiditySensor(0, 100, 1);

  // Set callback for default response to handle status of reported data, there are 2 options.

#if USE_GLOBAL_ON_RESPONSE_CALLBACK
  // Global callback for all endpoints with more params to determine the endpoint and cluster in the callback function.
  Zigbee.onGlobalDefaultResponse(onGlobalResponse);
#else
  // Callback specified for endpoint
  zbTempSensor.onDefaultResponse(onResponse);
#endif

  // Add endpoint to Zigbee Core
  Zigbee.addEndpoint(&zbTempSensor);

  // Create a custom Zigbee configuration for End Device with keep alive 10s to avoid interference with reporting data
  esp_zb_cfg_t zigbeeConfig = ZIGBEE_DEFAULT_ED_CONFIG();
  zigbeeConfig.nwk_cfg.zed_cfg.keep_alive = 10000;

  // For battery powered devices, it can be better to set timeout for Zigbee Begin to lower value to save battery
  // If the timeout has been reached, the network channel mask will be reset and the device will try to connect again after reset (scanning all channels)
  Zigbee.setTimeout(10000);  // Set timeout for Zigbee Begin to 10s (default is 30s)

#if ENABLE_EXTERNAL_ANTENNA
    // Enabling external antenna
    pinMode(3, OUTPUT);
    digitalWrite(3, LOW);//turn on this function
    delay(100);
    pinMode(14, OUTPUT);
    digitalWrite(14, HIGH);//use external antenna
    log_v("External antenna enabled");
#endif

  // When all EPs are registered, start Zigbee in End Device mode
  if (!Zigbee.begin(&zigbeeConfig, false)) {
#ifdef DEBUG_TRACE
    Serial.println("Zigbee failed to start!");
    Serial.println("Rebooting...");
#endif
    ESP.restart();  // If Zigbee failed to start, reboot the device and try again
  }
#ifdef DEBUG_TRACE
  Serial.println("Connecting to network");
#endif
  while (!Zigbee.connected()) {
#ifdef DEBUG_TRACE
    Serial.print(".");
#endif
    delay(100);
  }
#ifdef DEBUG_TRACE
  Serial.println();
  Serial.println("Successfully connected to Zigbee network");
#endif

  // Start Temperature sensor reading task
  xTaskCreate(meausureAndSleep, "temp_sensor_update", 4096, NULL, 10, NULL);
}

void loop() {
  // Checking button for factory reset
  if (digitalRead(BUTTON) == LOW) {  // Push button pressed
    // Key debounce handling
    delay(100);
    int startTime = millis();
    while (digitalRead(BUTTON) == LOW) {
      delay(50);
      if ((millis() - startTime) > 10000) {
        // If key pressed for more than 10secs, factory reset Zigbee and reboot
        Serial.println("Resetting Zigbee to factory and rebooting in 1s.");
        delay(1000);
        // Optional set reset in factoryReset to false, to not restart device after erasing nvram, but set it to endless sleep manually instead
        Zigbee.factoryReset(false);
#ifdef DEBUG_TRACE
        Serial.println("Going to endless sleep, press RESET button or power off/on the device to wake up");
#endif
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
        esp_deep_sleep_start();
      }
    }
  }
  delay(100);
}
