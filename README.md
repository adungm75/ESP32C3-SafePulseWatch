# SafePulse C3 • Kỹ Thuật Vi Xử Lý

**ESP32-C3 Super Mini**

SafePulse C3 là đồng hồ hỗ trợ theo dõi sức khỏe và gửi cảnh báo SOS cho người thân. Người đeo có thể chủ động yêu cầu trợ giúp bằng nút bấm. Khi phát hiện chuyển động nghi ngờ té ngã, đồng hồ bắt đầu đếm ngược để người đeo có thể hủy cảnh báo nhầm.

Đồng hồ hiển thị giờ, số bước, nhịp tim và SpO₂ trên màn hình OLED. Ứng dụng Android kết nối qua Bluetooth Low Energy (BLE) để đồng bộ giờ, nhận dữ liệu và cấu hình thiết bị.

> **Giới hạn sử dụng**  
> SafePulse C3 chưa được kiểm định y tế hoặc chứng nhận cho mục đích cấp cứu. Không dùng thiết bị làm căn cứ chẩn đoán hay kênh liên lạc khẩn cấp duy nhất.

## Sử dụng lần đầu

1. Bật đồng hồ. Trên điện thoại Android, bật Bluetooth và cấp cho ứng dụng quyền truy cập thiết bị ở gần và quyền thông báo.
2. Giữ nút **FN** trên đồng hồ trong 3 giây để mở cửa sổ ghép nối 60 giây.
3. Trong ứng dụng, quét và chọn **SafePulse**. Đối chiếu mã ghép nối với mã trên OLED trước khi xác nhận.
4. Đồng bộ thời gian. Trong cửa sổ cấu hình, nhập thông tin Wi-Fi và Telegram Bot cho đồng hồ. Lưu riêng cấu hình Bot trên Android nếu dùng điện thoại để chuyển tiếp cảnh báo.
5. Sau khi khởi động lại đồng hồ, gửi lại thông tin xác thực cần thiết từ ứng dụng. Kiểm tra kết nối bằng một cuộc thử đã báo trước với người nhận.

## Tạo bot Telegram để nhận cảnh báo SOS

SafePulse cần hai thông tin. **Bot Token** cho phép thiết bị gửi tin bằng bot. **Chat ID** xác định cuộc trò chuyện sẽ nhận cảnh báo.

### 1. Lấy Bot Token

1. Mở [@BotFather](https://t.me/BotFather) trên Telegram, chọn **Start** và gửi `/newbot`.
2. Nhập tên hiển thị, ví dụ `SafePulse Gia Đình`.
3. Chọn tên người dùng chưa có ai đăng ký và kết thúc bằng `bot`, ví dụ `SafePulseGiaDinh123Bot`. Nếu tên đã có người dùng, chọn tên khác.
4. Sao chép toàn bộ token trong tin trả lời của BotFather, gồm cả phần trước và sau dấu `:`. Khi nhập vào SafePulse, không thêm tiền tố `bot`.

> Giữ token như mật khẩu. Không gửi token vào nhóm, dán vào thanh địa chỉ trình duyệt hay đưa vào ảnh chụp màn hình. Nếu token bị lộ, dùng `/revoke` trong BotFather, chọn bot và cập nhật token mới trên cả đồng hồ lẫn ứng dụng.

### 2. Lấy Chat ID

- **Nhận tin cá nhân** — Người nhận mở bot vừa tạo, bấm **Start** rồi gửi `/start` cho bot đó.
- **Nhận tin trong nhóm** — Thêm bot vào nhóm, cho phép bot gửi tin và gửi `/start@TenBot` trong nhóm. Thay `TenBot` bằng tên người dùng của bot vừa tạo.

Trên máy tính có Python 3, lưu đoạn sau thành `lay_chat_id.py`. Mở terminal trong thư mục chứa tệp và chạy `python lay_chat_id.py` hoặc `python3 lay_chat_id.py`. Dán token khi được hỏi rồi nhấn Enter. Terminal sẽ ẩn token khi nhập.

```python
import getpass
import json
import urllib.request

token = getpass.getpass("Bot Token: ").strip()
try:
    url = f"https://api.telegram.org/bot{token}/getUpdates"
    with urllib.request.urlopen(url, timeout=15) as response:
        updates = json.load(response)["result"]
    for update in updates:
        chat = update.get("message", {}).get("chat")
        if chat:
            name = chat.get("title") or chat.get("username") or chat.get("first_name")
            print(name, chat["type"], chat["id"])
except (OSError, ValueError, KeyError):
    print("Không lấy được Chat ID. Kiểm tra token, kết nối và cấu hình webhook.")
```

Tìm đúng tên người nhận hoặc nhóm trong kết quả. Số cuối dòng là `message.chat.id`. Ví dụ, với dòng `Gia đình supergroup -1001234567890`, hãy nhập **`-1001234567890`**. Giữ nguyên dấu âm nếu có. Firmware yêu cầu ID dạng số, không nhận tên dạng `@username`.

Nếu không thấy kết quả, gửi lại lệnh cho đúng bot rồi chạy lại tệp. Nếu bot đang dùng webhook hoặc có dịch vụ khác đọc tin, hãy dùng bot riêng cho SafePulse. Xem thêm [tài liệu getUpdates của Telegram](https://core.telegram.org/bots/api#getupdates).

## Điều khiển và cảnh báo

| Thao tác hoặc sự kiện | Phản hồi của đồng hồ |
|---|---|
| Nhấn ngắn **FN** khi sử dụng bình thường | Chuyển trang hiển thị |
| Giữ **FN** 3 giây | Mở chế độ ghép nối và cấu hình |
| Giữ **SOS** 3 giây | Phát cảnh báo ngay khi đủ thời gian giữ nút |
| Phát hiện dấu hiệu té ngã | Đếm ngược 10 giây trước khi phát cảnh báo |
| Nhấn **FN** trong lúc đếm ngược | Hủy cảnh báo té ngã |
| Nhấn **FN** sau khi cảnh báo đã phát | Tắt còi và rung tại chỗ. Sự kiện đã xếp hàng vẫn được gửi |

### Đường truyền SOS

Đồng hồ có thể gửi cảnh báo đến Telegram qua Wi-Fi và HTTPS. Khi kết nối BLE, ứng dụng Android có thể lưu sự kiện vào SQLite, xác nhận đã nhận và chuyển tiếp theo cơ chế ủy quyền trong giao thức v1.

Khi kiểm tra một cảnh báo, cần phân biệt ba trạng thái gồm điện thoại đã lưu sự kiện, Telegram đã chấp nhận yêu cầu và người nhận đã đọc tin. Phản hồi thành công của API chỉ xác nhận bước thứ hai. Nếu mất phản hồi, hệ thống có thể gửi trùng. Việc buộc dừng ứng dụng có thể làm gián đoạn chuyển tiếp.

## Đo nhịp tim và SpO₂

Đeo đồng hồ vừa khít, đặt cảm biến áp sát da phía trên xương cổ tay. Tựa cẳng tay lên bàn và giữ yên khoảng 25–30 giây. Xem kết quả trên trang **HEALTH**.

MAX30102 thu 100 cặp mẫu ánh sáng đỏ và hồng ngoại mỗi giây. Mỗi lần phân tích dùng 800 cặp mẫu, tương đương 8 giây. Khi chưa có đủ cả hai kết quả, firmware thường giữ lại 600 mẫu gần nhất và thu thêm 200 mẫu để thử lại. Sau hai lần chưa xác định được nhịp tim, firmware có thể điều chỉnh riêng dòng LED từng kênh và bắt đầu một lượt thu mới.

| Hiển thị | Ý nghĩa |
|---|---|
| `800 / 800` | Đã thu đủ mẫu để phân tích |
| `RETRY … / 200` | Đang bổ sung mẫu cho lần phân tích tiếp theo |
| `PPG / VALID` | Cả hai chỉ số đạt điều kiện xử lý của firmware |
| `HR ONLY` | Có nhịp tim, chưa đủ dữ liệu để tính SpO₂ |
| `WEAK IR`, `LOW PULSE` | Dao động của tín hiệu quang quá yếu |
| `RED IR DIFFER`, `IR NOT STEADY` | Hai kênh thiếu tương quan hoặc tín hiệu hồng ngoại chưa ổn định |
| `--` hoặc `-1` trong ứng dụng | Chưa có dữ liệu hợp lệ |

Trong thử nghiệm trên thiết bị, đầu ngón tay cho dạng sóng rõ hơn cổ tay. Nếu chưa có kết quả, thử điều chỉnh vị trí đeo và giữ tay yên. Có thể dùng đầu ngón tay để kiểm tra đối chứng. Nhấn ngắn **FN** để xem đồ thị và các chỉ số chất lượng tín hiệu.

## Phần cứng

| Thành phần | Chức năng và kết nối |
|---|---|
| ESP32-C3 Super Mini | Xử lý dữ liệu, BLE, Wi-Fi |
| MAX30102 | Thu tín hiệu quang đỏ và hồng ngoại |
| Cảm biến chuyển động | Đếm bước và phát hiện dấu hiệu té ngã |
| OLED SSD1306 128 × 64 | Hiển thị dữ liệu và cảnh báo |
| Bus I²C dùng chung | SDA tại GPIO4, SCL tại GPIO5 |
| Nút SOS và FN | GPIO6 và GPIO7 |
| Động cơ rung và còi | GPIO3 và GPIO10 |
| Pin LiPo 3,7V, 450mAh và TP4056 | Cấp nguồn và sạc pin |

Tháo đồng hồ khỏi tay khi sạc hoặc nạp firmware. Nếu pin đang nối với chân 5V của Super Mini, chỉ cắm USB sau khi đã xác nhận tắt nguồn.

## Mã nguồn và tài liệu

| Đường dẫn | Nội dung |
|---|---|
| `firmware/` | Mã nguồn ESP-IDF, cấu hình flash và kiểm thử firmware |
| `mobile_app/` | Ứng dụng Flutter, mã Android và kiểm thử giao thức bằng Kotlin |
| `protocol/v1.md` | Định dạng gói BLE và quy tắc xác nhận sự kiện |
| `hardware/` | Thiết kế bo mạch PCB layout |
| `mechanical/` | Thiết kế vỏ đồng hồ bằng phương pháp in 3D |
| `releases/` | Tệp phát hành, tham số nạp và mã kiểm tra SHA-256 |

## Biên dịch và nạp firmware

Firmware được biên dịch bằng **ESP-IDF 6.1.1** cho `esp32c3`. Mở terminal ESP-IDF tại thư mục gốc của dự án, giữ cấu hình `sdkconfig` đi kèm và chạy các lệnh sau.

```sh
cd firmware
idf.py build
idf.py size
```

Để cập nhật đồng hồ đang dùng đúng bảng phân vùng của dự án, thay `COM5` bằng cổng thực tế và chạy từ thư mục `firmware/`.

```sh
idf.py -p COM5 app-flash monitor
```

Firmware dùng flash 4 MiB, phân vùng ứng dụng `factory` tại `0x20000` và NVS tại `0x9000` dài `0x15000`. Sao lưu NVS trước khi cập nhật. Tệp ứng dụng riêng không chứa bootloader hoặc bảng phân vùng. Với bo mới, kiểm tra `firmware/partitions.csv` và dùng `idf.py -p COM5 flash monitor` để nạp đầy đủ từ cùng một bản biên dịch.

## Biên dịch ứng dụng Android

Cấu hình tham chiếu của dự án gồm Flutter 3.29.3, Android API 31 trở lên, compile SDK 35 và JDK 21. Khai báo đường dẫn `flutter.sdk` và `sdk.dir` trong `mobile_app/android/local.properties`. Cấu hình khóa ký riêng trước khi tạo APK phát hành.

Từ thư mục gốc của dự án, chạy các lệnh sau.

```sh
cd mobile_app
flutter pub get
flutter analyze
flutter build apk --release
```

## Kiểm thử và xác minh

Bộ kiểm thử firmware trên máy tính đã chạy thành công với các tình huống mô phỏng tín hiệu quang, thay đổi dòng LED, lỗi bộ đệm, mất tiếp xúc, hàng đợi SOS và khôi phục dữ liệu. Có thể chạy lại bằng Python 3, GCC và libubsan trên Linux.

```sh
python3 firmware/tests/run.py
```

Các lệnh dưới đây dành cho kho mã nguồn đầy đủ. Kiểm thử giao thức cần Kotlin 2.1 và JDK 21. Kiểm tra cơ khí cần OpenSCAD 2021.01 và Python có CadQuery 2.7.

```sh
bash tests/run.sh
kotlinc mobile_app/android/app/src/main/kotlin/vn/ktvxl/safepulse/Wire.kt \
  mobile_app/test/WireTest.kt -include-runtime -d /tmp/wire.jar
java -jar /tmp/wire.jar
bash mechanical/check.sh
(cd releases && sha256sum -c SHA256SUMS)
```

Khi thử cảnh báo, dùng đích Telegram riêng đã được người nhận đồng ý. Mô phỏng chuyển động trên bàn không yêu cầu người đeo ngã thật để kiểm tra thiết bị.
