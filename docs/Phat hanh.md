# Phát mã và phát hành VẦN

Dành cho người giữ VẦN. Mọi việc hằng ngày nằm trong một cửa sổ: mở **Phát mã VẦN**, hoặc chạy `python codes.py`.

## Đưa VẦN cho một người

![Màn hình nhập mã, mỗi ký tự dựng lên một cột sóng](../screen-ma.png)

1. Gõ tên người nhận, bấm **Lấy mã**. Tin nhắn có mã và link tải đã được chép sẵn.
2. Dán vào khung chat. Họ tải về, mở Van.exe, chép tin nhắn đó rồi quay lại VẦN là mã tự vào.

- **Mã dùng mãi** và **mã dùng thử 30 ngày** đều có sẵn. Hết hạn dùng thử thì bài vẫn còn nguyên, họ vẫn lấy được lời ra tệp, và nhập mã khác là viết tiếp.
- Cửa sổ nhớ mã nào đã đưa cho ai, ngày nào. Bấm chuột phải để sửa tên, thu hồi mã chưa gửi, hoặc khóa mã. Mã bị khóa thôi dùng được từ bản VẦN phát hành sau, và ai đang dùng cũng tự lên bản đó.
- Sắp hết mã thì `python codes.py new 1000`, hoặc `python codes.py new 200 30` cho mã dùng thử 30 ngày, rồi ra bản mới.

Mã giúp biết đã đưa cho ai và mở app cho gọn. Nó không chặn được người cố tình chia mã, hay người biết lập trình tự dựng một bản không hỏi mã từ mã nguồn công khai này.

## Ra bản mới

1. Viết phần thay đổi vào `CHANGELOG.md`, và phần người dùng cần biết vào `news()` trong `van/about.blood`.
2. Chạy `python -X utf8 release.py 0.9.1`. Nó sửa số bản ở mọi chỗ, dựng, thử hết, ký, soát xem có lọt mã hay khóa nào ra ngoài không, quét bằng Windows Defender rồi đóng gói vào `release`. Tới đây chưa ai nhận được gì.
   Đẩy mã nguồn lên GitHub trước khi sang bước 3, để bản phát hành đi kèm đúng mã nguồn của nó.
3. Mở **Phát mã VẦN**, bấm **Phát hành 0.9.1**. Cửa sổ đưa bản mới lên GitHub rồi tải thử lại như một người dùng.

Ai đang dùng VẦN từ bản 0.9 thì tự lên bản này: app hỏi vài giây sau khi mở, rồi mỗi sáu tiếng. Link tải `…/releases/latest/download/VAN.zip` luôn dẫn tới bản mới nhất.

Không rút lại được một bản đã phát hành, vì có người đã nhận rồi. Bản đó có lỗi thì ra bản cao hơn.

Đừng tự tạo bản phát hành trên trang GitHub. Thiếu chữ ký và tệp `latest.txt` thì không VẦN nào lên bản mới được, cho tới khi có một bản làm đúng cách.

## Giữ kỹ thư mục `codes`

Thư mục này chỉ nằm trên máy của người giữ VẦN, git không bao giờ đụng tới. Chép cả thư mục ra một chỗ khác, ví dụ USB, mỗi khi tạo thêm mã.

| Tệp | Là gì | Mất thì sao |
|---|---|---|
| `codes.csv` | mọi mã, và mã nào đã đưa cho ai | mã đã phát vẫn dùng được, nhưng không phát thêm hay khóa mã được nữa |
| `khoa-ky.txt` | khóa ký bản mới | không ai tự lên bản mới được nữa, phải tải lại bằng tay |

Ai có `codes.csv` là phát được mã. Ai có `khoa-ky.txt` là làm được bản mới giả.

## Đừng đổi kho mã này

Mọi VẦN đã phát đều hỏi bản mới ở `github.com/thekivashyn/van-blood`. Xóa kho hoặc chuyển sang riêng tư thì chúng không thấy bản mới nữa. Đổi tên kho hay tên tài khoản thì GitHub có dẫn sang chỗ mới, nhưng chỉ khi không ai dùng lại tên cũ, nên tốt nhất là đừng đổi.
