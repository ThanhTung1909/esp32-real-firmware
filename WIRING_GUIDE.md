# HƯỚNG DẪN ĐẤU DÂY TỪNG BƯỚC & NẠP FIRMWARE ESP32 THỰC TẾ (AQUASENSE)

> **Tương thích phần cứng:** ESP32 DevKitC V4 (`CP2102 38P Type-C`) hoặc ESP32 DevKit V1 (`30P Type-C`) — toàn bộ mạch chỉ dùng **5 chân GPIO** (`4, 5, 18, 21, 22`) nên dùng chung 100% cho cả 2 bản board.

---

## 1. Bảng Tra Cứu Đấu Chân Tổng Thể (Master Pinout)

| Chân ESP32 | Chức năng | Nối tới thiết bị / chân | Ghi chú quan trọng |
| :---: | :--- | :--- | :--- |
| **`3V3`** | Nguồn dương `+3.3V` | Thanh nguồn `+` Breadboard $\rightarrow$ `VDD/VCC` của ADS1115, DS3231, OLED, DS18B20, HC-SR04 (CS100), chân `3` của 4 biến trở | **Không** nối vào `VIN (5V)`. |
| **`GND`** | Mass chung `0V` | Thanh nguồn `−` Breadboard $\rightarrow$ `GND` của tất cả module + chân **`ADDR` của ADS1115** + chân `1` của 4 biến trở | Bắt buộc nối chung `GND` toàn mạch. |
| **`GPIO 21`** | Bus I2C `SDA` | Chân `SDA` của **ADS1115**, **DS3231**, **OLED 0.96"** | Dùng chung 1 hàng lỗ chia nhánh trên breadboard. |
| **`GPIO 22`** | Bus I2C `SCL` | Chân `SCL` của **ADS1115**, **DS3231**, **OLED 0.96"** | Dùng chung 1 hàng lỗ chia nhánh trên breadboard. |
| **`GPIO 4`** | 1-Wire `DATA` | Dây **Vàng/Trắng** của **DS18B20** | **Bắt buộc** mắc điện trở **`4.7 kΩ`** giữa `GPIO 4` và `3V3`. |
| **`GPIO 5`** | Siêu âm `TRIG` | Chân `TRIG` của **HC-SR04 (CS100)** | Khớp 100% `wokwi-firmware/sketch.ino`. |
| **`GPIO 18`** | Siêu âm `ECHO` | Chân `ECHO` của **HC-SR04 (CS100)** | An toàn khi cấp `3.3V` cho CS100 (nếu bản 5V phải chia áp `1kΩ + 2.2kΩ`). |
| **`GPIO 2`** | LED trạng thái nội | LED xanh tích hợp trên bo ESP32 | Nháy khi gửi MQTT live; sáng liên tục khi đang lưu đệm offline. |

### Phân bổ 4 kênh Analog trên ADS1115 (Địa chỉ I2C `0x48`)

| Kênh ADS1115 | Chỉ số Telemetry | Linh kiện nối vào | Dải đo trong Firmware |
| :---: | :--- | :--- | :---: |
| **`A0`** | `dissolvedOxygen` (DO) | Chân giữa (Wiper) biến trở đa vòng **3590S-2-103L 10kΩ** | `0.00 – 12.00 mg/L` |
| **`A1`** | `ph` (Độ pH) | Chân giữa (chân 2) biến trở **WH148 B10K #1** | `0.00 – 14.00` |
| **`A2`** | `salinity` (Độ mặn) | Chân giữa (chân 2) biến trở **WH148 B10K #2** | `0.00 – 35.00 ppt` |
| **`A3`** | `turbidity` (Độ đục) | Chân giữa (chân 2) biến trở **WH148 B10K #3** | `0.0 – 1000.0 NTU` |

---

## 2. Hướng Dẫn Đấu Dây Chi Tiết Từng Bước (Có Hình Minh Họa)

### Bước 1: Cắm ESP32 lên Breadboard & cấp thanh nguồn chung `3.3V / GND`

![Bước 1: Nguồn Breadboard](wiring-diagrams/step1_power_breadboard.png)

1. Đặt Breadboard 830 lỗ nằm ngang, cắm ESP32 **bắc ngang rãnh cách ly giữa**.
2. Nối chân **`3V3`** của ESP32 lên thanh nguồn dấu **`+`** (đỏ), chân **`GND`** xuống thanh nguồn dấu **`−`** (đen).
3. Dùng 2 dây Đực–Đực nối thông thanh **`+`** trên–dưới và thanh **`−`** trên–dưới ở đầu bên phải breadboard.

---

### Bước 2: Đấu Bus I2C chung cho `ADS1115`, `RTC DS3231` và `OLED 0.96"`

![Bước 2: Bus I2C chung](wiring-diagrams/step2_i2c_bus.png)

1. Nối **`GPIO 21`** ra một hàng lỗ trống làm nhánh **`SDA`** chung; nối **`GPIO 22`** ra hàng lỗ bên cạnh làm nhánh **`SCL`** chung.
2. Nối song song `SDA` và `SCL` vào cả 3 module: **ADS1115 (`0x48`)**, **DS3231 (`0x68`)**, **OLED 0.96" (`0x3C`)**.
3. **Bắt buộc:** Nối chân **`ADDR`** của ADS1115 xuống **`GND`** để cố định địa chỉ `0x48`.
4. Cấp **`3.3V`** và **`GND`** cho cả 3 module *(kiểm tra kỹ ký hiệu `VCC`/`GND` in trên mặt sau OLED vì một số mạch đảo thứ tự 2 chân này)*.

---

### Bước 3: Đấu 4 biến trở `10 kΩ` (HIL) vào `ADS1115 (A0 – A3)`

![Bước 3: 4 Biến trở HIL vào ADS1115](wiring-diagrams/step3_potentiometers_ads1115.png)

1. Với mỗi biến trở (`3590S` cho DO và 3 chiếc `WH148` cho pH, Độ mặn, Độ đục):
   - **Chân 1 (trái):** nối thanh **`GND`**.
   - **Chân 3 (phải):** nối thanh **`3.3V`**.
   - **Chân 2 (chân giữa / Wiper):** nối lần lượt vào **`A0` (DO)**, **`A1` (pH)**, **`A2` (Độ mặn)**, **`A3` (Độ đục)** trên ADS1115.
2. Khi xoay theo chiều kim đồng hồ, điện áp tăng từ `0V → 3.3V` (tương ứng tăng chỉ số từ min → max).

---

### Bước 4: Đấu cảm biến nhiệt độ `DS18B20` chống nước + điện trở kéo lên `4.7 kΩ`

![Bước 4: Cảm biến nhiệt độ DS18B20](wiring-diagrams/step4_ds18b20.png)

1. **Dây Đỏ (`VCC`)** $\rightarrow$ `3.3V`.
2. **Dây Đen (`GND`)** $\rightarrow$ `GND`.
3. **Dây Vàng/Trắng (`DATA`)** $\rightarrow$ **`GPIO 4`** của ESP32.
4. Cắm **1 điện trở `4.7 kΩ`** (vạch màu *Vàng – Tím – Đỏ*) nối giữa dây **`DATA` (`GPIO 4`)** và thanh **`3.3V`**. Thiếu điện trở này DS18B20 sẽ báo lỗi `-127°C`.

---

### Bước 5: Đấu cảm biến siêu âm `HC-SR04 (chip CS100 3.3V)` đo mực nước

![Bước 5: Cảm biến siêu âm HC-SR04](wiring-diagrams/step5_hcsr04.png)

1. **`VCC`** $\rightarrow$ `3.3V` *(an toàn trực tiếp với bản chip đơn **CS100** hỗ trợ dải `3.0–5.5V`)*.
2. **`GND`** $\rightarrow$ `GND`.
3. **`TRIG`** $\rightarrow$ **`GPIO 5`**.
4. **`ECHO`** $\rightarrow$ **`GPIO 18`**.
5. *(Chỉ áp dụng nếu dùng HC-SR04 bản 5V cũ: cấp `VCC` từ `VIN 5V` và mắc cầu phân áp `1 kΩ` + `2.2 kΩ` từ `ECHO` xuống `GND`, lấy điểm giữa vào `GPIO 18`.)*

---

### Bước 6: Sơ đồ tổng thể hoàn chỉnh toàn mạch

![Bước 6: Sơ đồ tổng thể toàn mạch](wiring-diagrams/step6_full_system_overview.png)

---

## 3. Hướng Dẫn Cài Thư Viện & Nạp Firmware Trên macOS (Arduino IDE)

1. **Cài Board ESP32 & Thư viện:** Xem danh sách chính xác trong [libraries.txt](libraries.txt).
2. **Mở dự án:** Mở file [esp32_aquasense.ino](esp32_aquasense.ino) trong Arduino IDE (file [config.h](config.h) nằm cùng thư mục sẽ tự mở theo tab).
3. **Chỉnh cấu hình trong [config.h](config.h):**
   - `WIFI_SSID` & `WIFI_PASSWORD`: tên & mật khẩu Wi-Fi / Hotspot 4G điện thoại.
   - `MQTT_SERVER`: giữ `"broker.hivemq.com"` nếu backend đang nối HiveMQ, hoặc đổi sang IP LAN của máy chạy Docker Mosquitto (ví dụ `"192.168.1.100"`).
   - `DEVICE_ID`: UUID của thiết bị trong CSDL (mặc định `"33333333-3333-4333-a333-333333333301"`).
4. **Chọn Board & Cổng nạp:**
   - **Board:** `ESP32 Dev Module`
   - **Port:** `/dev/cu.usbserial-0001` (hoặc `/dev/cu.SLAB_USBtoUART` với chip CP2102)
   - **Upload Speed:** `921600` (nếu báo lỗi khi nạp, hạ xuống `115200`)
5. **Nạp & Mở Serial Monitor (`115200 baud`):**
   - Kiểm tra log khởi động phải báo đủ: `[LittleFS] Sẵn sàng`, `[OLED] OK`, `[ADS1115] OK`, `[RTC] OK`, `[DS18B20] Tìm thấy 1 đầu dò`, `[MQTT] Kết nối thành công!`.

---

## 4. Kịch Bản Test Nhanh 3 Phút Trước Hội Đồng

1. **Đo thời gian thực:** Nhúng đầu dò **DS18B20** vào ly nước ấm + đưa tay qua **HC-SR04** $\rightarrow$ số liệu nhảy đồng bộ trên **OLED**, **Serial Monitor**, **Web Portal** và **Mobile App**.
2. **Kích hoạt cảnh báo `CRITICAL`:** Vặn biến trở đa vòng **DO (`A0`)** xuống `< 3.0 mg/L` $\rightarrow$ OLED báo `!! CANH BAO DO THAP !!` và Web/App bật cảnh báo khẩn cấp.
3. **Chứng minh Offline Buffering & LWT:** Tắt Hotspot Wi-Fi $\rightarrow$ OLED đổi sang `NO WIFI | BUF:1, 2, 3...`, LED trên ESP32 sáng liên tục, Web/App báo thiết bị `OFFLINE` (nhờ LWT). Bật lại Hotspot $\rightarrow$ ESP32 tự nối lại (`ONLINE`), xả lần lượt từng bản tin `isBuffered: true` kèm `recordedAt` từ DS3231 và chỉ xóa khỏi LittleFS sau khi nhận `ACK` từ Backend.
