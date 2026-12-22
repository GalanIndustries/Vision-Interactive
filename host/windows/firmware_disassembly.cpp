#include "firmware_disassembly.h"

#define NOMINMAX
#include <windows.h>

#include <array>
#include <cstdint>
#include <fstream>
#include <string_view>

namespace {

std::wstring environment(const wchar_t *name)
{
    const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    const DWORD length = GetEnvironmentVariableW(name, value.data(), size);
    if (!length || length >= size) return {};
    value.resize(length);
    return value;
}

std::filesystem::path find_objdump()
{
    namespace fs = std::filesystem;
    auto data = environment(L"ARDUINO_DIRECTORIES_DATA");
    if (data.empty()) {
        const auto local = environment(L"LOCALAPPDATA");
        if (!local.empty()) data = (fs::path(local) / L"Arduino15").wstring();
    }
    std::error_code error;
    fs::path selected;
    if (!data.empty()) {
        const auto root = fs::path(data) / L"packages" / L"arduino" / L"tools" / L"avr-gcc";
        const fs::directory_iterator end;
        for (fs::directory_iterator it(root, error); !error && it != end; it.increment(error)) {
            const auto path = it->path() / L"bin" / L"avr-objdump.exe";
            std::error_code probe;
            if (fs::is_regular_file(path, probe) && path > selected) selected = path;
        }
    }
    if (!selected.empty()) return selected;

    const auto search = environment(L"PATH");
    wchar_t found[32768]{};
    const DWORD length = search.empty() ? 0 : SearchPathW(search.c_str(), L"avr-objdump.exe",
                                                        nullptr, ARRAYSIZE(found), found, nullptr);
    return length && length < ARRAYSIZE(found) ? fs::path(found) : fs::path();
}

std::wstring wide_output(std::string_view output)
{
    std::wstring wide;
    wide.reserve(output.size());
    for (const char byte : output) {
        if (byte == '\n' && !wide.empty() && wide.back() != L'\r') wide += L'\r';
        wide += static_cast<unsigned char>(byte);
    }
    return wide;
}

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { reset(); }

    void reset()
    {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = nullptr;
    }
};

} // namespace

std::wstring disassemble_avr(const std::filesystem::path &path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() < 1 || file.tellg() > 4 * 1024 * 1024) {
        return L"El desensamblado requiere una imagen legible de hasta 4 MiB.";
    }
    std::array<uint8_t, 20> head{};
    file.seekg(0);
    file.read(reinterpret_cast<char *>(head.data()), head.size());
    const bool elf = head[0] == 0x7f && head[1] == 'E' && head[2] == 'L' && head[3] == 'F';
    if (elf && (file.gcount() != static_cast<std::streamsize>(head.size()) || head[4] != 1 || head[5] != 1 ||
                head[18] != 83 || head[19] != 0)) {
        return L"El archivo no declara un ELF32 little-endian para la arquitectura AVR.";
    }
    const bool hex = head[0] == ':';
    file.close();

    const auto tool = find_objdump();
    if (tool.empty()) return L"Instala el core arduino:avr o añade avr-objdump.exe al PATH.";
    const auto flags = elf ? L" -d " : hex ? L" -D -b ihex -m avr5 " : L" -D -b binary -m avr5 ";
    std::wstring command = L"\"" + tool.wstring() + L"\"" + flags + L" -- \"" + path.wstring() + L"\"";

    SECURITY_ATTRIBUTES sharing = {sizeof sharing, nullptr, TRUE};
    Handle input, output;
    if (!CreatePipe(&input.value, &output.value, &sharing, 0) ||
        !SetHandleInformation(input.value, HANDLE_FLAG_INHERIT, 0)) {
        return L"No se pudo abrir el canal de salida del desensamblador.";
    }

    Handle null_input;
    null_input.value = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ, &sharing, OPEN_EXISTING, 0, nullptr);
    if (null_input.value == INVALID_HANDLE_VALUE) return L"No se pudo preparar la entrada del desensamblador.";
    STARTUPINFOW start{};
    start.cb = sizeof start;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = null_input.value;
    start.hStdOutput = start.hStdError = output.value;
    PROCESS_INFORMATION ids{};
    if (!CreateProcessW(tool.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &start, &ids)) {
        return L"No se pudo abrir avr-objdump.";
    }
    Handle process{ids.hProcess}, thread{ids.hThread};
    output.reset();

    constexpr size_t limit = 32u * 1024u;
    std::string capture;
    char buffer[4096];
    DWORD read = 0;
    while (capture.size() < limit && ReadFile(input.value, buffer, sizeof buffer, &read, nullptr) && read) {
        capture.append(buffer, read);
    }
    input.reset();

    std::wstring report = elf ? L"AVR según el encabezado ELF.\r\n\r\n" :
        L"Interpretación solicitada: AVR5 (ATmega328P). En HEX y binarios crudos, las regiones de datos pueden aparecer como instrucciones.\r\n\r\n";
    if (capture.size() >= limit) {
        capture.resize(limit);
        return report + wide_output(capture) + L"\r\n[Vista limitada a los primeros 32 KiB de salida.]";
    }
    DWORD status = 0;
    if (WaitForSingleObject(process.value, 500) == WAIT_OBJECT_0 &&
        GetExitCodeProcess(process.value, &status) && status != 0) {
        report += L"avr-objdump no pudo interpretar este archivo.\r\n\r\n";
    }
    if (capture.empty()) report += L"No se recibieron instrucciones.";
    return report + wide_output(capture);
}
