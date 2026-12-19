// Zenthix | Copy secrets.example.h to secrets.h in this folder before uploading.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif
// In one ThingSpeak channel, enable these fields in order:
// 1 Voltage (V), 2 Current (mA), 3 Power (mW), 4 Energy since boot (mWh),
// 5 Servo command (degrees), 6 LDR A, 7 LDR B, 8 Generating (1=yes, 0=no).
// Uses the HTTPS REST API directly. No ThingSpeak library or channel ID needed.

/*
  SOLAR TRACKER / ESP32-S3  -  written from the "Circuit connections" wiring sheet

  A  Solar panel and white LED load (no GPIO)
       Panel +  -> INA219 VIN+
       INA219 VIN- -> 470 ohm -> white LED anode (+)
       white LED cathode (-) -> GND
       Panel -  -> GND
  B  USB battery, ESP32 and servo
       Bank 1 A port   -> ESP32 USB/UART socket (powers the ESP32)
       Bank 2.1 A port -> USB-C breakout (powers the servo)
       Breakout GND joined to ESP32 GND. ESP32 5V/VIN pin left free.
       GPIO6 -> servo orange (signal), breakout +5 V -> servo red, GND -> servo brown
       470 uF / 16 V across servo +5 V and GND (stripe to GND)
  C  Light sensors and green indicator
       3V3 -> LDR A -> GPIO4 -> 10 k -> GND
       3V3 -> LDR B -> GPIO5 -> 10 k -> GND
       GPIO7 -> 470 ohm -> green LED (+ to resistor, - to GND)
  D  Shared I2C bus
       GPIO8 = SDA, GPIO9 = SCL, 3V3 = VCC for INA219 and OLED, common GND

  Needs: ESP32 Arduino core 3.x, libraries Adafruit GFX, Adafruit BusIO and
         Adafruit SH110X (or Adafruit SSD1306 if you set OLED_IS_SH1106 to 0).
*/
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <WebServer.h>
#include <Adafruit_GFX.h>

// =====================================================================
//  OLED TYPE - the only line to change for the screen
//  1 = SH1106  : most 1.3" I2C OLED modules (your larger screen)
//  0 = SSD1306 : 0.96" modules (what the wiring sheet shows)
//  If the picture is shifted or noisy, switch to the other value.
// =====================================================================
#define OLED_IS_SH1106 1

#if OLED_IS_SH1106
  #include <Adafruit_SH110X.h>
  Adafruit_SH1106G screen(128, 64, &Wire, -1, 100000, 100000);
  #define OLED_ON SH110X_WHITE
#else
  #include <Adafruit_SSD1306.h>
  Adafruit_SSD1306 screen(128, 64, &Wire, -1, 100000, 100000);
  #define OLED_ON SSD1306_WHITE
#endif

// The self-contained dashboard is at the end of this sketch.
extern const char DASHBOARD[];

// ---------------- Pins (from the wiring sheet) ----------------
constexpr int LDR_A = 4;       // C: 3V3 - LDR A - GPIO4 - 10k - GND
constexpr int LDR_B = 5;       // C: 3V3 - LDR B - GPIO5 - 10k - GND
constexpr int SERVO = 6;       // B: GPIO6 -> servo orange
constexpr int GREEN_LED = 7;   // C: GPIO7 -> 470 ohm -> green LED -> GND
constexpr int SDA_PIN = 8;     // D: INA219 + OLED SDA
constexpr int SCL_PIN = 9;     // D: INA219 + OLED SCL
// The white LED (A) is fed from INA219 VIN- and has no GPIO.

// ---------------- Settings ----------------
constexpr uint8_t INA_ADDRESS = 0x40;
constexpr int DIRECTION = 1;        // set to -1 if the panel turns away from the light
constexpr int BALANCE_OFFSET = 0;   // A minus B under equal light
constexpr int DARK_LEVEL = 300, MIN_DEADBAND = 90;
constexpr int MIN_ANGLE = 0, MAX_ANGLE = 60;    // travel limits in degrees
constexpr int STEP_DEG = 2;                     // degrees per tracking update
constexpr bool CENTER_ONLY = false; // true holds the midpoint (30 degrees)
constexpr int CENTER_ANGLE = (MIN_ANGLE + MAX_ANGLE) / 2;
constexpr float SHUNT_OHMS = 0.1f;  // R100 marking on the INA219
constexpr float ZERO_MA = 0.0f;     // signed reading with the panel load unplugged
// Green LED thresholds (low so it also works indoors; outdoors use 2.5 / 1.5)
constexpr float GEN_ON_MA = 1.0f;
constexpr float GEN_OFF_MA = 0.6f;
const char* AP_NAME = "SolarTracker-S3";
// AP_KEY comes from the local secrets.h file.

WebServer server(80);
int a = 0, b = 0, angle = CENTER_ONLY ? CENTER_ANGLE : MIN_ANGLE;
bool valid = false, generating = false, pwmOK = false, screenOK = false;
bool inaConfigured = false, priorValid = false;
uint8_t oledAddr = 0;
const char* tracking = "Starting";
float volts = 0, milliamps = 0, powerMW = 0, previousEnergyPowerMW = 0;
double energyMWh = 0;
uint32_t previousSample = 0, bootTime = 0, lastTrack = 0, lastRead = 0, lastDraw = 0, lastScreenTry = 0;

// ---------------- ThingSpeak ----------------
extern const char TS_ROOTS[];
constexpr uint32_t CLOUD_PERIOD_MS = 20000;
constexpr size_t CLOUD_BODY_SIZE = 256;
QueueHandle_t cloudQueue = nullptr;

// Called only from the sensor loop. Keep the most recent sample in a one-slot queue.
void queueReadings() {
  if (!cloudQueue) return;
  char body[CLOUD_BODY_SIZE] = {};
  int n;
  if (valid) {
    n = snprintf(body, sizeof(body),
        "field1=%.3f&field2=%.2f&field3=%.2f&field4=%.3f&field5=%d&field6=%d&field7=%d&field8=%d",
        volts, milliamps, powerMW, energyMWh, angle, a, b, generating ? 1 : 0);
  } else {
    // Do not publish stale meter values or a false zero during an INA219 dropout.
    n = snprintf(body, sizeof(body), "field5=%d&field6=%d&field7=%d", angle, a, b);
  }
  if (n > 0 && (size_t)n < sizeof(body)) xQueueOverwrite(cloudQueue, body);
}

void postReadings(const char* body) {
  WiFiClientSecure tls;
  tls.setCACert(TS_ROOTS);
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  if (!http.begin(tls, "https://api.thingspeak.com/update")) {
    Serial.println("ThingSpeak: HTTPS setup failed");
    return;
  }
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  http.addHeader("THINGSPEAKAPIKEY", THINGSPEAK_WRITE_KEY);
  const int code = http.POST(String(body));
  if (code == 200) {
    String reply = http.getString();
    reply.trim();
    if (reply.toInt() > 0) Serial.printf("ThingSpeak: saved entry %s\n", reply.c_str());
    else Serial.println("ThingSpeak: no entry saved. Check Write API Key and update interval.");
  } else if (code < 0) {
    Serial.printf("ThingSpeak connection failed: %s. Check internet and TLS.\n",
                  HTTPClient::errorToString(code).c_str());
  } else {
    Serial.printf("ThingSpeak HTTP %d. Check channel and Write API Key.\n", code);
  }
  http.end();
}

// HTTPS and network waits run in a separate task so the servo loop stays responsive.
void cloudTask(void*) {
  bool connected = false;
  uint32_t lastTry = millis();
  char body[CLOUD_BODY_SIZE];
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      connected = false;
      if (millis() - lastTry >= 30000) {
        Serial.println("ThingSpeak: waiting for internet Wi-Fi. Retrying...");
        WiFi.reconnect();
        lastTry = millis();
      }
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    if (!connected) {
      connected = true;
      Serial.print("Internet Wi-Fi connected. LAN address: ");
      Serial.println(WiFi.localIP());
      configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    }
    // Wait for a usable network clock before verifying HTTPS certificates.
    if (time(nullptr) < 1735689600) {
      Serial.println("ThingSpeak: waiting for network time...");
      vTaskDelay(pdMS_TO_TICKS(5000));
      continue;
    }
    if (xQueueReceive(cloudQueue, body, pdMS_TO_TICKS(2000)) == pdTRUE) {
      postReadings(body);
      vTaskDelay(pdMS_TO_TICKS(CLOUD_PERIOD_MS));
    }
  }
}

void startCloud() {
  if (!INTERNET_SSID[0] || !THINGSPEAK_WRITE_KEY[0] ||
      !strcmp(INTERNET_SSID, "YOUR_WIFI_NAME") ||
      !strcmp(INTERNET_PASSWORD, "YOUR_WIFI_PASSWORD") ||
      !strcmp(THINGSPEAK_WRITE_KEY, "YOUR_WRITE_API_KEY")) {
    Serial.println("ThingSpeak disabled. Edit the local secrets.h settings.");
    return;
  }
  cloudQueue = xQueueCreate(1, CLOUD_BODY_SIZE);
  if (!cloudQueue) {
    Serial.println("ThingSpeak: queue allocation failed");
    return;
  }
  WiFi.setAutoReconnect(true);
  WiFi.begin(INTERNET_SSID, INTERNET_PASSWORD);
  if (xTaskCreate(cloudTask, "ThingSpeak", 12288, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("ThingSpeak: task allocation failed");
    vQueueDelete(cloudQueue);
    cloudQueue = nullptr;
  }
}

// ---------------- I2C helpers ----------------
bool responds(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

// Expected: 0x3C (or 0x3D) = OLED, 0x40 = INA219. Open Serial Monitor at 115200.
void scanI2C() {
  Serial.printf("I2C scan (SDA=GPIO%d, SCL=GPIO%d):\n", SDA_PIN, SCL_PIN);
  int count = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    if (responds(addr)) {
      const char* what = (addr == 0x3C || addr == 0x3D) ? "  <- OLED"
                       : (addr == INA_ADDRESS)          ? "  <- INA219" : "";
      Serial.printf("  found 0x%02X%s\n", addr, what);
      count++;
    }
  }
  if (count == 0) Serial.println("  NOTHING found: check 3V3, GND, SDA, SCL and the module pin order");
  if (!responds(0x3C) && !responds(0x3D)) Serial.println("  OLED not answering at 0x3C or 0x3D");
  if (!responds(INA_ADDRESS)) Serial.println("  INA219 not answering at 0x40");
}

bool startScreen() {
  oledAddr = 0;
  if (responds(0x3C)) oledAddr = 0x3C;
  else if (responds(0x3D)) oledAddr = 0x3D;
  if (!oledAddr) return false;
#if OLED_IS_SH1106
  bool ok = screen.begin(oledAddr, true);
#else
  bool ok = screen.begin(SSD1306_SWITCHCAPVCC, oledAddr, false, false);
#endif
  if (!ok) return false;
  screen.setTextSize(1);
  screen.setTextColor(OLED_ON);
  screen.setTextWrap(false);
  screen.clearDisplay();
  screen.setCursor(0, 0);
  screen.println("Solar tracker");
  screen.println("Starting...");
  screen.display();
  return true;
}

// ---------------- INA219 ----------------
bool configureMeter() {
  // 16 V bus, +/-40 mV shunt, 12-bit conversion, continuous shunt + bus.
  Wire.beginTransmission(INA_ADDRESS);
  Wire.write(0x00);
  Wire.write(0x01);
  Wire.write(0x9F);
  return Wire.endTransmission() == 0;
}

bool readRegister(uint8_t reg, uint16_t &result) {
  Wire.beginTransmission(INA_ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(INA_ADDRESS, (uint8_t)2) != 2) return false;
  result = (uint16_t(Wire.read()) << 8);
  result |= uint16_t(Wire.read());
  return true;
}

void samplePower(uint32_t now) {
  valid = false;
  uint16_t shunt = 0, bus = 0;
  if (!inaConfigured) {
    inaConfigured = configureMeter();       // first conversion finishes before we report
  } else if (readRegister(0x01, shunt) && readRegister(0x02, bus)) {
    const float shuntV = int16_t(shunt) * 0.000010f;
    // Bus register reads VIN- to GND; adding the shunt drop gives the panel terminal voltage.
    volts = (bus >> 3) * 0.004f + shuntV;
    milliamps = shuntV * 1000.0f / SHUNT_OHMS - ZERO_MA;
    valid = true;
  } else {
    inaConfigured = false;                  // reconfigure after a dropout
  }
  if (valid) {
    powerMW = volts * milliamps;            // volts x milliamps = milliwatts
    const float energyPowerMW = milliamps >= GEN_OFF_MA ? max(0.0f, powerMW) : 0.0f;
    if (milliamps >= GEN_ON_MA) generating = true;
    if (milliamps <= GEN_OFF_MA) generating = false;
    uint32_t elapsed = now - previousSample;
    if (priorValid && elapsed <= 1500) {
      energyMWh += (previousEnergyPowerMW + energyPowerMW) * 0.5 * elapsed / 3600000.0;
    }
    previousEnergyPowerMW = energyPowerMW;
    previousSample = now;
  } else {
    generating = false;
  }
  priorValid = valid;
  digitalWrite(GREEN_LED, generating ? HIGH : LOW);
}

const char* outputState() {
  if (!valid) return "Meter offline";
  if (milliamps < -1.5f) return "Check polarity";
  return generating ? "Generating" : "Low output";
}

// ---------------- Servo and light tracking ----------------
void writeAngle() {
  angle = constrain(angle, MIN_ANGLE, MAX_ANGLE);
  // Keep the servo's full 180-degree calibration even with limited travel.
  // 50 Hz = 20,000 us period; SG90: about 500-2500 us for 0-180 degrees.
  uint32_t pulseUs = 500 + (angle * 2000L) / 180;
  ledcWrite(SERVO, (pulseUs * 16384UL + 10000UL) / 20000UL);
}

int averageADC(int pin) {
  uint32_t sum = 0;
  analogRead(pin);
  for (int i = 0; i < 8; i++) sum += analogRead(pin);
  return sum / 8;
}

void trackLight(uint32_t now) {
  a = averageADC(LDR_A);
  b = averageADC(LDR_B);
  const int difference = a - b - BALANCE_OFFSET;
  const int tolerance = max(MIN_DEADBAND, (a + b) / 40);
  if (!pwmOK) tracking = "PWM error";
  else if (CENTER_ONLY) tracking = "Centering";
  else if (now - bootTime < 4000) tracking = "Starting";
  else if (max(a, b) < DARK_LEVEL) tracking = "Dark - hold";
  else if (min(a, b) > 4000) tracking = "Sensors saturated";
  else if (abs(difference) <= tolerance) tracking = "Balanced";
  else {
    int next = constrain(angle + (difference > 0 ? DIRECTION : -DIRECTION) * STEP_DEG,
                         MIN_ANGLE, MAX_ANGLE);
    if (next == angle) tracking = "Travel limit";
    else {
      angle = next;
      writeAngle();
      tracking = difference > 0 ? "Toward A" : "Toward B";
    }
  }
}

// ---------------- Web + OLED output ----------------
void sendData() {
  char v[18] = "null", i[18] = "null", p[18] = "null";
  if (valid) {
    snprintf(v, sizeof(v), "%.3f", volts);
    snprintf(i, sizeof(i), "%.2f", milliamps);
    snprintf(p, sizeof(p), "%.2f", powerMW);
  }
  char json[400];
  snprintf(json, sizeof(json),
      "{\"volts\":%s,\"mA\":%s,\"mW\":%s,\"mWh\":%.3f,\"a\":%d,\"b\":%d,"
      "\"angle\":%d,\"tracking\":\"%s\",\"output\":\"%s\",\"uptime\":%lu}",
      v, i, p, energyMWh, a, b, angle, tracking, outputState(),
      (unsigned long)(millis() / 1000));
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void drawScreen() {
  if (!screenOK) return;
  if (!responds(oledAddr)) { screenOK = false; return; }   // lost the screen: loop() retries
  screen.clearDisplay();
  screen.setCursor(0, 0);
  screen.println(outputState());
  if (valid) {
    screen.printf("Panel  %.2f V\nLoad   %.1f mA\nPower  %.1f mW\n", volts, milliamps, powerMW);
  } else {
    screen.print("Check INA219 at 0x40\n\n\n");
  }
  screen.printf("Energy %.2f mWh\nCmd    %d deg\n", energyMWh, angle);
  screen.println(tracking);
  screen.print(WiFi.softAPIP());
  screen.display();
}

// ---------------- Setup / loop ----------------
bool dashboardReady = false;

void setup() {
  Serial.begin(115200);
  delay(300);                               // let OLED and INA219 power up

  pinMode(GREEN_LED, OUTPUT);
  digitalWrite(GREEN_LED, LOW);
  for (int i = 0; i < 3; i++) {             // self-test: green LED blinks 3 times, no sun needed
    digitalWrite(GREEN_LED, HIGH); delay(250);
    digitalWrite(GREEN_LED, LOW);  delay(250);
  }

  analogReadResolution(12);
  analogSetPinAttenuation(LDR_A, ADC_11db);
  analogSetPinAttenuation(LDR_B, ADC_11db);

  Wire.setPins(SDA_PIN, SCL_PIN);           // keeps GPIO8/9 even if a library calls Wire.begin()
  Wire.begin(SDA_PIN, SCL_PIN, 100000);
  Wire.setTimeOut(35);

  scanI2C();
  screenOK = startScreen();

  pwmOK = ledcAttach(SERVO, 50, 14);
  if (pwmOK) writeAngle();

  if (sizeof(AP_KEY) >= 9 && sizeof(AP_KEY) <= 64) {
    const IPAddress gateway(192, 168, 4, 1);
    dashboardReady = WiFi.mode(WIFI_AP_STA)
        && WiFi.softAPConfig(gateway, gateway, IPAddress(255, 255, 255, 0))
        && WiFi.softAP(AP_NAME, AP_KEY);
  }
  if (dashboardReady) {
    server.on("/", HTTP_GET, []() {
      server.send_P(200, "text/html; charset=utf-8", DASHBOARD);
    });
    server.on("/api/status", HTTP_GET, sendData);
    server.begin();
    Serial.print("Open http://");
    Serial.println(WiFi.softAPIP());
  } else {
    WiFi.mode(WIFI_OFF);
    Serial.println("Dashboard offline. Check Wi-Fi and the 8-63 character key in secrets.h.");
  }
  if (dashboardReady) startCloud();

  bootTime = millis();
  Serial.printf("OLED %s | servo PWM %s\n", screenOK ? "found" : "missing", pwmOK ? "ready" : "failed");
}

void loop() {
  if (dashboardReady) server.handleClient();
  const uint32_t now = millis();
  if (now - lastTrack >= 60) { lastTrack = now; trackLight(now); }
  if (now - lastRead >= 250) { lastRead = now; samplePower(now); }
  if (now - lastDraw >= 1000) {
    lastDraw = now;
    queueReadings();
    drawScreen();
    Serial.printf("OLED %s | INA %s | %.2f V %.2f mA %.2f mW | LDR A=%d B=%d | %d deg | %s\n",
                  screenOK ? "ok" : "MISSING", valid ? "ok" : "OFFLINE",
                  volts, milliamps, powerMW, a, b, angle, tracking);
  }
  if (!screenOK && now - lastScreenTry >= 3000) {   // keep looking for a missing OLED
    lastScreenTry = now;
    screenOK = startScreen();
    if (screenOK) Serial.println("OLED found");
  }
  delay(1);
}

// Served from flash. The original WebP is embedded so no file upload is needed.
const char DASHBOARD[] PROGMEM = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Solar Tracker</title>
<style>
*{box-sizing:border-box}
body{margin:0;background:#f2f7f6;color:#123b37;font:1rem system-ui,sans-serif}
main{max-width:1100px;margin:auto;padding:clamp(12px,3vw,32px)}
header{display:flex;align-items:center;flex-wrap:wrap;justify-content:space-between;gap:8px;margin:6px 0 20px}
h1,h2{line-height:1.2;letter-spacing:-.03em;margin:0}
h1{display:flex;align-items:center;gap:10px;font-size:clamp(1.3rem,4vw,1.8rem)}
svg{width:1.2em;height:1.2em}
.status{font-size:.85rem;font-weight:600;color:#526b68}
.live{color:#007263}
.live:before{content:"";display:inline-block;background:#13997b;width:8px;height:8px;border-radius:50%;margin-right:6px}
dl{margin:0;display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px}
dl div,section{background:white;border:1px solid #dbe8e5;border-radius:14px}
dl div{padding:clamp(11px,2vw,16px);overflow-wrap:anywhere}
dt{font-size:.85rem;color:#486561}
dd{font-weight:650;font-size:clamp(1.05rem,2vw,1.3rem);line-height:1.25;margin:5px 0 0;font-variant-numeric:tabular-nums}
section{text-align:center;margin-top:16px;padding:22px 12px 24px}
h2{font-size:1.35rem;margin-bottom:16px}
img{display:block;width:100%;max-width:400px;height:auto;margin:auto;border-radius:12px}
@media(min-width:940px){dl{grid-template-columns:repeat(5,minmax(0,1fr))}}
@media(max-width:319px){dl{grid-template-columns:minmax(0,1fr)}}
@media(orientation:landscape) and (max-height:500px){img{max-width:78vh}}
</style>
</head>
<body>
<main>
<header>
  <h1><svg viewBox="0 0 32 32" aria-hidden="true" stroke="#db8500" stroke-width="2.4" stroke-linecap="round">
    <circle cx="16" cy="16" r="7" fill="#ffc245"/>
    <path d="M16 2v3m0 22v3M2 16h3m22 0h3M6 6l2 2m16 16 2 2M6 26l2-2M24 8l2-2"/>
  </svg>Solar Tracker</h1>
  <span class="status" id="status" role="status">Connecting...</span>
</header>
<dl id="readings"></dl>
<!-- Payment section omitted in the academic copy. -->
</main>
<script>
const metrics = [
  ["Panel voltage","volts"," V"], ["Load current","mA"," mA"],
  ["Power","mW"," mW"], ["Energy","mWh"," mWh"], ["Servo angle","angle","\u00b0"],
  ["LDR A","a",""], ["LDR B","b",""], ["Tracking","tracking",""],
  ["Output","output",""], ["Uptime","uptime"," s"]
];
const state = document.getElementById("status");
const fields = metrics.map(([label,key,unit]) => {
  const card = document.createElement("div");
  const name = document.createElement("dt");
  const value = document.createElement("dd");
  name.textContent = label;
  value.textContent = "--";
  card.append(name,value);
  document.getElementById("readings").append(card);
  return {key,unit,value};
});
function render(data) {
  for (const {key,unit,value} of fields) {
    value.textContent = data[key] == null ? "--" : data[key] + unit;
  }
}
async function refresh() {
  try {
    const response = await fetch("/api/status",{cache:"no-store"});
    if (!response.ok) throw new Error();
    render(await response.json());
    state.textContent = "Live";
    state.classList.add("live");
  } catch {
    state.textContent = "Reconnecting...";
    state.classList.remove("live");
    render({});
  }
  setTimeout(refresh,1000);
}
refresh();
</script>
</body>
</html>)HTML";

// Public TLS trust anchors from the system CA store. Refresh if the issuer changes.
// DigiCert_Global_Root_CA, DigiCert_Global_Root_G2, DigiCert_Global_Root_G3, DigiCert_Trusted_Root_G4, DigiCert_TLS_RSA4096_Root_G5, DigiCert_TLS_ECC_P384_Root_G5, Amazon_Root_CA_1, Amazon_Root_CA_3, ISRG_Root_X1, ISRG_Root_X2, USERTrust_RSA_Certification_Authority, Sectigo_Public_Server_Authentication_Root_R46
const char TS_ROOTS[] PROGMEM = R"PEM(-----BEGIN CERTIFICATE-----
MIIDrzCCApegAwIBAgIQCDvgVpBCRrGhdWrJWZHHSjANBgkqhkiG9w0BAQUFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBD
QTAeFw0wNjExMTAwMDAwMDBaFw0zMTExMTAwMDAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IENBMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEA4jvhEXLeqKTTo1eqUKKPC3eQyaKl7hLOllsB
CSDMAZOnTjC3U/dDxGkAV53ijSLdhwZAAIEJzs4bg7/fzTtxRuLWZscFs3YnFo97
nh6Vfe63SKMI2tavegw5BmV/Sl0fvBf4q77uKNd0f3p4mVmFaG5cIzJLv07A6Fpt
43C/dxC//AH2hdmoRBBYMql1GNXRor5H4idq9Joz+EkIYIvUX7Q6hL+hqkpMfT7P
T19sdl6gSzeRntwi5m3OFBqOasv+zbMUZBfHWymeMr/y7vrTC0LUq7dBMtoM1O/4
gdW7jVg/tRvoSSiicNoxBN33shbyTApOB6jtSj1etX+jkMOvJwIDAQABo2MwYTAO
BgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4EFgQUA95QNVbR
TLtm8KPiGxvDl7I90VUwHwYDVR0jBBgwFoAUA95QNVbRTLtm8KPiGxvDl7I90VUw
DQYJKoZIhvcNAQEFBQADggEBAMucN6pIExIK+t1EnE9SsPTfrgT1eXkIoyQY/Esr
hMAtudXH/vTBH1jLuG2cenTnmCmrEbXjcKChzUyImZOMkXDiqw8cvpOp/2PV5Adg
06O/nVsJ8dWO41P0jmP6P6fbtGbfYmbW0W5BjfIttep3Sp+dWOIrWcBAI+0tKIJF
PnlUkiaY4IBIqDfv8NZ5YBberOgOzW6sRBc4L0na4UU+Krk2U886UAb3LujEV0ls
YSEY1QSteDwsOoBrp+uvFRTp2InBuThs4pFsiv9kuXclVzDAGySj4dzp30d8tbQk
CAUw7C29C79Fv1C5qfPrmAESrciIxpg0X40KPMbp1ZWVbd4=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH
MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI
2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx
1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ
q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz
tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ
vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP
BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV
5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY
1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4
NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG
Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91
8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe
pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl
MrY=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICPzCCAcWgAwIBAgIQBVVWvPJepDU1w6QP1atFcjAKBggqhkjOPQQDAzBhMQsw
CQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3d3cu
ZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBHMzAe
Fw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVTMRUw
EwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5jb20x
IDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEczMHYwEAYHKoZIzj0CAQYF
K4EEACIDYgAE3afZu4q4C/sLfyHS8L6+c/MzXRq8NOrexpu80JX28MzQC7phW1FG
fp4tn+6OYwwX7Adw9c+ELkCDnOg/QW07rdOkFFk2eJ0DQ+4QE2xy3q6Ip6FrtUPO
Z9wj/wMco+I+o0IwQDAPBgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAd
BgNVHQ4EFgQUs9tIpPmhxdiuNkHMEWNpYim8S8YwCgYIKoZIzj0EAwMDaAAwZQIx
AK288mw/EkrRLTnDCgmXc/SINoyIJ7vmiI1Qhadj+Z4y3maTD/HMsQmP3Wyr+mt/
oAIwOWZbwmSNuJ5Q3KjVSaLtx9zRSX8XAbjIho9OjIgrqJqpisXRAL34VOKa5Vt8
sycX
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFkDCCA3igAwIBAgIQBZsbV56OITLiOQe9p3d1XDANBgkqhkiG9w0BAQwFADBi
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSEwHwYDVQQDExhEaWdpQ2VydCBUcnVzdGVkIFJvb3Qg
RzQwHhcNMTMwODAxMTIwMDAwWhcNMzgwMTE1MTIwMDAwWjBiMQswCQYDVQQGEwJV
UzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3d3cuZGlnaWNlcnQu
Y29tMSEwHwYDVQQDExhEaWdpQ2VydCBUcnVzdGVkIFJvb3QgRzQwggIiMA0GCSqG
SIb3DQEBAQUAA4ICDwAwggIKAoICAQC/5pBzaN675F1KPDAiMGkz7MKnJS7JIT3y
ithZwuEppz1Yq3aaza57G4QNxDAf8xukOBbrVsaXbR2rsnnyyhHS5F/WBTxSD1If
xp4VpX6+n6lXFllVcq9ok3DCsrp1mWpzMpTREEQQLt+C8weE5nQ7bXHiLQwb7iDV
ySAdYyktzuxeTsiT+CFhmzTrBcZe7FsavOvJz82sNEBfsXpm7nfISKhmV1efVFiO
DCu3T6cw2Vbuyntd463JT17lNecxy9qTXtyOj4DatpGYQJB5w3jHtrHEtWoYOAMQ
jdjUN6QuBX2I9YI+EJFwq1WCQTLX2wRzKm6RAXwhTNS8rhsDdV14Ztk6MUSaM0C/
CNdaSaTC5qmgZ92kJ7yhTzm1EVgX9yRcRo9k98FpiHaYdj1ZXUJ2h4mXaXpI8OCi
EhtmmnTK3kse5w5jrubU75KSOp493ADkRSWJtppEGSt+wJS00mFt6zPZxd9LBADM
fRyVw4/3IbKyEbe7f/LVjHAsQWCqsWMYRJUadmJ+9oCw++hkpjPRiQfhvbfmQ6QY
uKZ3AeEPlAwhHbJUKSWJbOUOUlFHdL4mrLZBdd56rF+NP8m800ERElvlEFDrMcXK
chYiCd98THU/Y+whX8QgUWtvsauGi0/C1kVfnSD8oR7FwI+isX4KJpn15GkvmB0t
9dmpsh3lGwIDAQABo0IwQDAPBgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIB
hjAdBgNVHQ4EFgQU7NfjgtJxXWRM3y5nP+e6mK4cD08wDQYJKoZIhvcNAQEMBQAD
ggIBALth2X2pbL4XxJEbw6GiAI3jZGgPVs93rnD5/ZpKmbnJeFwMDF/k5hQpVgs2
SV1EY+CtnJYYZhsjDT156W1r1lT40jzBQ0CuHVD1UvyQO7uYmWlrx8GnqGikJ9yd
+SeuMIW59mdNOj6PWTkiU0TryF0Dyu1Qen1iIQqAyHNm0aAFYF/opbSnr6j3bTWc
fFqK1qI4mfN4i/RN0iAL3gTujJtHgXINwBQy7zBZLq7gcfJW5GqXb5JQbZaNaHqa
sjYUegbyJLkJEVDXCLG4iXqEI2FCKeWjzaIgQdfRnGTZ6iahixTXTBmyUEFxPT9N
cCOGDErcgdLMMpSEDQgJlxxPwO5rIHQw0uA5NBCFIRUBCOhVMt5xSdkoF1BN5r5N
0XWs0Mr7QbhDparTwwVETyw2m+L64kW4I1NsBm9nVX9GtUw/bihaeSbSpKhil9Ie
4u1Ki7wb/UdKDd9nZn6yW0HQO+T0O/QEY+nvwlQAUaCKKsnOeMzV6ocEGLPOr0mI
r/OSmbaz5mEP0oUA51Aa5BuVnRmhuZyxm7EAHu/QD09CbMkKvO5D+jpxpchNJqU1
/YldvIViHTLSoCtU7ZpXwdv6EM8Zt4tKG48BtieVU+i2iW1bvGjUI+iLUaJW+fCm
gKDWHrO8Dw9TdSmq6hN35N6MgSGtBxBHEa2HPQfRdbzP82Z+
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFZjCCA06gAwIBAgIQCPm0eKj6ftpqMzeJ3nzPijANBgkqhkiG9w0BAQwFADBN
MQswCQYDVQQGEwJVUzEXMBUGA1UEChMORGlnaUNlcnQsIEluYy4xJTAjBgNVBAMT
HERpZ2lDZXJ0IFRMUyBSU0E0MDk2IFJvb3QgRzUwHhcNMjEwMTE1MDAwMDAwWhcN
NDYwMTE0MjM1OTU5WjBNMQswCQYDVQQGEwJVUzEXMBUGA1UEChMORGlnaUNlcnQs
IEluYy4xJTAjBgNVBAMTHERpZ2lDZXJ0IFRMUyBSU0E0MDk2IFJvb3QgRzUwggIi
MA0GCSqGSIb3DQEBAQUAA4ICDwAwggIKAoICAQCz0PTJeRGd/fxmgefM1eS87IE+
ajWOLrfn3q/5B03PMJ3qCQuZvWxX2hhKuHisOjmopkisLnLlvevxGs3npAOpPxG0
2C+JFvuUAT27L/gTBaF4HI4o4EXgg/RZG5Wzrn4DReW+wkL+7vI8toUTmDKdFqgp
wgscONyfMXdcvyej/Cestyu9dJsXLfKB2l2w4SMXPohKEiPQ6s+d3gMXsUJKoBZM
pG2T6T867jp8nVid9E6P/DsjyG244gXazOvswzH016cpVIDPRFtMbzCe88zdH5RD
nU1/cHAN1DrRN/BsnZvAFJNY781BOHW8EwOVfH/jXOnVDdXifBBiqmvwPXbzP6Po
sMH976pXTayGpxi0KcEsDr9kvimM2AItzVwv8n/vFfQMFawKsPHTDU9qTXeXAaDx
Zre3zu/O7Oyldcqs4+Fj97ihBMi8ez9dLRYiVu1ISf6nL3kwJZu6ay0/nTvEF+cd
Lvvyz6b84xQslpghjLSR6Rlgg/IwKwZzUNWYOwbpx4oMYIwo+FKbbuH2TbsGJJvX
KyY//SovcfXWJL5/MZ4PbeiPT02jP/816t9JXkGPhvnxd3lLG7SjXi/7RgLQZhNe
XoVPzthwiHvOAbWWl9fNff2C+MIkwcoBOU+NosEUQB+cZtUMCUbW8tDRSHZWOkPL
tgoRObqME2wGtZ7P6wIDAQABo0IwQDAdBgNVHQ4EFgQUUTMc7TZArxfTJc1paPKv
TiM+s0EwDgYDVR0PAQH/BAQDAgGGMA8GA1UdEwEB/wQFMAMBAf8wDQYJKoZIhvcN
AQEMBQADggIBAGCmr1tfV9qJ20tQqcQjNSH/0GEwhJG3PxDPJY7Jv0Y02cEhJhxw
GXIeo8mH/qlDZJY6yFMECrZBu8RHANmfGBg7sg7zNOok992vIGCukihfNudd5N7H
PNtQOa27PShNlnx2xlv0wdsUpasZYgcYQF+Xkdycx6u1UQ3maVNVzDl92sURVXLF
O4uJ+DQtpBflF+aZfTCIITfNMBc9uPK8qHWgQ9w+iUuQrm0D4ByjoJYJu32jtyoQ
REtGBzRj7TG5BO6jm5qu5jF49OokYTurWGT/u4cnYiWB39yhL/btp/96j1EuMPik
AdKFOV8BmZZvWltwGUb+hmA+rYAQCd05JS9Yf7vSdPD3Rh9GOUrYU9DzLjtxpdRv
/PNn5AeP3SYZ4Y1b+qOTEZvpyDrDVWiakuFSdjjo4bq9+0/V77PnSIMx8IIh47a+
p6tv75/fTM8BuGJqIz3nCU2AG3swpMPdB380vqQmsvZB6Akd4yCYqjdP//fx4ilw
MUc/dNAUFvohigLVigmUdy7yWSiLfFCSCmZ4OIN1xLVaqBHG5cGdZlXPU8Sv13WF
qUITVuwhd4GTWgzqltlJyqEI8pc7bZsEGCREjnwB8twl2F6GmrE52/WRMmrRpnCK
ovfepEWFJqgejF0pW8hL2JpqA15w8oVPbEtoL8pU9ozaMv7Da4M/OMZ+
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICGTCCAZ+gAwIBAgIQCeCTZaz32ci5PhwLBCou8zAKBggqhkjOPQQDAzBOMQsw
CQYDVQQGEwJVUzEXMBUGA1UEChMORGlnaUNlcnQsIEluYy4xJjAkBgNVBAMTHURp
Z2lDZXJ0IFRMUyBFQ0MgUDM4NCBSb290IEc1MB4XDTIxMDExNTAwMDAwMFoXDTQ2
MDExNDIzNTk1OVowTjELMAkGA1UEBhMCVVMxFzAVBgNVBAoTDkRpZ2lDZXJ0LCBJ
bmMuMSYwJAYDVQQDEx1EaWdpQ2VydCBUTFMgRUNDIFAzODQgUm9vdCBHNTB2MBAG
ByqGSM49AgEGBSuBBAAiA2IABMFEoc8Rl1Ca3iOCNQfN0MsYndLxf3c1TzvdlHJS
7cI7+Oz6e2tYIOyZrsn8aLN1udsJ7MgT9U7GCh1mMEy7H0cKPGEQQil8pQgO4CLp
0zVozptjn4S1mU1YoI71VOeVyaNCMEAwHQYDVR0OBBYEFMFRRVBZqz7nLFr6ICIS
B4CIfBFqMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MAoGCCqGSM49
BAMDA2gAMGUCMQCJao1H5+z8blUD2WdsJk6Dxv3J+ysTvLd6jLRl0mlpYxNjOyZQ
LgGheQaRnUi/wr4CMEfDFXuxoJGZSZOoPHzoRgaLLPIxAJSdYsiJvRmEFOml+wG4
DXZDjC5Ty3zfDBeWUA==
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIBtjCCAVugAwIBAgITBmyf1XSXNmY/Owua2eiedgPySjAKBggqhkjOPQQDAjA5
MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6b24g
Um9vdCBDQSAzMB4XDTE1MDUyNjAwMDAwMFoXDTQwMDUyNjAwMDAwMFowOTELMAkG
A1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJvb3Qg
Q0EgMzBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABCmXp8ZBf8ANm+gBG1bG8lKl
ui2yEujSLtf6ycXYqm0fc4E7O5hrOXwzpcVOho6AF2hiRVd9RFgdszflZwjrZt6j
QjBAMA8GA1UdEwEB/wQFMAMBAf8wDgYDVR0PAQH/BAQDAgGGMB0GA1UdDgQWBBSr
ttvXBp43rDCGB5Fwx5zEGbF4wDAKBggqhkjOPQQDAgNJADBGAiEA4IWSoxe3jfkr
BqWTrBqYaGFy+uGh0PsceGCmQ5nFuMQCIQCcAu/xlJyzlvnrxir4tiz+OpAUFteM
YyRIHN8wfdVoOw==
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICGzCCAaGgAwIBAgIQQdKd0XLq7qeAwSxs6S+HUjAKBggqhkjOPQQDAzBPMQsw
CQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJuZXQgU2VjdXJpdHkgUmVzZWFyY2gg
R3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBYMjAeFw0yMDA5MDQwMDAwMDBaFw00
MDA5MTcxNjAwMDBaME8xCzAJBgNVBAYTAlVTMSkwJwYDVQQKEyBJbnRlcm5ldCBT
ZWN1cml0eSBSZXNlYXJjaCBHcm91cDEVMBMGA1UEAxMMSVNSRyBSb290IFgyMHYw
EAYHKoZIzj0CAQYFK4EEACIDYgAEzZvVn4CDCuwJSvMWSj5cz3es3mcFDR0HttwW
+1qLFNvicWDEukWVEYmO6gbf9yoWHKS5xcUy4APgHoIYOIvXRdgKam7mAHf7AlF9
ItgKbppbd9/w+kHsOdx1ymgHDB/qo0IwQDAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0T
AQH/BAUwAwEB/zAdBgNVHQ4EFgQUfEKWrt5LSDv6kviejM9ti6lyN5UwCgYIKoZI
zj0EAwMDaAAwZQIwe3lORlCEwkSHRhtFcP9Ymd70/aTSVaYgLXTWNLxBo1BfASdW
tL4ndQavEi51mI38AjEAi/V3bNTIZargCyzuFJ0nN6T5U6VR5CmD1/iQMVtCnwr1
/q4AaOeMSQ+2b1tbFfLn
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIF3jCCA8agAwIBAgIQAf1tMPyjylGoG7xkDjUDLTANBgkqhkiG9w0BAQwFADCB
iDELMAkGA1UEBhMCVVMxEzARBgNVBAgTCk5ldyBKZXJzZXkxFDASBgNVBAcTC0pl
cnNleSBDaXR5MR4wHAYDVQQKExVUaGUgVVNFUlRSVVNUIE5ldHdvcmsxLjAsBgNV
BAMTJVVTRVJUcnVzdCBSU0EgQ2VydGlmaWNhdGlvbiBBdXRob3JpdHkwHhcNMTAw
MjAxMDAwMDAwWhcNMzgwMTE4MjM1OTU5WjCBiDELMAkGA1UEBhMCVVMxEzARBgNV
BAgTCk5ldyBKZXJzZXkxFDASBgNVBAcTC0plcnNleSBDaXR5MR4wHAYDVQQKExVU
aGUgVVNFUlRSVVNUIE5ldHdvcmsxLjAsBgNVBAMTJVVTRVJUcnVzdCBSU0EgQ2Vy
dGlmaWNhdGlvbiBBdXRob3JpdHkwggIiMA0GCSqGSIb3DQEBAQUAA4ICDwAwggIK
AoICAQCAEmUXNg7D2wiz0KxXDXbtzSfTTK1Qg2HiqiBNCS1kCdzOiZ/MPans9s/B
3PHTsdZ7NygRK0faOca8Ohm0X6a9fZ2jY0K2dvKpOyuR+OJv0OwWIJAJPuLodMkY
tJHUYmTbf6MG8YgYapAiPLz+E/CHFHv25B+O1ORRxhFnRghRy4YUVD+8M/5+bJz/
Fp0YvVGONaanZshyZ9shZrHUm3gDwFA66Mzw3LyeTP6vBZY1H1dat//O+T23LLb2
VN3I5xI6Ta5MirdcmrS3ID3KfyI0rn47aGYBROcBTkZTmzNg95S+UzeQc0PzMsNT
79uq/nROacdrjGCT3sTHDN/hMq7MkztReJVni+49Vv4M0GkPGw/zJSZrM233bkf6
c0Plfg6lZrEpfDKEY1WJxA3Bk1QwGROs0303p+tdOmw1XNtB1xLaqUkL39iAigmT
Yo61Zs8liM2EuLE/pDkP2QKe6xJMlXzzawWpXhaDzLhn4ugTncxbgtNMs+1b/97l
c6wjOy0AvzVVdAlJ2ElYGn+SNuZRkg7zJn0cTRe8yexDJtC/QV9AqURE9JnnV4ee
UB9XVKg+/XRjL7FQZQnmWEIuQxpMtPAlR1n6BB6T1CZGSlCBst6+eLf8ZxXhyVeE
Hg9j1uliutZfVS7qXMYoCAQlObgOK6nyTJccBz8NUvXt7y+CDwIDAQABo0IwQDAd
BgNVHQ4EFgQUU3m/WqorSs9UgOHYm8Cd8rIDZsswDgYDVR0PAQH/BAQDAgEGMA8G
A1UdEwEB/wQFMAMBAf8wDQYJKoZIhvcNAQEMBQADggIBAFzUfA3P9wF9QZllDHPF
Up/L+M+ZBn8b2kMVn54CVVeWFPFSPCeHlCjtHzoBN6J2/FNQwISbxmtOuowhT6KO
VWKR82kV2LyI48SqC/3vqOlLVSoGIG1VeCkZ7l8wXEskEVX/JJpuXior7gtNn3/3
ATiUFJVDBwn7YKnuHKsSjKCaXqeYalltiz8I+8jRRa8YFWSQEg9zKC7F4iRO/Fjs
8PRF/iKz6y+O0tlFYQXBl2+odnKPi4w2r78NBc5xjeambx9spnFixdjQg3IM8WcR
iQycE0xyNN+81XHfqnHd4blsjDwSXWXavVcStkNr/+XeTWYRUc+ZruwXtuhxkYze
Sf7dNXGiFSeUHM9h4ya7b6NnJSFd5t0dCy5oGzuCr+yDZ4XUmFF0sbmZgIn/f3gZ
XHlKYC6SQK5MNyosycdiyA5d9zZbyuAlJQG03RoHnHcAP9Dc1ew91Pq7P8yF1m9/
qS3fuQL39ZeatTXaw2ewh0qpKJ4jjv9cJ2vhsE/zB+4ALtRZh8tSQZXq9EfX7mRB
VXyNWQKV3WKdwrnuWih0hKWbt5DHDAff9Yk2dDLWKMGwsAvgnEzDHNb842m1R0aB
L6KCq9NjRHDEjf8tM7qtj3u1cIiuPhnPQCjY/MiQu12ZIvVS5ljFH4gxQ+6IHdfG
jjxDah2nGN59PRbxYvnKkKj9
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFijCCA3KgAwIBAgIQdY39i658BwD6qSWn4cetFDANBgkqhkiG9w0BAQwFADBf
MQswCQYDVQQGEwJHQjEYMBYGA1UEChMPU2VjdGlnbyBMaW1pdGVkMTYwNAYDVQQD
Ey1TZWN0aWdvIFB1YmxpYyBTZXJ2ZXIgQXV0aGVudGljYXRpb24gUm9vdCBSNDYw
HhcNMjEwMzIyMDAwMDAwWhcNNDYwMzIxMjM1OTU5WjBfMQswCQYDVQQGEwJHQjEY
MBYGA1UEChMPU2VjdGlnbyBMaW1pdGVkMTYwNAYDVQQDEy1TZWN0aWdvIFB1Ymxp
YyBTZXJ2ZXIgQXV0aGVudGljYXRpb24gUm9vdCBSNDYwggIiMA0GCSqGSIb3DQEB
AQUAA4ICDwAwggIKAoICAQCTvtU2UnXYASOgHEdCSe5jtrch/cSV1UgrJnwUUxDa
ef0rty2k1Cz66jLdScK5vQ9IPXtamFSvnl0xdE8H/FAh3aTPaE8bEmNtJZlMKpnz
SDBh+oF8HqcIStw+KxwfGExxqjWMrfhu6DtK2eWUAtaJhBOqbchPM8xQljeSM9xf
iOefVNlI8JhD1mb9nxc4Q8UBUQvX4yMPFF1bFOdLvt30yNoDN9HWOaEhUTCDsG3X
ME6WW5HwcCSrv0WBZEMNvSE6Lzzpng3LILVCJ8zab5vuZDCQOc2TZYEhMbUjUDM3
IuM47fgxMMxF/mL50V0yeUKH32rMVhlATc6qu/m1dkmU8Sf4kaWD5QazYw6A3OAS
VYCmO2a0OYctyPDQ0RTp5A1NDvZdV3LFOxxHVp3i1fuBYYzMTYCQNFu31xR13NgE
SJ/AwSiItOkcyqex8Va3e0lMWeUgFaiEAin6OJRpmkkGj80feRQXEgyDet4fsZfu
+Zd4KKTIRJLpfSYFplhym3kT2BFfrsU4YjRosoYwjviQYZ4ybPUHNs2iTG7sijbt
8uaZFURww3y8nDnAtOFr94MlI1fZEoDlSfB1D++N6xybVCi0ITz8fAr/73trdf+L
HaAZBav6+CuBQug4urv7qv094PPK306Xlynt8xhW6aWWrL3DkJiy4Pmi1KZHQ3xt
zwIDAQABo0IwQDAdBgNVHQ4EFgQUVnNYZJX5khqwEioEYnmhQBWIIUkwDgYDVR0P
AQH/BAQDAgGGMA8GA1UdEwEB/wQFMAMBAf8wDQYJKoZIhvcNAQEMBQADggIBAC9c
mTz8Bl6MlC5w6tIyMY208FHVvArzZJ8HXtXBc2hkeqK5Duj5XYUtqDdFqij0lgVQ
YKlJfp/imTYpE0RHap1VIDzYm/EDMrraQKFz6oOht0SmDpkBm+S8f74TlH7Kph52
gDY9hAaLMyZlbcp+nv4fjFg4exqDsQ+8FxG75gbMY/qB8oFM2gsQa6H61SilzwZA
Fv97fRheORKkU55+MkIQpiGRqRxOF3yEvJ+M0ejf5lG5Nkc/kLnHvALcWxxPDkjB
JYOcCj+esQMzEhonrPcibCTRAUH4WAP+JWgiH5paPHxsnnVI84HxZmduTILA7rpX
DhjvLpr3Etiga+kFpaHpaPi8TD8SHkXoUsCjvxInebnMMTzD9joiFgOgyY9mpFui
TdaBJQbpdqQACj7LzTWb4OE4y2BThihCQRxEV+ioratF4yUQvNs+ZUH7G6aXD+u5
dHn5HrwdVw1Hr8Mvn4dGp+smWg9WY7ViYG4A++MnESLn/pmPNPW56MORcr3Ywx65
LvKRRFHQV80MNNVIIb/bE/FmJUNS0nAiNs2fxBx1IK1jcmMGDw4nztJqDby1ORrp
0XZ60Vzk50lJLVU3aPAaOpg+VBeHVOmmJ1CJeyAvP/+/oYtKR5j/K3tJPsMpRmAY
QqszKbrAKbkTidOIijlBO8n9pu0f9GBj39ItVQGL
-----END CERTIFICATE-----
)PEM";
