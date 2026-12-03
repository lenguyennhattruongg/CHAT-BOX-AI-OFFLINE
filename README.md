# Chatbot AI Offline (Đề 46 - C++, llama.cpp, GGUF)

Ứng dụng Chatbot AI chạy hoàn toàn offline trên Windows bằng C++17 và `llama.cpp`, hỗ trợ tiếng Việt có dấu (UTF-8), streaming, tái sử dụng KV cache và đầy đủ 4 module mở rộng của Đề 46.

## 1. Cấu trúc mã nguồn

```text
.
├── CMakeLists.txt           # Cấu hình build CMake (C++17, psapi, shell32, /utf-8)
├── .gitignore               # Loại trừ build/, third_party/llama.cpp/, *.gguf, history/, logs/
├── README.md
└── src/
    ├── engine.h / .cpp      # Lõi Engine bọc llama.cpp (KV cache, UTF-8 streaming, đo TTFT/prefill/decode)
    ├── context_manager.h/.cpp # Sliding Window tự cắt cặp tin nhắn cũ khi vượt 85% n_ctx, giữ system prompt
    ├── storage.h / .cpp     # Lưu/đọc/liệt kê/xóa lịch sử hội thoại dạng JSON trong history/
    ├── model_manager.h/.cpp # Quét file .gguf và đổi model động ngay khi đang chạy
    ├── metrics.h / .cpp     # Đo TTFT, prefill/decode tok/s, RAM (PSAPI), VRAM (NVML động), xuất logs/benchmark.csv
    └── main.cpp             # Giao diện console tiếng Việt và điều phối các lệnh
```

## 2. Yêu cầu chuẩn bị

- Windows 10/11 (64-bit)
- Git, CMake 3.15 trở lên
- Visual Studio 2022 (workload **Desktop development with C++**) hoặc bộ biên dịch C++17 tương thích

## 3. Hướng dẫn dựng lại và build

### Bước 1. Clone repo và tải `llama.cpp` đúng phiên bản đã kiểm tra

```powershell
git clone https://github.com/lenguyennhattruongg/CHAT-BOX-AI-OFFLINE.git C:\dev\chatbot
cd C:\dev\chatbot
git clone https://github.com/ggml-org/llama.cpp third_party/llama.cpp
cd third_party\llama.cpp
git checkout 848bbda90
cd ..\..
```

### Bước 2. Tải model GGUF

Tải file `Llama-3.2-3B-Instruct-Q4_K_M.gguf` đặt vào `C:\models\`:
- https://huggingface.co/bartowski/Llama-3.2-3B-Instruct-GGUF/blob/main/Llama-3.2-3B-Instruct-Q4_K_M.gguf

*(Tùy chọn để test đổi model `/chon` và so sánh chất lượng tiếng Việt, tải thêm `Qwen2.5-3B-Instruct-Q4_K_M.gguf` vào `C:\models\`: https://huggingface.co/bartowski/Qwen2.5-3B-Instruct-GGUF/blob/main/Qwen2.5-3B-Instruct-Q4_K_M.gguf)*

### Bước 3. Build bản Release

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8
```

*(Nếu build với Vulkan GPU để tăng tốc card rời: thêm `-DGGML_VULKAN=ON` khi chạy `cmake -B build`)*

## 4. Chạy và sử dụng

Chạy bằng CPU:

```powershell
.\build\bin\Release\chatbot.exe -m "C:\models\Llama-3.2-3B-Instruct-Q4_K_M.gguf" -c 2048 -t 4
```

Nếu đã build kèm GPU Vulkan (ví dụ laptop có cả iGPU + card rời NVIDIA RTX 4050 ở device 1):

```powershell
$env:GGML_VK_VISIBLE_DEVICES = "1"
.\build\bin\Release\chatbot.exe -m "C:\models\Llama-3.2-3B-Instruct-Q4_K_M.gguf" -c 2048 -t 4 -ngl 99
```

### Danh sách lệnh trong lúc chat
- `/moi` : Bắt đầu cuộc trò chuyện mới (xóa ngữ cảnh hiện tại)
- `/luu [tên]` : Lưu hội thoại thành file JSON vào thư mục `history/`
- `/lichsu` : Xem danh sách hội thoại đã lưu
- `/mo <số|tên>` : Nạp lại một hội thoại cũ, hiển thị lại nội dung và chat tiếp
- `/xoa <số|tên>` : Xóa file lịch sử đã lưu
- `/models` : Quét và liệt kê các file `.gguf` trong thư mục models
- `/chon <số>` : Đổi sang model khác ngay trong lúc chạy
- `/thongke` : Bật/tắt dòng thống kê hiệu năng (`TTFT`, `Tổng thời gian`, `Prefill/Decode tok/s`, `Ngữ cảnh`, `RAM`, `VRAM`)
- `/giup` : Hiện bảng hướng dẫn lệnh
- `/thoat` : Thoát chương trình
- Phím `Esc` (khi AI đang trả lời): Dừng sinh câu trả lời giữa chừng mà không thoát app

Mỗi lượt chat tự động ghi thêm 1 dòng số liệu vào `logs/benchmark.csv` để tiện tổng hợp so sánh đưa vào báo cáo.

## 5. Lưu ý kỹ thuật về RAM và VRAM khi báo cáo

- **RAM (`GetProcessMemoryInfo`):** đo đúng `WorkingSetSize` của riêng tiến trình `chatbot.exe`.
- **VRAM (`nvmlDeviceGetMemoryInfo` qua `nvml.dll`):** đọc tổng VRAM đang sử dụng trên GPU NVIDIA 0 của toàn máy (bao gồm cả Windows Desktop, trình duyệt và ứng dụng khác). Vì vậy khi chạy CPU (`-ngl 0`), chỉ số VRAM vẫn hiển thị mức đang dùng của toàn hệ thống (khi đánh giá mức chiếm VRAM riêng của model nên lấy hiệu số VRAM trước/sau khi nạp model). Trên máy chỉ dùng GPU AMD/Intel, mục VRAM tự ẩn an toàn.

## 6. Hướng dẫn kiểm thử (Test) đầy đủ từng chức năng

Mở PowerShell tại `C:\dev\chatbot` và chạy lần lượt các bài test sau:

### Test 1: Chat tiếng Việt, nhớ ngữ cảnh, thống kê hiệu năng & dừng bằng `Esc`
1. Chạy app:
   ```powershell
   .\build\bin\Release\chatbot.exe -m "C:\models\Llama-3.2-3B-Instruct-Q4_K_M.gguf" -c 2048 -t 4 -ngl 99
   ```
2. Gõ `Xin chào, giải thích ngắn gọn AI là gì.` -> chữ hiện dần (streaming), đúng dấu tiếng Việt và có dòng `[Hiệu năng] TTFT: ... | Tổng: ... | Prefill: ... | Decode: ... | Ngữ cảnh: ... | RAM: ... | VRAM: ...`.
3. Gõ `Tóm tắt lại câu trả lời trước của bạn.` -> AI nhắc lại đúng nội dung lượt trước (và `TTFT` giảm nhờ tái sử dụng KV cache).
4. Gõ `Hãy kể một câu chuyện dài chi tiết về lịch sử máy tính.` -> khi chữ đang chạy, bấm phím **`Esc`** -> in `(Đã dừng câu trả lời bằng phím Esc)` và quay về dấu nhắc `Bạn>` mà không thoát app.

### Test 2: Lưu, mở lại và xóa lịch sử JSON
1. Sau khi đã có ít nhất 1 lượt hỏi/đáp, gõ `/luu bài tập` -> báo `(Đã lưu lịch sử vào: history\bài_tập.json)`. Gõ lại `/luu bài tập` lần nữa -> tự tạo `history\bài_tập_1.json` (không ghi đè).
2. Gõ `/lichsu` -> hiển thị danh sách đã lưu kèm ngày giờ, model, số tin nhắn.
3. Gõ `/moi` -> AI xóa ngữ cảnh hiện tại; sau đó gõ `/mo 1` -> in lại toàn bộ đoạn chat cũ lên màn hình và tiếp tục hỏi nối được.
4. Gõ `/xoa bài_tập` và `/xoa bài_tập_1` -> xóa sạch file test.

### Test 3: Quét & đổi model động
1. Gõ `/models` -> liệt kê các file `.gguf` trong `C:\models\`, đánh dấu `<-- đang dùng`.
2. Gõ `/chon 2` -> chuyển sang `Qwen2.5-3B-Instruct-Q4_K_M.gguf`, hỏi 1 câu tiếng Việt để kiểm tra hoạt động, rồi `/chon 1` quay lại hoặc `/thoat` để thoát sạch.

### Test 4: Tự động cắt ngữ cảnh (Sliding Window)
Chạy với ngữ cảnh nhỏ `-c 256` rồi hỏi 3–4 câu liên tiếp:
```powershell
.\build\bin\Release\chatbot.exe -m "C:\models\Llama-3.2-3B-Instruct-Q4_K_M.gguf" -c 256 -t 4 -ngl 99
```
Khi vượt 85% ngữ cảnh, app tự cắt cặp tin nhắn cũ nhất (giữ nguyên `system prompt`) và in `(Ngữ cảnh gần đầy -> đã tự cắt ... tin nhắn cũ, giữ system prompt; hiện dùng .../256 token)`.

### Test 5: Xử lý lỗi đầu vào sai
```powershell
.\build\bin\Release\chatbot.exe -m "C:\models\khong_ton_tai.gguf"
.\build\bin\Release\chatbot.exe -m "C:\models\Llama-3.2-3B-Instruct-Q4_K_M.gguf" -c 0
```
Cả hai lệnh đều báo lỗi tiếng Việt rõ ràng và thoát ngay (`exit code 1`), không treo chương trình.


