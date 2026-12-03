# Chatbot AI Offline (Đề 46 - C++, llama.cpp, GGUF)

Lõi chatbot AI chạy offline trên Windows bằng C++17 và `llama.cpp`, hỗ trợ tiếng Việt có dấu (UTF-8), in chữ theo từng mảnh (streaming) và ghi nhớ hội thoại qua KV cache.

## 1. Cấu trúc mã nguồn

```text
.
├── CMakeLists.txt      # Cấu hình build CMake
├── .gitignore          # Loại trừ build/, third_party/llama.cpp/, *.gguf
├── README.md
└── src/
    ├── engine.h        # Khai báo lớp Engine, ChatMessage, EngineConfig, ChatResult
    ├── engine.cpp      # Cài đặt lõi Engine bọc llama.cpp (KV cache, UTF-8 streaming)
    └── main.cpp        # Giao diện console, xử lý tham số và lệnh /moi, /thoat
```

## 2. Yêu cầu chuẩn bị

- Windows 10/11 (64-bit)
- Git
- CMake 3.15 trở lên
- Visual Studio 2022 (workload **Desktop development with C++**)
- RAM tối thiểu 8 GB, ổ đĩa trống ~10 GB

> Khuyến nghị clone repo vào đường dẫn ngắn, không dấu, không khoảng trắng (ví dụ `C:\dev\chatbot`).

## 3. Hướng dẫn dựng lại và build cho thành viên nhóm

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

Tải file `Llama-3.2-3B-Instruct-Q4_K_M.gguf` (~1.87 GB) đặt vào `C:\models\`:
- Link: https://huggingface.co/bartowski/Llama-3.2-3B-Instruct-GGUF/blob/main/Llama-3.2-3B-Instruct-Q4_K_M.gguf

### Bước 3. Build bản Release

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8
```

File chạy sau khi build nằm tại: `build\bin\Release\chatbot.exe` (cùng các file `.dll`).

### Bước 4. Chạy thử

```powershell
.\build\bin\Release\chatbot.exe -m "C:\models\Llama-3.2-3B-Instruct-Q4_K_M.gguf" -c 2048 -t 4
```

Lệnh trong lúc chat:
- `/moi` (hoặc `/reset`): bắt đầu cuộc trò chuyện mới, xóa bộ nhớ đệm ngữ cảnh.
- `/thoat` (hoặc `/exit`): thoát chương trình.

## 4. Quy ước làm việc nhóm trên lõi `Engine`

Các tính năng mở rộng (lưu lịch sử JSON, chọn model, cắt bớt context, đo tokens/s và latency) giao tiếp qua `std::vector<ChatMessage>` và các phương thức công khai trong `src/engine.h`:
- `load()`, `unload()`, `is_loaded()`
- `chat(messages, on_piece)` -> trả về `ChatResult`
- `reset_cache()`, `count_tokens()`, `n_ctx()`, `n_ctx_used()`

Giữ nguyên chữ ký các hàm công khai trong `src/engine.h` và khi thêm file `.cpp` mới nhớ bổ sung vào `add_executable(chatbot ...)` trong `CMakeLists.txt`.
