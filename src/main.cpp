// main.cpp - chương trình chat trên console
// Điều phối nhập/xuất và kết nối Engine với 4 module:
//   - context_manager : tự động cắt tin nhắn cũ khi sắp đầy ngữ cảnh
//   - storage         : lưu/tải/xóa lịch sử hội thoại dạng JSON
//   - model_manager   : quét và đổi file model .gguf ngay trong lúc chạy
//   - metrics         : đo TTFT, tokens/s, RAM/VRAM và ghi log CSV
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "context_manager.h"
#include "engine.h"
#include "metrics.h"
#include "model_manager.h"
#include "storage.h"

#ifdef _WIN32
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#    include <shellapi.h>
#endif

static void setup_console() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE out  = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD  mode = 0;
    if (GetConsoleMode(out, &mode)) {
        SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
#endif
}

// Đọc tham số dòng lệnh dạng UTF-8 (tránh lỗi tiếng Việt trên Windows ANSI argv).
static std::vector<std::string> get_utf8_args(int argc, char ** argv) {
#ifdef _WIN32
    int       wargc = 0;
    wchar_t ** wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (wargv && wargc > 0) {
        std::vector<std::string> args;
        args.reserve((size_t) wargc);
        for (int i = 0; i < wargc; ++i) {
            const int need = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, nullptr, 0, nullptr, nullptr);
            std::string s((size_t) std::max(0, need - 1), '\0');
            if (need > 1) {
                WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, &s[0], need, nullptr, nullptr);
            }
            args.push_back(std::move(s));
        }
        LocalFree(wargv);
        return args;
    }
#endif
    std::vector<std::string> args;
    args.reserve((size_t) argc);
    for (int i = 0; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    return args;
}

// Đọc một dòng người dùng gõ (UTF-8). Trên Windows dùng ReadConsoleW để không hỏng dấu tiếng Việt.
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

// Kiểm tra người dùng có bấm phím Esc trong cửa sổ Console hay không (không chặn luồng, không làm mất chữ đang gõ).
static bool was_esc_pressed() {
#ifdef _WIN32
    HANDLE in   = GetStdHandle(STD_INPUT_HANDLE);
    DWORD  mode = 0;
    if (!GetConsoleMode(in, &mode)) {
        return false;  // Đang đọc từ pipe/file chứ không phải console tương tác
    }
    DWORD count = 0;
    if (!GetNumberOfConsoleInputEvents(in, &count) || count == 0) {
        return false;
    }
    std::vector<INPUT_RECORD> events(count);
    DWORD                     read = 0;
    if (!PeekConsoleInputW(in, events.data(), count, &read)) {
        return false;
    }
    for (DWORD i = 0; i < read; ++i) {
        if (events[i].EventType == KEY_EVENT &&
            events[i].Event.KeyEvent.bKeyDown &&
            events[i].Event.KeyEvent.wVirtualKeyCode == VK_ESCAPE) {
            FlushConsoleInputBuffer(in);
            return true;
        }
    }
#endif
    return false;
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

static void split_command(const std::string & input, std::string & cmd, std::string & arg) {
    const size_t sp = input.find_first_of(" \t");
    if (sp == std::string::npos) {
        cmd = input;
        arg.clear();
    } else {
        cmd = input.substr(0, sp);
        arg = trim(input.substr(sp + 1));
    }
}

static bool same_file_path(const std::string & a, const std::string & b) {
    if (a == b) {
        return true;
    }
    std::error_code ec;
    return std::filesystem::equivalent(std::filesystem::u8path(a), std::filesystem::u8path(b), ec) && !ec;
}

static void print_usage(const char * prog) {
    std::printf(
        "\nCách dùng:\n  %s -m model.gguf [-c ngữ_cảnh] [-t luồng_CPU] [-ngl lớp_GPU] "
        "[-d thư_mục_models] [--system \"lời nhắc hệ thống\"]\n\n",
        prog);
}

static void print_help() {
    std::printf(
        "\nCác lệnh hỗ trợ:\n"
        "  /moi            : Bắt đầu cuộc trò chuyện mới (xóa ngữ cảnh hiện tại)\n"
        "  /luu [tên]      : Lưu hội thoại ra JSON trong history/ (tự thêm _1, _2 nếu trùng tên)\n"
        "  /lichsu         : Xem danh sách các hội thoại đã lưu\n"
        "  /mo <số|tên>    : Mở lại một hội thoại đã lưu để chat tiếp\n"
        "  /xoa <số|tên>   : Xóa một file hội thoại đã lưu\n"
        "  /models         : Liệt kê các file .gguf trong thư mục models\n"
        "  /chon <số>      : Đổi sang model khác (nên /luu trước nếu muốn giữ đoạn chat cũ)\n"
        "  /thongke        : Bật/tắt dòng thống kê hiệu năng dưới mỗi câu trả lời\n"
        "  /giup           : Hiện bảng lệnh này\n"
        "  /thoat          : Thoát chương trình\n\n");
}

int main(int argc, char ** argv) {
    setup_console();
    const std::vector<std::string> args = get_utf8_args(argc, argv);

    EngineConfig cfg;
    std::string  models_dir_override;
    std::string  system_prompt = "Bạn là một trợ lý AI hữu ích. Hãy luôn trả lời bằng tiếng Việt, rõ ràng và ngắn gọn.";

    for (size_t i = 1; i < args.size(); ++i) {
        const bool has_value = (i + 1 < args.size());
        try {
            if (args[i] == "-m" && has_value) {
                cfg.model_path = args[++i];
            } else if (args[i] == "-c" && has_value) {
                cfg.n_ctx = std::stoi(args[++i]);
                if (cfg.n_ctx <= 0) {
                    throw std::invalid_argument("-c phải > 0");
                }
            } else if (args[i] == "-t" && has_value) {
                cfg.n_threads = std::stoi(args[++i]);
                if (cfg.n_threads < 0) {
                    throw std::invalid_argument("-t phải >= 0");
                }
            } else if (args[i] == "-ngl" && has_value) {
                cfg.n_gpu_layers = std::stoi(args[++i]);
                if (cfg.n_gpu_layers < 0) {
                    throw std::invalid_argument("-ngl phải >= 0");
                }
            } else if (args[i] == "-d" && has_value) {
                models_dir_override = args[++i];
            } else if (args[i] == "--system" && has_value) {
                system_prompt = args[++i];
            } else {
                print_usage(args[0].c_str());
                return 1;
            }
        } catch (const std::exception & e) {
            std::fprintf(stderr, "Tham số không hợp lệ: %s\n", e.what());
            print_usage(args[0].c_str());
            return 1;
        }
    }

    if (cfg.model_path.empty()) {
        print_usage(args[0].c_str());
        return 1;
    }

    llama_log_set(
        [](enum ggml_log_level level, const char * text, void * /* user_data */) {
            if (level >= GGML_LOG_LEVEL_ERROR) {
                std::fprintf(stderr, "%s", text);
            }
        },
        nullptr);
    llama_backend_init();

    Engine      engine;
    std::string error;
    std::printf("Đang nạp model, vui lòng chờ...\n");
    if (!engine.load(cfg, &error)) {
        std::fprintf(stderr, "Lỗi: %s\n", error.c_str());
        llama_backend_free();
        return 1;
    }
    if (engine.using_fallback_template()) {
        std::printf("(Cảnh báo: model không gắn chat_template, dùng mặc định chatml)\n");
    }
    std::printf("Đã nạp xong (ngữ cảnh %d token).\n", engine.n_ctx());
    std::printf("Gõ câu hỏi rồi nhấn Enter (bấm Esc để dừng giữa chừng). Lệnh: /moi, /luu, /lichsu, /models, /giup, /thoat.\n\n");

    const std::string        history_dir  = "history";
    const std::string        csv_log_path = "logs/benchmark.csv";
    const std::string        models_dir   = models_dir_override.empty() ? detect_models_dir(cfg.model_path) : models_dir_override;
    bool                     show_metrics = true;
    std::vector<ChatMessage> history;
    history.push_back({ "system", system_prompt });

    while (true) {
        std::printf("\033[32mBạn> \033[0m");
        std::fflush(stdout);

        std::string input;
        if (!read_line(input)) {
            break;
        }
        input = trim(input);
        if (input.empty()) {
            continue;
        }

        if (input[0] == '/') {
            std::string cmd;
            std::string arg;
            split_command(input, cmd, arg);

            if (cmd == "/thoat" || cmd == "/exit") {
                break;
            }
            if (cmd == "/giup" || cmd == "/help") {
                print_help();
                continue;
            }
            if (cmd == "/moi" || cmd == "/reset") {
                history.resize(1);
                history[0] = { "system", system_prompt };
                engine.reset_cache();
                std::printf("(Đã bắt đầu cuộc trò chuyện mới)\n");
                continue;
            }
            if (cmd == "/thongke") {
                show_metrics = !show_metrics;
                std::printf("(Đã %s hiển thị thống kê hiệu năng)\n", show_metrics ? "BẬT" : "TẮT");
                continue;
            }
            if (cmd == "/luu") {
                std::string saved_path;
                if (save_conversation(history_dir, arg, cfg.model_path, history, saved_path, error)) {
                    std::printf("(Đã lưu lịch sử vào: %s)\n", saved_path.c_str());
                } else {
                    std::fprintf(stderr, "Lỗi lưu lịch sử: %s\n", error.c_str());
                }
                continue;
            }
            if (cmd == "/lichsu") {
                const auto items = list_conversations(history_dir);
                if (items.empty()) {
                    std::printf("(Chưa có cuộc hội thoại nào được lưu trong %s)\n", history_dir.c_str());
                } else {
                    std::printf("\nDanh sách hội thoại đã lưu:\n");
                    for (size_t i = 0; i < items.size(); ++i) {
                        std::printf("  [%zu] %s | %s | %s (%zu tin nhắn)\n",
                                    i + 1, items[i].id.c_str(), items[i].created_at.c_str(),
                                    items[i].model_name.c_str(), items[i].message_count);
                    }
                    std::printf("Gõ '/mo <số hoặc tên>' để mở lại, '/xoa <số hoặc tên>' để xóa.\n\n");
                }
                continue;
            }
            if (cmd == "/mo") {
                if (arg.empty()) {
                    std::fprintf(stderr, "Cách dùng: /mo <số hoặc tên_file>\n");
                    continue;
                }
                std::vector<ChatMessage> loaded;
                std::string              title;
                if (load_conversation(history_dir, arg, loaded, title, error)) {
                    history = std::move(loaded);
                    engine.reset_cache();
                    std::printf("(Đã mở hội thoại '%s' với %zu tin nhắn)\n", title.c_str(), history.size());
                    for (const auto & msg : history) {
                        if (msg.role == "user") {
                            std::printf("\033[32mBạn> \033[0m%s\n", msg.content.c_str());
                        } else if (msg.role == "assistant") {
                            std::printf("\033[33mAI> \033[0m%s\n", msg.content.c_str());
                        }
                    }
                    std::printf("\n");
                } else {
                    std::fprintf(stderr, "Lỗi mở lịch sử: %s\n", error.c_str());
                }
                continue;
            }
            if (cmd == "/xoa") {
                if (arg.empty()) {
                    std::fprintf(stderr, "Cách dùng: /xoa <số hoặc tên_file>\n");
                    continue;
                }
                std::string deleted;
                if (delete_conversation(history_dir, arg, deleted, error)) {
                    std::printf("(Đã xóa hội thoại '%s')\n", deleted.c_str());
                } else {
                    std::fprintf(stderr, "Lỗi xóa lịch sử: %s\n", error.c_str());
                }
                continue;
            }
            if (cmd == "/models" || cmd == "/model") {
                const auto models = scan_models(models_dir);
                if (models.empty()) {
                    std::printf("(Không tìm thấy file .gguf nào trong '%s')\n", models_dir.c_str());
                } else {
                    std::printf("\nDanh sách model trong %s:\n", models_dir.c_str());
                    for (size_t i = 0; i < models.size(); ++i) {
                        const bool is_cur = same_file_path(models[i].path, cfg.model_path);
                        std::printf("  [%zu] %s (%s)%s\n",
                                    i + 1, models[i].name.c_str(),
                                    format_file_size(models[i].size_bytes).c_str(),
                                    is_cur ? "  <-- đang dùng" : "");
                    }
                    std::printf("Gõ '/chon <số>' để đổi model.\n\n");
                }
                continue;
            }
            if (cmd == "/chon") {
                if (arg.empty()) {
                    std::fprintf(stderr, "Cách dùng: /chon <số_thứ_tự> (gõ /models để xem số)\n");
                    continue;
                }
                const auto models = scan_models(models_dir);
                size_t     idx    = 0;
                try {
                    idx = std::stoul(arg);
                } catch (...) {
                    idx = 0;
                }
                if (idx < 1 || idx > models.size()) {
                    std::fprintf(stderr, "Số thứ tự model không hợp lệ (1..%zu).\n", models.size());
                    continue;
                }
                const ModelInfo & target = models[idx - 1];
                if (same_file_path(target.path, cfg.model_path)) {
                    std::printf("(Đang dùng sẵn model '%s')\n", target.name.c_str());
                    continue;
                }
                const bool had_active_chat = (history.size() > 1);
                const std::string old_path = cfg.model_path;
                cfg.model_path             = target.path;
                std::printf("Đang chuyển sang model '%s'...\n", target.name.c_str());
                if (!engine.load(cfg, &error)) {
                    std::fprintf(stderr, "Lỗi nạp model mới: %s\n", error.c_str());
                    cfg.model_path = old_path;
                    std::string restore_err;
                    if (!engine.load(cfg, &restore_err)) {
                        std::fprintf(stderr, "Lỗi khôi phục model cũ: %s\n", restore_err.c_str());
                        break;
                    }
                    std::printf("(Đã khôi phục lại model cũ)\n");
                    continue;
                }
                history.resize(1);
                history[0] = { "system", system_prompt };
                if (engine.using_fallback_template()) {
                    std::printf("(Cảnh báo: model mới không có chat_template, dùng mặc định chatml)\n");
                }
                std::printf("Đã chuyển sang '%s' (ngữ cảnh %d token, bắt đầu phiên mới%s).\n",
                            target.name.c_str(), engine.n_ctx(),
                            had_active_chat ? "; dùng /luu trước lần sau nếu cần giữ hội thoại cũ" : "");
                continue;
            }

            std::printf("(Lệnh không hợp lệ: %s. Gõ /giup để xem danh sách lệnh)\n", cmd.c_str());
            continue;
        }

        // ---------- Một lượt chat ----------
        history.push_back({ "user", input });

        const TrimResult trim_res = ensure_context_budget(engine, history);
        if (!trim_res.error && trim_res.removed_messages > 0) {
            std::printf("\033[90m(Ngữ cảnh gần đầy -> đã tự cắt %d tin nhắn cũ, giữ system prompt; hiện dùng %d/%d token)\033[0m\n",
                        trim_res.removed_messages, trim_res.prompt_tokens, trim_res.n_ctx);
        }

        std::printf("\033[33mAI> ");
        std::fflush(stdout);
        const ChatResult r = engine.chat(
            history,
            [](const std::string & piece) {
                std::fwrite(piece.data(), 1, piece.size(), stdout);
                std::fflush(stdout);
            },
            was_esc_pressed);
        std::printf("\033[0m\n");

        if (!r.ok) {
            std::fprintf(stderr, "Lỗi: %s\n", r.error.c_str());
            history.pop_back();
            if (r.hit_context_limit) {
                std::fprintf(stderr, "Gõ /moi để bắt đầu cuộc trò chuyện mới.\n");
            }
            continue;
        }

        if (r.stopped_by_user) {
            std::printf("\033[90m(Đã dừng câu trả lời bằng phím Esc)\033[0m\n");
        }
        if (r.text.empty() && r.stopped_by_user) {
            history.pop_back();
            continue;
        }

        history.push_back({ "assistant", r.text });

        const TurnMetrics m = compute_turn_metrics(r, engine.n_ctx_used(), engine.n_ctx());
        if (show_metrics) {
            print_turn_metrics(m);
        }
        append_benchmark_csv(csv_log_path, cfg, m);

        if (r.hit_context_limit) {
            std::fprintf(stderr, "(Hết ngữ cảnh nên câu trả lời bị cắt. Lượt sau hệ thống sẽ tự cắt bớt tin cũ hoặc bạn gõ /moi.)\n");
        }
    }

    engine.unload();
    llama_backend_free();
    return 0;
}
