/**
 * @file main.cpp
 * @brief Legacy ESP32 controller with sensor analysis and dosing removed.
 *
 * Flow: step1 requests samples; step2 receives pH/RTD and requests compensated EC;
 * step3 validates the snapshot, logs previews and conditionally posts telemetry.
 * This explicit nodemcu-32s build still drives relay GPIOs and performs HTTP.
 * The default diagnostic build is a different entry point. No pump commands exist.
 * Known legacy issues: blocking Wi-Fi/RTC paths, positional server parsing and
 * five-minute delay. See documentation/SENSOR-LOGIC.txt before changing behavior.
 */
// preprocessor
#include <Arduino.h>
#include "dosing_decisions.h"
#include "water_sensor_io.h"
#include <Wire.h>    //include arduinos i2c library
#include <sequencer3.h> //imports a 3 function sequencer
#include <Adafruit_HTU21DF.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "RTClib.h"
#include <SPI.h>

// Dosing is intentionally absent: decisions are previews, never pump commands.
static_assert(!hydro::dosingEnabled, "This controller must remain dosing-disabled");
hydro::WaterReadings waterReadings;
const hydro::DosingPolicy dosingPolicy; // EC units unconfirmed; nutrient previews blocked.
bool phRequested = false;
bool temperatureRequested = false;
bool ecRequested = false;

RTC_DS3231 rtc;
Adafruit_HTU21DF htu = Adafruit_HTU21DF();
void step1(); //forward declarations of functions to use them in the sequencer before defining them
void step2();
void step3();
// Replace with your network credentials
const char* ssid     = "";
const char* password = "";
// REPLACE with your Domain name and URL path or IP address with path
const char* serverName = "https://charlies-farm-database.herokuapp.com/src/post-esp-data.php";
const char* serverName1 = "https://charlies-farm-database.herokuapp.com/src/GetData.php";
float water_temp = NAN;
float pH = NAN;
float ec = NAN;
// Compatibility telemetry: zero requests issued, not measured pump state.
constexpr int ph_up_pump = 0;
constexpr int ph_down_pump = 0;
constexpr int pmp_a = 0;
constexpr int pmp_b = 0;
Sequencer3 Seq( &step1, 815, //calls the steps in sequence with time in between them
                &step2, 815, 
                &step3, 2000); 

// Initialize buses and networking. Legacy Wi-Fi waiting is still blocking; this
// controller is not an offline diagnostic image and cannot guarantee relay startup OFF.
void setup() {      
  Wire.begin();                           //start the I2C
  Serial.begin(115200);
  Serial.println("DOSING DISABLED: sensor decisions are previews only; no pump commands");
  Seq.reset();
  htu.begin();                            // Initialize the air sensor; Seq.reset() initializes sequencing.
  WiFi.begin(ssid, password);
  Serial.println("Connecting");
  while(WiFi.status() != WL_CONNECTED) { 
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  Serial.print("Connected to WiFi network with IP Address: ");
  Serial.println(WiFi.localIP());
  pinMode(12,OUTPUT);//pump to arduino
  pinMode(14,OUTPUT);//light to arduino
  pinMode(27,OUTPUT);//heater to arduino
  pinMode(26,OUTPUT);//fan to arduino
}

// Sequencer owns acquisition order; step3 still contains the legacy long delay.
void loop() {
  Seq.run();                              //run the sequncer to do the polling
}

// Begin a new snapshot and run legacy relay/schedule handling before sensor requests.
void step1() {
  // A failed cycle must never inherit the last cycle's successful values.
  waterReadings = hydro::WaterReadings{};
  phRequested = temperatureRequested = ecRequested = false;
  water_temp = pH = ec = NAN;
  //code to check relay database and control relays
  HTTPClient http;
  String payload;
  String getData;
  http.begin(serverName1);
        http.addHeader("Content-Type", "application/x-www-form-urlencoded");
        // Legacy endpoint uses POST despite the getData variable name.
        getData = "id";
          int httpGetResponseCode = http.POST(getData);
           
        if (httpGetResponseCode>0) {
            Serial.print("HTTP Get Response code: ");
            Serial.println(httpGetResponseCode);
            payload = http.getString();
            Serial.println(payload);
          }
          else {
            Serial.print("Error code: ");
            Serial.println(httpGetResponseCode);
          }
          // Free resources
          http.end();
   
  
  // Known legacy contract: positions depend on row order, which the server does
  // not guarantee. These are electrical commands, not the confirmed outlet API.
  String pumpStatus = payload.substring(11,12);
  String lightStatus = payload.substring(23,24);
  String fanStatus = payload.substring(35,36);
  String brightLight = payload.substring(47,48);
  
  if (! rtc.begin()) {
    Serial.println("Couldn't find RTC");
    Serial.flush();
    while (1) delay(10);
  }
  DateTime now = rtc.now();
    Serial.print(now.hour(), DEC);
    Serial.print("hour");
    int y = now.hour();
    if(y > 7 && y < 22){
      Serial.println("turn lights on");
    }
    Serial.print(y);


  if(pumpStatus == String(1)){
    digitalWrite(12,HIGH); 
  }
  else{digitalWrite(12,LOW);
  }
  if(y > 6 && y < 22){
    digitalWrite(14,HIGH); 
  }
  else{digitalWrite(14,LOW);
  }
  // if(lightStatus == String(1)){
  //   digitalWrite(14,HIGH); 
  // }
  // else{digitalWrite(14,LOW);
  // }
  if(fanStatus == String(1)){
    digitalWrite(26,HIGH); 
  }
  else{digitalWrite(26,LOW);
  }
  if(y > 6 && y < 22){
    digitalWrite(27,HIGH); 
  }
  else{digitalWrite(27,LOW);
  }
  // if(brightLight == String(1)){
  //   digitalWrite(26,HIGH); 
  // }
  // else{digitalWrite(26,LOW);
  // }

  temperatureRequested = water_io::requestReading(water_io::temperatureAddress);
  phRequested = water_io::requestReading(water_io::phAddress);
    float temp = htu.readTemperature();
    float rel_hum = htu.readHumidity();
    Serial.print("Temp: "); Serial.print(temp); Serial.print(" C");
    Serial.print("\t\t");
    Serial.print("Humidity: "); Serial.print(rel_hum); Serial.println(" %");
}

// Complete pH/RTD conversion, then request EC only with a usable temperature.
// No fallback 25 C value is substituted when RTD fails.
void step2() {
  waterReadings.temperature = water_io::receiveReading(water_io::temperatureAddress, temperatureRequested, millis());
  waterReadings.ph = water_io::receiveReading(water_io::phAddress, phRequested, millis());
  temperatureRequested = phRequested = false;
  const auto temperatureQuality = hydro::validate(waterReadings.temperature,
      dosingPolicy.temperatureRange, millis(), dosingPolicy.maxAgeMs);
  // Never silently substitute 25 C or reuse the previous temperature.
  ecRequested = temperatureQuality == hydro::Quality::Valid &&
      water_io::requestCompensatedEc(waterReadings.temperature.value);
}

// Complete EC acquisition and evaluate pure previews. Invalid telemetry is skipped;
// all pump-request flags remain zero regardless of the suggested direction.
void step3() {
  waterReadings.ec = water_io::receiveReading(water_io::ecAddress, ecRequested, millis());
  ecRequested = false;
  const auto preview = hydro::evaluateDosing(waterReadings, millis(), dosingPolicy);
  water_temp = preview.temperatureQuality == hydro::Quality::Valid ? waterReadings.temperature.value : NAN;
  pH = preview.phQuality == hydro::Quality::Valid ? waterReadings.ph.value : NAN;
  ec = preview.ecQuality == hydro::Quality::Valid ? waterReadings.ec.value : NAN;
  Serial.printf("Water validation: pH=%s EC=%s RTD=%s\n",
      hydro::qualityName(preview.phQuality), hydro::qualityName(preview.ecQuality),
      hydro::qualityName(preview.temperatureQuality));
  Serial.printf("PREVIEW ONLY / DOSING DISABLED: pH=%s (%s), nutrients=%s (%s)\n",
      hydro::phName(preview.ph), hydro::reasonName(preview.phReason),
      preview.nutrients ? "A+B suggested" : "none", hydro::reasonName(preview.nutrientReason));
  // No executor exists here: even a threshold-crossed preview cannot send a dose.
  const float temp = htu.readTemperature();
  const float rel_hum = htu.readHumidity();
  const uint32_t airAt = millis();
  const bool airValid = hydro::validate(hydro::Reading(temp, hydro::ReadStatus::Ready, airAt),
      {-40, 125}, airAt, dosingPolicy.maxAgeMs) == hydro::Quality::Valid &&
      hydro::validate(hydro::Reading(rel_hum, hydro::ReadStatus::Ready, airAt),
      {0, 100}, airAt, dosingPolicy.maxAgeMs) == hydro::Quality::Valid;
  const bool telemetryValid = airValid && preview.phQuality == hydro::Quality::Valid &&
      preview.ecQuality == hydro::Quality::Valid && preview.temperatureQuality == hydro::Quality::Valid;
  // Post only a complete valid snapshot; HTTP remains a legacy side effect.
  if(telemetryValid && WiFi.status()== WL_CONNECTED){
    HTTPClient http;

    // Your Domain name with URL path or IP address with path
    http.begin(serverName);
    
    // Specify content-type header
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    
    
    // Prepare your HTTP POST request data
    
    String temp_str = String(temp);
    String rel_hum_str = String(rel_hum);
    String water_temp_str = String(water_temp);
    String pH_str = String(pH);
    String ec_str = String(ec);
    String ph_up_pump_str = String(ph_up_pump);
    String ph_down_pump_str = String(ph_down_pump);
    String pmp_a_str = String(pmp_a);
    String pmp_b_str = String(pmp_b);
    String httpRequestData = "temp_air="+temp_str+"&humidity="+rel_hum_str+"&temp_water="+water_temp_str+"&pH="+pH_str+"&ec="+ec_str+"&ph_up_pump="+ph_up_pump_str+"&ph_down_pump="+ph_down_pump_str+"&pmp_a="+pmp_a_str+"&pmp_b="+pmp_b_str;
    Serial.print("httpRequestData: ");
    Serial.println(httpRequestData);
    

 // Send HTTP POST request
    int httpResponseCode = http.POST(httpRequestData);
     
  if (httpResponseCode>0) {
      Serial.print("HTTP Response code: ");
      Serial.println(httpResponseCode);
    }
    else {
      Serial.print("Error code: ");
      Serial.println(httpResponseCode);
    }
    // Free resources
    http.end();
  }
  else {
    Serial.println(telemetryValid ? "WiFi Disconnected" : "Telemetry skipped: invalid/stale sensor data");
  }

  
  delay(300000);
}
