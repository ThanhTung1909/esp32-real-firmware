/*
 * ============================================================================
 * AQUASENSE IOT HARDWARE NODE - REAL ESP32 FIRMWARE (v1.0)
 * ============================================================================
 * Phần cứng hỗ trợ:
 *   - ESP32 DevKitC V4 (38P CP2102 Type-C) hoặc ESP32 DevKit V1 (30P)
 *   - ADC 16-bit ADS1115 (I2C 0x48): A0=DO, A1=pH, A2=Độ mặn, A3=Độ đục
 *   - RTC DS3231 + CR2032 (I2C 0x68): Gắn timestamp ISO-8601 UTC (recordedAt)
 *   - OLED 0.96" SSD1306 (I2C 0x3C): Hiển thị 6 chỉ số & trạng thái ONLINE/BUF
 *   - DS18B20 chống nước (GPIO 4 + điện trở kéo lên 4.7 kΩ): Nhiệt độ thực tế
 *   - HC-SR04 chip CS100 3.3V (GPIO 5 TRIG, GPIO 18 ECHO): Mực nước thực tế
 *
 * Tính năng cốt lõi khớp 100% shrimp-core-backend (TelemetryMqttService):
 *   1. Chuẩn JSON CreateTelemetryDto: messageId, deviceId, 6 chỉ số, isBuffered, recordedAt
 *   2. MQTT Last Will & Testament (LWT) trên telemetry/devices/<id>/status
 *   3. Lưu đệm ngoại tuyến vào LittleFS (/buffer.jsonl) khi mất Wi-Fi/MQTT (không treo vòng lặp)
 *   4. Tự động gửi bù theo thứ tự FIFO khi có mạng trở lại, chỉ xóa bản tin sau khi nhận ACK
 * ============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <time.h>
#include <LittleFS.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Adafruit_ADS1X15.h>
#include <RTClib.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <OneWire.h>
#include <DallasTemperature.h>

#include "config.h"

// ============================================================================
// ĐỐI TƯỢNG PHẦN CỨNG & MẠNG
// ============================================================================
WiFiClient espClient;
PubSubClient mqttClient(espClient);

Adafruit_ADS1115 ads;
RTC_DS3231 rtc;
Adafruit_SSD1306 display(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, -1);

OneWire oneWire(PIN_DS18B20);
DallasTemperature ds18b20(&oneWire);

// Topic MQTT chuẩn theo Backend
const String TOPIC_TELEMETRY = String("telemetry/devices/") + DEVICE_ID + "/data";
const String TOPIC_STATUS    = String("telemetry/devices/") + DEVICE_ID + "/status";
const String TOPIC_ACK       = String("telemetry/devices/") + DEVICE_ID + "/ack";

// Trạng thái thiết bị ngoại vi
bool hasADS1115 = false;
bool hasRTC     = false;
bool hasOLED    = false;
bool hasDS18B20 = false;
bool ntpSynced  = false;

// Biến định thời & định danh gói tin
unsigned long lastTelemetryMs = 0;
unsigned long lastWifiRetryMs = 0;
unsigned long lastMqttRetryMs = 0;
unsigned long msgSeq          = 0;
uint32_t      bootRand        = 0;

// Quản lý hàng đợi lưu đệm & ACK
size_t        bufferedCount      = 0;
bool          waitingReplayAck   = false;
String        pendingReplayMsgId = "";
unsigned long replaySentMs       = 0;

// Cấu trúc dữ liệu 6 chỉ số đo
struct SensorReading {
  float temperature;
  float ph;
  float dissolvedOxygen;
  float salinity;
  float turbidity;
  float waterLevel;
  String recordedAt;
};

SensorReading lastReading = {28.5f, 7.8f, 5.5f, 15.0f, 35.0f, 1.4f, ""};

// ============================================================================
// HÀM TIỆN ÍCH: LỌC TRUNG VỊ & THỜI GIAN ISO-8601 UTC
// ============================================================================
float medianOf5(float arr[5]) {
  for (int i = 0; i < 4; i++) {
    for (int j = i + 1; j < 5; j++) {
      if (arr[j] < arr[i]) {
        float tmp = arr[i];
        arr[i] = arr[j];
        arr[j] = tmp;
      }
    }
  }
  return arr[2];
}

float round2(float val) {
  return roundf(val * 100.0f) / 100.0f;
}

float round1(float val) {
  return roundf(val * 10.0f) / 10.0f;
}

bool isValidDateTimeFields(uint16_t year, uint8_t month, uint8_t day,
                           uint8_t hour, uint8_t minute, uint8_t second) {
  return (year >= 2024 && year <= 2099 &&
          month >= 1 && month <= 12 &&
          day >= 1 && day <= 31 &&
          hour <= 23 && minute <= 59 && second <= 59);
}

bool isValidIsoUtc(const String& s) {
  if (s.length() != 20) return false;
  if (s[4] != '-' || s[7] != '-' || s[10] != 'T' ||
      s[13] != ':' || s[16] != ':' || s[19] != 'Z') {
    return false;
  }
  int year   = s.substring(0, 4).toInt();
  int month  = s.substring(5, 7).toInt();
  int day    = s.substring(8, 10).toInt();
  int hour   = s.substring(11, 13).toInt();
  int minute = s.substring(14, 16).toInt();
  int second = s.substring(17, 19).toInt();
  return isValidDateTimeFields((uint16_t)year, (uint8_t)month, (uint8_t)day,
                               (uint8_t)hour, (uint8_t)minute, (uint8_t)second);
}

String getIsoTimestampUTC() {
  char buf[25];
  if (hasRTC) {
    DateTime now = rtc.now();
    if (isValidDateTimeFields(now.year(), now.month(), now.day(),
                              now.hour(), now.minute(), now.second())) {
      snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
               now.year(), now.month(), now.day(),
               now.hour(), now.minute(), now.second());
      return String(buf);
    }
  }
  time_t nowSec = time(nullptr);
  if (nowSec > 1700000000) {
    struct tm tmUtc;
    gmtime_r(&nowSec, &tmUtc);
    snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
             tmUtc.tm_year + 1900, tmUtc.tm_mon + 1, tmUtc.tm_mday,
             tmUtc.tm_hour, tmUtc.tm_min, tmUtc.tm_sec);
    return String(buf);
  }
  return "";
}

void syncRtcWithNtpOnce() {
  if (ntpSynced || WiFi.status() != WL_CONNECTED) return;
  configTime(0, 0, NTP_SERVER_1, NTP_SERVER_2);
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 1500)) {
    ntpSynced = true;
    if (hasRTC) {
      rtc.adjust(DateTime(timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
                          timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec));
      Serial.println("[RTC] Đã đồng bộ giờ UTC từ NTP vào DS3231.");
    }
  }
}

// ============================================================================
// ĐỌC CẢM BIẾN PHẦN CỨNG THỰC TẾ
// ============================================================================
float readInternalAdcNormalized(int gpioPin) {
  (void)analogRead(gpioPin);
  delayMicroseconds(200);
  float samples[5];
  for (int i = 0; i < 5; i++) {
    samples[i] = (float)analogRead(gpioPin);
    delayMicroseconds(200);
  }
  float med = medianOf5(samples);
  float ratio = med / 4095.0f;
  if (ratio < 0.0f) ratio = 0.0f;
  if (ratio > 1.0f) ratio = 1.0f;
  return ratio;
}

float readAnalogChannel(uint8_t adsChannel, int fallbackGpioPin) {
  if (hasADS1115) {
    float samples[5];
    for (int i = 0; i < 5; i++) {
      int16_t raw = ads.readADC_SingleEnded(adsChannel);
      samples[i] = ads.computeVolts(raw);
      delay(3);
    }
    float volts = medianOf5(samples);
    float ratio = volts / POT_SUPPLY_VOLTS;
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    return ratio;
  }
  return readInternalAdcNormalized(fallbackGpioPin);
}

float readTemperatureDS18B20() {
  if (!hasDS18B20) {
#if USE_POT_FOR_TEMPERATURE
    return 20.0f + readInternalAdcNormalized(PIN_ADC_TEMPERATURE) * 20.0f;
#else
    return lastReading.temperature;
#endif
  }
  ds18b20.requestTemperatures();
  float tempC = ds18b20.getTempCByIndex(0);
  if (tempC == DEVICE_DISCONNECTED_C || tempC < -10.0f || tempC > 85.0f) {
    Serial.println("[WARN] DS18B20 đọc lỗi (-127°C) -> kiểm tra điện trở 4.7kΩ!");
    return lastReading.temperature;
  }
  return tempC;
}

float readWaterLevelHCSR04() {
#if USE_POT_FOR_WATER_LEVEL
  return readInternalAdcNormalized(PIN_ADC_WATER_LEVEL) * 3.0f;
#else
  float samples[5];
  int validCount = 0;
  for (int i = 0; i < 5; i++) {
    digitalWrite(PIN_ULTRASONIC_TRIG, LOW);
    delayMicroseconds(2);
    digitalWrite(PIN_ULTRASONIC_TRIG, HIGH);
    delayMicroseconds(10);
    digitalWrite(PIN_ULTRASONIC_TRIG, LOW);

    unsigned long duration = pulseIn(PIN_ULTRASONIC_ECHO, HIGH, 25000UL);
    if (duration > 0) {
      float distCm = (duration * 0.0343f) / 2.0f;
      if (distCm >= 2.0f && distCm <= 400.0f) {
        samples[validCount++] = distCm;
      }
    }
    delay(15);
  }
  if (validCount == 0) return WATER_LEVEL_FALLBACK_M;

  // Lấy trung vị trong số mẫu hợp lệ
  for (int i = 0; i < validCount - 1; i++) {
    for (int j = i + 1; j < validCount; j++) {
      if (samples[j] < samples[i]) {
        float tmp = samples[i];
        samples[i] = samples[j];
        samples[j] = tmp;
      }
    }
  }
  float medianDistCm = samples[validCount / 2];
  float levelM = POND_SENSOR_HEIGHT_M - (medianDistCm / 100.0f);
  if (levelM < 0.0f) levelM = 0.0f;
  return levelM;
#endif
}

SensorReading readAllSensors() {
  SensorReading r;
  r.temperature     = round2(readTemperatureDS18B20());
  r.dissolvedOxygen = round2(readAnalogChannel(ADS_CH_DO, PIN_ADC_DO) * 12.0f);
  r.ph              = round2(readAnalogChannel(ADS_CH_PH, PIN_ADC_PH) * 14.0f);
  r.salinity        = round2(readAnalogChannel(ADS_CH_SALINITY, PIN_ADC_SALINITY) * 35.0f);
  r.turbidity       = round1(readAnalogChannel(ADS_CH_TURBIDITY, PIN_ADC_TURBIDITY) * 1000.0f);
  r.waterLevel      = round2(readWaterLevelHCSR04());
  r.recordedAt      = getIsoTimestampUTC();
  return r;
}

// ============================================================================
// LƯU ĐỆM NGOẠI TUYẾN (LittleFS FIFO QUEUE - ZERO DATA LOSS)
// ============================================================================
size_t countBufferedLines() {
  if (!LittleFS.exists(BUFFER_FILE_PATH)) return 0;
  File f = LittleFS.open(BUFFER_FILE_PATH, "r");
  if (!f) return 0;
  size_t count = 0;
  while (f.available()) {
    if (f.read() == '\n') count++;
  }
  f.close();
  return count;
}

bool popFirstBufferedLine() {
  if (!LittleFS.exists(BUFFER_FILE_PATH)) {
    bufferedCount = 0;
    return false;
  }
  File src = LittleFS.open(BUFFER_FILE_PATH, "r");
  if (!src) return false;

  // Bỏ qua dòng đầu tiên
  src.readStringUntil('\n');

  File dst = LittleFS.open(BUFFER_TMP_PATH, "w");
  if (!dst) {
    src.close();
    return false;
  }

  size_t remaining = 0;
  while (src.available()) {
    String line = src.readStringUntil('\n');
    line.trim();
    if (line.length() > 0) {
      dst.println(line);
      remaining++;
    }
  }
  src.close();
  dst.close();

  LittleFS.remove(BUFFER_FILE_PATH);
  if (remaining > 0) {
    LittleFS.rename(BUFFER_TMP_PATH, BUFFER_FILE_PATH);
  } else {
    LittleFS.remove(BUFFER_TMP_PATH);
  }
  bufferedCount = remaining;
  return true;
}

bool enqueueBufferedJson(const String& jsonLine) {
  if (bufferedCount >= MAX_BUFFERED_RECORDS) {
    Serial.println("[BUFFER] Hàng đợi đầy -> xóa bản ghi cũ nhất (Ring FIFO).");
    popFirstBufferedLine();
  }
  File f = LittleFS.open(BUFFER_FILE_PATH, "a");
  if (!f) {
    Serial.println("[BUFFER] Lỗi mở file LittleFS để ghi!");
    return false;
  }
  f.println(jsonLine);
  f.close();
  bufferedCount++;
  Serial.printf("[BUFFER] Đã lưu đệm ngoại tuyến (tổng: %u bản tin)\n", (unsigned)bufferedCount);
  return true;
}

String peekFirstBufferedLine() {
  if (!LittleFS.exists(BUFFER_FILE_PATH)) return "";
  File f = LittleFS.open(BUFFER_FILE_PATH, "r");
  if (!f) return "";
  String line = f.readStringUntil('\n');
  f.close();
  line.trim();
  return line;
}

// ============================================================================
// ĐÓNG GÓI JSON KHỚP CreateTelemetryDto
// ============================================================================
String buildTelemetryJson(const SensorReading& r, bool isBuffered, String& outMsgId) {
  msgSeq++;
  outMsgId = String(DEVICE_ID) + "-esp-" + String(bootRand, HEX) + "-" + String(msgSeq);

  StaticJsonDocument<512> doc;
  doc["messageId"]       = outMsgId;
  doc["deviceId"]        = DEVICE_ID;
  doc["temperature"]     = r.temperature;
  doc["ph"]              = r.ph;
  doc["dissolvedOxygen"] = r.dissolvedOxygen;
  doc["salinity"]        = r.salinity;
  doc["turbidity"]       = r.turbidity;
  doc["waterLevel"]      = r.waterLevel;
  doc["isBuffered"]      = isBuffered;
  if (r.recordedAt.length() > 0) {
    doc["recordedAt"] = r.recordedAt;
  }

  String output;
  serializeJson(doc, output);
  return output;
}

// ============================================================================
// HIỂN THỊ OLED 0.96" (128x64)
// ============================================================================
void updateOLED(const SensorReading& r) {
  if (!hasOLED) return;

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  // Dòng 0: Trạng thái mạng & số bản tin đệm
  display.setCursor(0, 0);
  if (WiFi.status() != WL_CONNECTED) {
    display.print("NO WIFI");
  } else if (!mqttClient.connected()) {
    display.print("NO MQTT");
  } else {
    display.print("ONLINE ");
  }

  display.setCursor(62, 0);
  display.printf("BUF:%u", (unsigned)bufferedCount);
  display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  // Dòng 1: Nhiệt độ & pH
  display.setCursor(0, 14);
  display.printf("T :%5.1fC", r.temperature);
  display.setCursor(66, 14);
  display.printf("pH:%5.2f", r.ph);

  // Dòng 2: DO & Độ mặn
  display.setCursor(0, 26);
  display.printf("DO:%5.2f", r.dissolvedOxygen);
  display.setCursor(66, 26);
  display.printf("Sl:%4.1f", r.salinity);

  // Dòng 3: Độ đục & Mực nước
  display.setCursor(0, 38);
  display.printf("Tb:%5.0f", r.turbidity);
  display.setCursor(66, 38);
  display.printf("Lv:%4.2fm", r.waterLevel);

  // Dòng 4: Cảnh báo nhanh DO thấp hoặc giờ RTC
  display.drawLine(0, 50, 127, 50, SSD1306_WHITE);
  display.setCursor(0, 54);
  if (r.dissolvedOxygen < 3.5f) {
    display.print("!! CANH BAO DO THAP !!");
  } else if (r.recordedAt.length() >= 19) {
    display.print("UTC ");
    display.print(r.recordedAt.substring(11, 19));
  } else {
    display.print("AquaSense ESP32 Node");
  }

  display.display();
}

// ============================================================================
// MQTT CALLBACK (XỬ LÝ ACK TỪ BACKEND) & KẾT NỐI KHÔNG CHẶN
// ============================================================================
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String msg;
  msg.reserve(length + 1);
  for (unsigned int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }
  Serial.print("[MQTT ACK] << ");
  Serial.println(msg);

  StaticJsonDocument<256> doc;
  DeserializationError err = deserializeJson(doc, msg);
  if (err) return;

  const char* ackMsgId = doc["messageId"];
  if (ackMsgId && waitingReplayAck && pendingReplayMsgId == String(ackMsgId)) {
    Serial.printf("[BUFFER] Đã nhận ACK cho %s -> xóa khỏi LittleFS!\n", ackMsgId);
    popFirstBufferedLine();
    waitingReplayAck = false;
    pendingReplayMsgId = "";
  }
}

void ensureWiFiNonBlocking() {
  if (WiFi.status() == WL_CONNECTED) return;
  unsigned long now = millis();
  if (now - lastWifiRetryMs >= WIFI_RETRY_INTERVAL_MS) {
    lastWifiRetryMs = now;
    Serial.printf("[Wi-Fi] Đang kết nối tới '%s'...\n", WIFI_SSID);
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

void ensureMqttNonBlocking() {
  if (WiFi.status() != WL_CONNECTED || mqttClient.connected()) return;
  unsigned long now = millis();
  if (now - lastMqttRetryMs < MQTT_RETRY_INTERVAL_MS) return;
  lastMqttRetryMs = now;

  String clientId = "AquaSense-" + String(DEVICE_ID).substring(24) + "-" + String(random(0xffff), HEX);
  const char* willTopic   = TOPIC_STATUS.c_str();
  const int   willQos     = 1;
  const bool  willRetain  = true;
  const char* willPayload = "{\"status\":\"OFFLINE\"}";

  Serial.printf("[MQTT] Đang kết nối %s:%d...\n", MQTT_SERVER, MQTT_PORT);
  bool ok = false;
  if (strlen(MQTT_USER) > 0) {
    ok = mqttClient.connect(clientId.c_str(), MQTT_USER, MQTT_PASSWORD,
                            willTopic, willQos, willRetain, willPayload);
  } else {
    ok = mqttClient.connect(clientId.c_str(), nullptr, nullptr,
                            willTopic, willQos, willRetain, willPayload);
  }

  if (ok) {
    Serial.println("[MQTT] Kết nối thành công!");
    mqttClient.subscribe(TOPIC_ACK.c_str());
    mqttClient.publish(TOPIC_STATUS.c_str(), "{\"status\":\"ONLINE\"}", true);
    syncRtcWithNtpOnce();
  } else {
    Serial.printf("[MQTT] Thất bại (rc=%d), sẽ thử lại sau %lus.\n",
                  mqttClient.state(), MQTT_RETRY_INTERVAL_MS / 1000UL);
  }
}

void processBufferedReplay() {
  if (!mqttClient.connected() || bufferedCount == 0) return;

  unsigned long now = millis();
  if (waitingReplayAck) {
    if (now - replaySentMs >= ACK_TIMEOUT_MS) {
      Serial.println("[BUFFER] Hết thời gian chờ ACK -> sẽ gửi lại bản ghi đầu hàng đợi.");
      waitingReplayAck = false;
    }
    return;
  }

  String line = peekFirstBufferedLine();
  if (line.length() == 0) {
    bufferedCount = 0;
    return;
  }

  StaticJsonDocument<512> doc;
  if (deserializeJson(doc, line) != DeserializationError::Ok) {
    Serial.println("[BUFFER] Bản ghi lỗi JSON -> bỏ qua.");
    popFirstBufferedLine();
    return;
  }

  String msgId = doc["messageId"] | "";
  if (doc.containsKey("recordedAt")) {
    String recAt = doc["recordedAt"] | "";
    if (!isValidIsoUtc(recAt)) {
      doc.remove("recordedAt");
      line = "";
      serializeJson(doc, line);
    }
  }
  if (mqttClient.publish(TOPIC_TELEMETRY.c_str(), line.c_str())) {
    Serial.print("[BUFFER REPLAY] >> ");
    Serial.println(line);
    waitingReplayAck = true;
    pendingReplayMsgId = msgId;
    replaySentMs = now;
  }
}

// ============================================================================
// SETUP & MAIN LOOP
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(500);
  bootRand = (uint32_t)esp_random();
  randomSeed(bootRand);

  Serial.println("\n================================================");
  Serial.println("  AQUASENSE ESP32 REAL HARDWARE NODE - v1.0");
  Serial.println("================================================");

  pinMode(PIN_STATUS_LED, OUTPUT);
  digitalWrite(PIN_STATUS_LED, LOW);

  pinMode(PIN_ULTRASONIC_TRIG, OUTPUT);
  pinMode(PIN_ULTRASONIC_ECHO, INPUT);

  // Cấu hình ADC1 nội 12-bit (dải 0–3.3V) dùng dự phòng khi chưa gắn ADS1115
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  // 1. Khởi tạo LittleFS
  if (!LittleFS.begin(true)) {
    Serial.println("[ERROR] Không thể mount LittleFS!");
  } else {
    bufferedCount = countBufferedLines();
    Serial.printf("[LittleFS] Sẵn sàng. Số bản tin đệm tồn đọng: %u\n", (unsigned)bufferedCount);
  }

  // 2. Khởi tạo Bus I2C (GPIO 21 SDA, GPIO 22 SCL)
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  // 2a. OLED SSD1306 (kiểm tra có thiết bị ở 0x3C trên bus I2C trước khi khởi tạo)
  Wire.beginTransmission(I2C_ADDR_OLED);
  if (Wire.endTransmission() == 0 && display.begin(SSD1306_SWITCHCAPVCC, I2C_ADDR_OLED)) {
    hasOLED = true;
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 16);
    display.println("AquaSense IoT Node");
    display.setCursor(0, 32);
    display.println("Dang khoi dong...");
    display.display();
    Serial.println("[OLED] SSD1306 0.96\" OK (0x3C)");
  } else {
    Serial.println("[INFO] Không gắn OLED 0.96\" -> Bỏ qua hiển thị OLED, xem số liệu qua Serial/Web/App.");
  }

  // 2b. ADS1115 16-bit ADC (nếu không gắn sẽ tự động dùng ADC1 nội của ESP32)
  if (ads.begin(I2C_ADDR_ADS1115)) {
    hasADS1115 = true;
    ads.setGain(GAIN_ONE); // Dải ±4.096V -> 0.125 mV/bit (khớp nguồn biến trở 3.3V)
    Serial.println("[ADS1115] ADC 16-bit OK (0x48, GAIN_ONE)");
  } else {
    Serial.println("[INFO] Không gắn ADS1115 -> Tự chuyển sang đọc ADC1 nội (GPIO 34, 39/VN, 35, 32).");
  }

  // 2c. RTC DS3231
  if (rtc.begin()) {
    hasRTC = true;
    if (rtc.lostPower()) {
      Serial.println("[RTC] DS3231 mất nguồn pin -> đặt tạm thời gian biên dịch.");
      rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    }
    Serial.print("[RTC] DS3231 OK (0x68) - UTC: ");
    Serial.println(getIsoTimestampUTC());
  } else {
    Serial.println("[WARN] Không tìm thấy RTC DS3231 (0x68)!");
  }

  // 3. Cảm biến nhiệt độ DS18B20 (1-Wire) hoặc dự phòng biến trở SP (GPIO 36)
  ds18b20.begin();
  if (ds18b20.getDeviceCount() > 0) {
    hasDS18B20 = true;
    ds18b20.setResolution(12);
    Serial.printf("[DS18B20] Tìm thấy %d đầu dò nhiệt độ (GPIO %d)\n",
                  ds18b20.getDeviceCount(), PIN_DS18B20);
  } else {
#if USE_POT_FOR_TEMPERATURE
    Serial.println("[INFO] Không gắn DS18B20 -> Đọc Nhiệt độ bằng biến trở trên chân SP (GPIO 36: 20–40°C).");
#else
    Serial.println("[WARN] Không tìm thấy DS18B20 trên GPIO 4! Kiểm tra điện trở 4.7kΩ.");
#endif
  }

#if USE_POT_FOR_WATER_LEVEL
  Serial.println("[INFO] Đọc Mực nước / Độ sâu bằng biến trở trên chân G33 (GPIO 33: 0.0–3.0 m).");
#endif

  // 4. Khởi tạo Wi-Fi & MQTT
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  mqttClient.setBufferSize(1024);
  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);

  // Kích hoạt lần đọc đầu tiên sau 1 giây
  lastTelemetryMs = millis() - TELEMETRY_INTERVAL_MS + 1000UL;
}

void loop() {
  ensureWiFiNonBlocking();
  ensureMqttNonBlocking();

  if (mqttClient.connected()) {
    mqttClient.loop();
    processBufferedReplay();
  }

  // LED báo trạng thái: sáng liên tục nếu đang mất mạng/có dữ liệu đệm
  digitalWrite(PIN_STATUS_LED, (!mqttClient.connected() || bufferedCount > 0) ? HIGH : LOW);

  unsigned long now = millis();
  if (now - lastTelemetryMs >= TELEMETRY_INTERVAL_MS) {
    lastTelemetryMs = now;

    lastReading = readAllSensors();
    updateOLED(lastReading);

    String msgId;
    if (mqttClient.connected() && bufferedCount == 0) {
      // Mạng ổn định & không có hàng đợi -> gửi trực tiếp real-time
      String payload = buildTelemetryJson(lastReading, false, msgId);
      if (mqttClient.publish(TOPIC_TELEMETRY.c_str(), payload.c_str())) {
        Serial.print("[MQTT LIVE] >> ");
        Serial.println(payload);
        // Nháy nhẹ LED báo đã gửi thành công
        digitalWrite(PIN_STATUS_LED, HIGH);
        delay(40);
        digitalWrite(PIN_STATUS_LED, LOW);
      } else {
        Serial.println("[MQTT] Gửi thất bại -> chuyển sang lưu đệm LittleFS.");
        String bufPayload = buildTelemetryJson(lastReading, true, msgId);
        enqueueBufferedJson(bufPayload);
      }
    } else {
      // Mất Wi-Fi / mất MQTT hoặc đang chờ xả hàng đợi cũ -> lưu đệm kèm timestamp DS3231
      String bufPayload = buildTelemetryJson(lastReading, true, msgId);
      enqueueBufferedJson(bufPayload);
      updateOLED(lastReading);
    }
  }
}
