# VẦN qua từng bản

`release.py` đọc tệp này: mỗi bản cần một mục, bản mới nhất nằm trên cùng.

## 0.9.0, 25/12/2026

- Tự lên bản mới. VẦN hỏi trang phát hành vài giây sau khi mở, rồi mỗi sáu tiếng. Có bản mới thì tải ngầm, xét chữ ký, cho chạy thử một lần không hiện lên, rồi mới thay vào chỗ. Lần mở sau là bản mới, kể cả khi hôm đó chỉ tắt máy chứ không đóng app.
- Muốn lên ngay thì bấm nút vàng góc trên. App lưu bài, đóng lại và mở bản mới, chữ đang gõ còn nguyên.
- Bản tải về bị sửa, tải dở, cũ hơn, không đúng chữ ký hoặc không mở được bài của bạn thì không bao giờ được thay vào.
- Không có mạng thì app im lặng và chạy như thường. Thư mục chứa app không cho ghi thì có nút mở trang tải.
- Menu **Về VẦN**: tìm bản mới, bật tắt **Tự lên bản mới**.
- Màn hình nhập mã cũng lên bản mới được, nên mã vừa tạo thêm mở được cả máy đang có bản cũ.
- Cửa sổ **Phát mã VẦN** có nút **Phát hành** và link tải, tin nhắn mã kèm luôn link. `release.py` ký bản mới, `updates.py` đưa lên GitHub.
- Mã nguồn công khai ở github.com/thekivashyn/van-blood.

## 0.8.0, 25/12/2026

Bản đầu tiên để đưa cho người khác.

- Mở bằng mã. Gõ, dán, hoặc chỉ cần chép tin nhắn có mã rồi quay lại app. Gõ nhầm thì app báo ngay chỗ nhầm là do gõ, mã sai, mã bị khóa hay hết hạn. Có mã dùng mãi và mã dùng thử. Hết hạn vẫn lấy được lời ra tệp.
- `codes.py`: cửa sổ phát mã, sẵn 2.000 mã dùng mãi và 200 mã dùng thử 30 ngày.
- Đặt VẦN ra màn hình bằng một cái bấm: tự chép vào máy, có biểu tượng, gỡ được trong Cài đặt của Windows. Mở bản mới thì bản trong máy cũng lên theo.
- Bản mới mở ra thì bản cũ đang mở tự lưu rồi nhường chỗ. Vừa tắt mà mở lại ngay thì app chờ bản cũ lưu xong, không còn lúc bấm mà không lên.
- Một tệp exe duy nhất, không cần cài thêm thư viện của Microsoft. Có biểu tượng và số bản.
- App bị tắt ngang thì ghi lại chỗ hỏng vào `loi.txt`, lần sau mở có nút xem.
- Kho vần dựng lại, không còn dữ liệu GPL: 7.100 tiếng, 62.000 cụm, thêm thành ngữ và câu cửa miệng.
- Bài lưu bằng bản mới hơn thì bản cũ không đụng vào.
- Lưu bài, chép beat và ghi bản thu chạy ngầm. Ổ đĩa hay phần mềm diệt virus có chậm thì app cũng không đứng hình.
- Dòng nhắc có nút Hoàn tác hiện đủ lâu cả khi máy đang chậm.
- Sửa lỗi: bản sao theo ngày trong tuần luôn ghi đè lên một tệp, vì app tính ngày từ lúc bật máy.
- `release.py`: ra bản mới bằng một lệnh.

## 0.7.0, 25/12/2026

- Tô màu vần, đếm tiếng, chia đoạn ngay trong lời, tập diễn, khớp lời theo beat, thu giọng, tự nghe BPM, lặp theo ô nhịp, bản cũ, nháp, xuất `.lrc` và `.srt`.
- **Tab** phát và dừng beat, kể cả khi đang gõ. Ctrl + Enter và Ctrl + phím cách vẫn như trước.
- Gỡ beat, xóa giờ, xóa bản thu hay xóa bài không hỏi lại mà cho hoàn tác.
- Mốc trên beat thành tên đoạn trong lời. Bài của bản 0.6 được chuyển tự động, mốc nào không xếp được thì nằm ở Nháp.

## 0.6.0, 24/12/2026

- Bản cũ, còn giữ trong `.tools`.
