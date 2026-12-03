// main.cpp - chương trình chat trên console
// Chỉ làm việc nhập/xuất. Mọi thứ liên quan tới model nằm trong engine.cpp.
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#include "engine.h"
#ifdef _WIN32
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif
// ---------- Console Windows: hiển thị và nhập tiếng Việt (UTF-8) ----------
static void setup_console() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE out  = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD  mode = 0;
    if (GetConsoleMode(out, &mode)) {
        SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);  // để hiện màu chữ
    }
#endif
}
// Đọc một dòng người dùng gõ, kết quả là UTF-8. Trả về false khi hết dữ liệu nhập.
// Trên Windows đọc bằng ReadConsoleW rồi đổi sang UTF-8, vì std::getline có thể làm hỏng chữ có dấu.
static bool read_line(std::string & line) {
#ifdef _WIN32
    HANDLE in   = GetStdHandle(STD_INPUT_HANDLE);
    DWORD  mode = 0;
    if (GetConsoleMode(in, &mode)) {
        std::wstring wline;
        wchar_t      buf[512];
        DWORD        n = 0;
        while (true) {
            if (!ReadConsoleW(in, buf, 512, &n, nullptr) || n == 0) {
                return false;
            }
            wline.append(buf, n);
            if (wline.back() == L'\n') {
                break;
            }
        }
        while (!wline.empty() && (wline.back() == L'\n' || wline.back() == L'\r')) {
            wline.pop_back();
        }
        line.clear();
        if (!wline.empty()) {
            const int len = WideCharToMultiByte(CP_UTF8, 0, wline.data(), (int) wline.size(), nullptr, 0, nullptr, nullptr);
            line.assign((size_t) len, '\0');
            WideCharToMultiByte(CP_UTF8, 0, wline.data(), (int) wline.size(), &line[0], len, nullptr, nullptr);
        }
        return true;
    }
#endif
    return static_cast<bool>(std::getline(std::cin, line));
}
static std::string trim(const std::string & s) {
    const char * ws    = " \t\r\n";
    const size_t begin = s.find_first_not_of(ws);
    if (begin == std::string::npos) {
        return "";
    }
    const size_t end = s.find_last_not_of(ws);
    return s.substr(begin, end - begin + 1);
}
static void print_usage(const char * prog) {
    printf("\nCách dùng:\n  %s -m model.gguf [-c độ_dài_ngữ_cảnh] [-t số_luồng_CPU] [-ngl số_lớp_GPU] [--system \"lời nhắc hệ thống\"]\n\n", prog);
}
int main(int argc, char ** argv) {
    setup_console();
    EngineConfig cfg;
    std::string  system_prompt = "Bạn là một trợ lý AI hữu ích. Hãy luôn trả lời bằng tiếng Việt, rõ ràng và ngắn gọn.";
    // ---------- Đọc tham số dòng lệnh ----------
    for (int i = 1; i < argc; i++) {
        const bool has_value = (i + 1 < argc);
        try {
            if (strcmp(argv[i], "-m") == 0 && has_value) {
                cfg.model_path = argv[++i];
            } else if (strcmp(argv[i], "-c") == 0 && has_value) {
                cfg.n_ctx = std::stoi(argv[++i]);
            } else if (strcmp(argv[i], "-t") == 0 && has_value) {
                cfg.n_threads = std::stoi(argv[++i]);
            } else if (strcmp(argv[i], "-ngl") == 0 && has_value) {
                cfg.n_gpu_layers = std::stoi(argv[++i]);
            } else if (strcmp(argv[i], "--system") == 0 && has_value) {
                system_prompt = argv[++i];
            } else {
                print_usage(argv[0]);
                return 1;
            }
        } catch (const std::exception & e) {
            fprintf(stderr, "Tham số không hợp lệ: %s\n", e.what());
            print_usage(argv[0]);
            return 1;
        }
    }
    if (cfg.model_path.empty()) {
        print_usage(argv[0]);
        return 1;
    }
    // Chỉ in lỗi của llama.cpp, bỏ các dòng log dài dòng
    llama_log_set(
        [](enum ggml_log_level level, const char * text, void * /* user_data */) {
            if (level >= GGML_LOG_LEVEL_ERROR) {
                fprintf(stderr, "%s", text);
            }
        },
        nullptr);
    llama_backend_init();
    // ---------- Nạp model ----------
    Engine      engine;
    std::string error;
    printf("Đang nạp model, vui lòng chờ...\n");
    if (!engine.load(cfg, &error)) {
        fprintf(stderr, "Lỗi: %s\n", error.c_str());
        llama_backend_free();
        return 1;
    }
    printf("Đã nạp xong (ngữ cảnh %d token).\n", engine.n_ctx());
    printf("Gõ câu hỏi rồi nhấn Enter. Lệnh: /moi = cuộc trò chuyện mới, /thoat = thoát.\n\n");
    // ---------- Vòng chat ----------
    std::vector<ChatMessage> history;
    history.push_back({ "system", system_prompt });
    while (true) {
        printf("\033[32mBạn> \033[0m");
        fflush(stdout);
        std::string input;
        if (!read_line(input)) {
            break;
        }
        input = trim(input);
        if (input.empty()) {
            continue;
        }
        if (input == "/thoat" || input == "/exit") {
            break;
        }
        if (input == "/moi" || input == "/reset") {
            history.resize(1);  // chỉ giữ lại lời nhắc hệ thống
            engine.reset_cache();
            printf("(Đã bắt đầu cuộc trò chuyện mới)\n");
            continue;
        }
        history.push_back({ "user", input });
        printf("\033[33mAI> ");
        fflush(stdout);
        const ChatResult r = engine.chat(history, [](const std::string & piece) {
            fwrite(piece.data(), 1, piece.size(), stdout);  // streaming: in ngay từng mảnh
            fflush(stdout);
        });
        printf("\033[0m\n");
        if (!r.ok) {
            fprintf(stderr, "Lỗi: %s\n", r.error.c_str());
            history.pop_back();  // bỏ câu hỏi vừa rồi để không làm hỏng hội thoại
            if (r.hit_context_limit) {
                fprintf(stderr, "Gõ /moi để bắt đầu cuộc trò chuyện mới.\n");
            }
            continue;
        }
        history.push_back({ "assistant", r.text });
        if (r.hit_context_limit) {
            fprintf(stderr, "(Hết ngữ cảnh nên câu trả lời bị cắt. Gõ /moi để bắt đầu lại.)\n");
        }
    }
    engine.unload();
    llama_backend_free();
    return 0;
}
