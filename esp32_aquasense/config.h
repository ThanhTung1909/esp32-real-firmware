#ifndef AQUASENSE_CONFIG_H
#define AQUASENSE_CONFIG_H

// ============================================================================
// 1. CẤU HÌNH WI-FI (Sửa theo Hotspot điện thoại / Wi-Fi phòng bảo vệ)
// ============================================================================
#define WIFI_SSID               "The Moods"
#define WIFI_PASSWORD           "xincamon"

// ============================================================================
// 2. CẤU HÌNH MQTT BROKER & ĐỊNH DANH THIẾT BỊ (Khớp shrimp-core-backend)
// ============================================================================
// - Demo qua Internet / HiveMQ công khai: "broker.hivemq.com", port 1883
// - Demo mạng LAN cùng máy chạy Docker Mosquitto: nhập IP máy tính (vd "192.168.1.100")
#define MQTT_SERVER             "broker.hivemq.com"
#define MQTT_PORT               1883
#define MQTT_USER               ""      // Để trống nếu broker không yêu cầu auth
#define MQTT_PASSWORD           ""

// UUID của thiết bị đã đăng ký trong bảng `devices` của Backend
#define DEVICE_ID               "a0a02040-0004-4000-8000-000000000006"

// ============================================================================
// 3. CẤU HÌNH CHÂN PHẦN CỨNG (Tương thích cả ESP32 30P và 38P)
// ============================================================================
// Bus I2C dùng chung cho ADS1115 (0x48), RTC DS3231 (0x68), OLED SSD1306 (0x3C)
#define PIN_I2C_SDA             21
#define PIN_I2C_SCL             22

// Cảm biến nhiệt độ DS18B20 (1-Wire, cần điện trở kéo lên 4.7 kΩ lên 3.3V)
#define PIN_DS18B20             4

// Cảm biến siêu âm HC-SR04 chip CS100 (chạy thẳng 3.3V, khớp wokwi-firmware)
#define PIN_ULTRASONIC_TRIG     5
#define PIN_ULTRASONIC_ECHO     18

// LED tích hợp trên bo ESP32 (nháy khi gửi MQTT, sáng liên tục khi đang lưu đệm offline)
#define PIN_STATUS_LED          2

// ============================================================================
// 4. ĐỊA CHỈ I2C & KÊNH ANALOG ADS1115
// ============================================================================
#define I2C_ADDR_ADS1115        0x48    // Chân ADDR nối GND
#define I2C_ADDR_DS3231         0x68
#define I2C_ADDR_OLED           0x3C    // Nếu OLED không lên, thử đổi sang 0x3D

#define OLED_SCREEN_WIDTH       128
#define OLED_SCREEN_HEIGHT      64

// Phân bổ 4 kênh biến trở 10kΩ (HIL) trên ADS1115 (khi đã hàn ADS1115)
#define ADS_CH_DO               0       // A0: Oxy hòa tan (Biến trở đa vòng 3590S)
#define ADS_CH_PH               1       // A1: Độ pH (WH148 #1)
#define ADS_CH_SALINITY         2       // A2: Độ mặn (WH148 #2)
#define ADS_CH_TURBIDITY        3       // A3: Độ đục (WH148 #3)

// Dự phòng: Đọc trực tiếp bằng ADC1 nội trên ESP32 nếu CHƯA gắn/chưa hàn ADS1115
// (Bắt buộc dùng cụm ADC1 vì ADC2 không hoạt động khi bật Wi-Fi; khớp wokwi-firmware)
#define PIN_ADC_TEMPERATURE     36      // GPIO 36 / SP (ADC1_CH0) - Nhiệt độ (20.0 - 40.0 °C)
#define PIN_ADC_DO              34      // GPIO 34 (ADC1_CH6)      - Oxy hòa tan (0.0 - 12.0 mg/L)
#define PIN_ADC_PH              39      // GPIO 39 / SM (ADC1_CH3) - Độ pH (0.0 - 14.0)
#define PIN_ADC_SALINITY        35      // GPIO 35 (ADC1_CH7)      - Độ mặn (0.0 - 35.0 ppt)
#define PIN_ADC_TURBIDITY       32      // GPIO 32 (ADC1_CH4)      - Độ đục (0 - 1000 NTU)
#define PIN_ADC_WATER_LEVEL     33      // GPIO 33 (ADC1_CH5)      - Độ sâu / Mực nước (0.0 - 3.0 m)

// Bật chế độ dùng biến trở cho Nhiệt độ (SP/36) và Độ sâu (G33/33) khi chưa gắn DS18B20 / HC-SR04
#define USE_POT_FOR_TEMPERATURE 1       // 1 = Tự dùng biến trở SP nếu không gắn DS18B20
#define USE_POT_FOR_WATER_LEVEL 1       // 1 = Dùng biến trở G33 thay cho siêu âm HC-SR04

// Điện áp cấp cho các biến trở (3.3V từ ESP32)
#define POT_SUPPLY_VOLTS        3.30f

// ============================================================================
// 5. THÔNG SỐ ĐO & LƯU ĐỆM NGOẠI TUYẾN (LittleFS)
// ============================================================================
#define TELEMETRY_INTERVAL_MS   5000UL  // Chu kỳ đọc & gửi dữ liệu: 5 giây/lần
#define WIFI_RETRY_INTERVAL_MS  5000UL  // Thử kết nối lại Wi-Fi mỗi 5 giây (không chặn vòng lặp)
#define MQTT_RETRY_INTERVAL_MS  3000UL  // Thử kết nối lại MQTT mỗi 3 giây (không chặn vòng lặp)
#define ACK_TIMEOUT_MS          5000UL  // Thời gian chờ ACK từ Backend trước khi gửi lại bản tin đệm

#define POND_SENSOR_HEIGHT_M    2.00f   // Khoảng cách từ cảm biến siêu âm xuống đáy ao (m)
#define WATER_LEVEL_FALLBACK_M  1.50f   // Giá trị dự phòng nếu siêu âm timeout

#define BUFFER_FILE_PATH        "/buffer.jsonl"
#define BUFFER_TMP_PATH         "/buffer.tmp"
#define MAX_BUFFERED_RECORDS    300     // Tối đa 300 bản tin lưu đệm (~25 phút ở chu kỳ 5s)

// Cấu hình NTP để tự động đồng bộ giờ UTC cho RTC DS3231 khi có mạng
#define NTP_SERVER_1            "pool.ntp.org"
#define NTP_SERVER_2            "time.google.com"

#endif // AQUASENSE_CONFIG_H
