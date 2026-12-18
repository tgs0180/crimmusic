// The PC version (see Host.hpp).
#include "Host.hpp"
#include <SDL3/SDL.h>
#include <cstdlib>
#include <fstream>
#include <mutex>

namespace {
    std::mutex pickMutex;
    host::Pick pickedKind = host::Pick::None;
    std::filesystem::path pickedFile;

    void onPicked(void* userdata, const char* const* files, int) {
        if (files == nullptr || files[0] == nullptr) return;
        std::lock_guard<std::mutex> lock(pickMutex);
        pickedFile = files[0];
        pickedKind = static_cast<host::Pick>(reinterpret_cast<std::intptr_t>(userdata));
    }

    // Text inside a curl config file: "..." with \ and " escaped.
    std::string quoted(const std::string& text) {
        std::string out = "\"";
        for (char c : text) {
            if (c == '\\' || c == '"') out += '\\';
            if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else out += c;
        }
        return out + "\"";
    }
}

namespace host {

int request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
            const std::string& body, std::string& answer, int timeoutSeconds) {
    // Everything goes to curl through its input instead of as arguments, because
    // other programs can read arguments, and the headers can hold a secret token.
    std::string config = "silent\nrequest = " + quoted(method) + "\nurl = " + quoted(url) + "\nmax-time = " + std::to_string(timeoutSeconds) +
                         "\nuser-agent = \"crimmusic (https://github.com/tgs0180/crimmusic)\"\nwrite-out = \"\\n%{http_code}\"\n";
    for (const std::string& header : headers) config += "header = " + quoted(header) + "\n";
    if (!body.empty()) config += "data-raw = " + quoted(body) + "\n";

    const char* args[] = { "curl", "--config", "-", nullptr };
    SDL_PropertiesID options = SDL_CreateProperties();
    SDL_SetPointerProperty(options, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args);
    SDL_SetNumberProperty(options, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(options, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_Process* process = SDL_CreateProcessWithProperties(options);
    SDL_DestroyProperties(options);
    if (process == nullptr) return 0;
    if (SDL_IOStream* input = SDL_GetProcessInput(process)) {
        std::size_t sent = 0;
        while (sent < config.size()) {
            std::size_t n = SDL_WriteIO(input, config.data() + sent, config.size() - sent);
            if (n == 0 && SDL_GetIOStatus(input) != SDL_IO_STATUS_NOT_READY) break;
            if (n == 0) SDL_Delay(1);
            sent += n;
        }
        SDL_CloseIO(input);
    }
    std::size_t size = 0;
    int exitCode = -1;
    std::string output;
    if (void* data = SDL_ReadProcess(process, &size, &exitCode)) {
        output.assign(static_cast<char*>(data), size);
        SDL_free(data);
    }
    SDL_DestroyProcess(process);
    std::size_t newline = output.rfind('\n');
    if (exitCode != 0 || newline == std::string::npos) return 0;
    answer = output.substr(0, newline);
    return std::atoi(output.c_str() + newline + 1);
}

bool moveToTrash(const std::filesystem::path& file) {
    std::string path = file.string();
    const char* args[] = { "gio", "trash", "--", path.c_str(), nullptr };
    SDL_Process* process = SDL_CreateProcess(args, false);
    if (process == nullptr) return false;
    int exitCode = -1;
    SDL_WaitProcess(process, true, &exitCode);
    SDL_DestroyProcess(process);
    return exitCode == 0;
}

static const void* pictureData(void* userdata, const char*, size_t* size) {
    auto* bytes = static_cast<std::string*>(userdata);
    *size = bytes->size();
    return bytes->data();
}

std::string shareFile(SDL_Window*, const std::filesystem::path& file) {
    bool picture = file.extension() == ".png";
    const char* known = SDL_GetUserFolder(picture ? SDL_FOLDER_PICTURES : SDL_FOLDER_DOCUMENTS);
    const char* home = std::getenv("HOME");
    std::filesystem::path folder = known != nullptr ? std::filesystem::path(known) : std::filesystem::path(home ? home : ".");
    folder /= "crimmusic";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    std::filesystem::path target = folder / file.filename();
    for (int n = 2; std::filesystem::exists(target, error); n++) {
        target = folder / (file.stem().string() + " " + std::to_string(n) + file.extension().string());
    }
    if (!std::filesystem::copy_file(file, target, error)) return "Could not save to " + folder.string();
    if (!picture) return "Saved to " + target.string();

    // Also on the clipboard, to paste straight into a chat.
    std::ifstream in(target, std::ios::binary);
    auto* bytes = new std::string(std::istreambuf_iterator<char>(in), {});
    const char* types[] = { "image/png" };
    bool copied = SDL_SetClipboardData(pictureData, [](void* data) { delete static_cast<std::string*>(data); }, bytes, types, 1);
    return (copied ? "Copied, and saved to " : "Saved to ") + folder.string();
}

void pickFile(SDL_Window* window, Pick kind) {
    static const SDL_DialogFileFilter pictures[] = { { "Pictures", "jpg;jpeg;png" } };
    static const SDL_DialogFileFilter backups[] = { { "crimmusic backup", "json" } };
    SDL_ShowOpenFileDialog(onPicked, reinterpret_cast<void*>(static_cast<std::intptr_t>(kind)), window,
                           kind == Pick::Picture ? pictures : backups, 1, nullptr, false);
}

Pick takePicked(std::filesystem::path& file) {
    std::lock_guard<std::mutex> lock(pickMutex);
    Pick kind = pickedKind;
    pickedKind = Pick::None;
    if (kind != Pick::None) file = pickedFile;
    return kind;
}

}
