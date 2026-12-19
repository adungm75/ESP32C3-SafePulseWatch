# SafePulse C3 • KT VXL

Bản phát triển trên bàn, chưa dùng trên người. Xem PLAN.md, BUILD_STATUS.md, protocol/v1.md và hardware/bench.csv trước khi tích hợp. Chưa được kiểm định y tế hoặc cấp cứu. Không thử bằng cách cho người ngã. Không gửi thử tới người nhận thật.

## Kiểm tra trên máy
Từ thư mục gốc, cần GCC, JDK 21, Kotlin 2.1 và OpenSCAD 2021.01 cùng Python có CadQuery 2.7 cho phần CAD.

```sh
bash tests/run.sh
kotlinc mobile_app/android/app/src/main/kotlin/vn/ktvxl/safepulse/Wire.kt mobile_app/test/WireTest.kt -include-runtime -d /tmp/wire.jar
java -jar /tmp/wire.jar
bash mechanical/check.sh
(cd releases && sha256sum -c SHA256SUMS)
```

## Firmware
Dùng ESP-IDF v5.4.2 cài cho esp32c3, terminal của ESP-IDF Extension hoặc kích hoạt export.sh. Trong firmware chạy lần lượt `idf.py set-target esp32c3`, `idf.py build`, `idf.py size`. Xem partitions.csv và releases/flash_args. Ba binary là bộ đồng phiên bản cho giả định flash 4 MiB. App riêng không chứa bootloader. Không nạp khi chưa xác nhận kit và vùng dữ liệu NVS.

## Android
Dự kiến Flutter 3.29.3, Android API 31 trở lên, compile SDK 35, JDK 21. Sau khi cài SDK và hoàn thành cấp phép trong môi trường của chủ dự án, đặt đường dẫn flutter.sdk và sdk.dir trong mobile_app/android/local.properties. Trong mobile_app chạy `flutter pub get`, `flutter analyze`, sau đó `flutter build apk --release`. Cần cấu hình khóa ký riêng để cài bản phát hành. Test JVM chạy độc lập như trên. Chưa có test widget.

## Kịch bản kiểm chứng dự kiến
1. Dùng USB kit, chỉ với module đã kiểm tra. Nhấn ngắn Function để đổi trang, giữ 3 giây để mở ghép nối 60 giây. Cho phép BLE và thông báo, quét rồi chọn đúng thiết bị, đối chiếu passkey OLED. Tên quảng bá không xác thực danh tính.
2. Cấu hình Wi-Fi và Bot thử nghiệm trong cửa sổ vật lý, lưu cấu hình Bot riêng trên Android. Sau reset cần gửi lại bí mật tới C3. Đồng bộ giờ. Chỉ số trống hoặc -1 là chưa có dữ liệu. Không nối pin chưa duyệt.
3. Chỉ trên bàn với đích thử có sự đồng ý. SOS chủ động giữ 3 giây, gửi ngay. Đếm ngược 10 giây chỉ áp dụng cho ngã, nhấn Function để hủy. Theo dõi SQLite, ACK và trạng thái Telegram riêng. Thành công API không chứng minh đã đọc. Mất phản hồi có thể gửi trùng. Không trông cậy vào Gateway sau force stop.
4. Kiểm thử từng dòng bench.csv, ghi log trước khi hiệu chỉnh. Kích thước STEP và STL là ví dụ để thảo luận bố trí, không dùng đặt hàng.
