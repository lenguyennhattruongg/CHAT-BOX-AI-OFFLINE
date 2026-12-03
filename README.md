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

### Bước 3. Build bản Release

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8
```

*(Nếu build với Vulkan GPU để tăng tốc card rời: thêm `-DGGML_VULKAN=ON` khi chạy `cmake -B build`)*

## 4. Chạy và sử dụng

```powershell
.\build\bin\Release\chatbot.exe -m "C:\models\Llama-3.2-3B-Instruct-Q4_K_M.gguf" -c 2048 -t 4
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
