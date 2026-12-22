#define NOMINMAX
#include <windows.h>

#include "upload.h"

#include <cwctype>
#include <memory>
#include <system_error>
#include <vector>

namespace {
namespace fs = std::filesystem;

struct HandleCloser {
    void operator()(void *handle) const
    {
        if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    }
};
using Handle = std::unique_ptr<void, HandleCloser>;

std::wstring quote(const std::wstring &argument)
{
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (wchar_t ch : argument) {
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        result.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        result += ch;
        slashes = 0;
    }
    result.append(slashes * 2, L'\\');
    result += L'\"';
    return result;
}

int run(const fs::path &exe, const std::vector<std::wstring> &args, const fs::path &cwd,
        const UploadLog &log)
{
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE from_raw = nullptr, to_raw = nullptr;
    if (!CreatePipe(&from_raw, &to_raw, &attributes, 0)) return -1;
    Handle from(from_raw), to(to_raw);
    if (!SetHandleInformation(from.get(), HANDLE_FLAG_INHERIT, 0)) return -1;
    Handle shell_input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ,
                                   &attributes, OPEN_EXISTING, 0, nullptr));
    if (shell_input.get() == INVALID_HANDLE_VALUE) return -1;

    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = shell_input.get();
    startup.hStdOutput = startup.hStdError = to.get();
    PROCESS_INFORMATION created{};
    std::wstring command = quote(exe.wstring());
    for (const auto &arg : args) command += L" " + quote(arg);
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                        nullptr, cwd.empty() ? nullptr : cwd.c_str(), &startup, &created)) {
        log(L"No se pudo abrir " + exe.filename().wstring() + L". Código de Windows: " +
            std::to_wstring(GetLastError()) + L".\r\n");
        return -1;
    }
    Handle process(created.hProcess), thread(created.hThread);
    to.reset();

    char buffer[4096];
    DWORD count = 0;
    std::string pending;
    const auto emit = [&log](const char *bytes, int length) {
        const int chars = MultiByteToWideChar(CP_UTF8, 0, bytes, length, nullptr, 0);
        if (!chars) return;
        std::wstring text(chars, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, bytes, length, text.data(), chars);
        std::wstring normalized;
        normalized.reserve(text.size() + 16);
        for (const auto ch : text) {
            if (ch == L'\r') continue;
            if (ch == L'\n') normalized += L'\r';
            if (ch >= L' ' || ch == L'\n' || ch == L'\t') normalized += ch;
        }
        log(std::move(normalized));
    };
    while (ReadFile(from.get(), buffer, sizeof buffer, &count, nullptr) && count) {
        pending.append(buffer, count);
        const auto newline = pending.find_last_of('\n');
        if (newline != std::string::npos) {
            emit(pending.data(), static_cast<int>(newline + 1));
            pending.erase(0, newline + 1);
        } else if (pending.size() >= 16384) {
            emit(pending.data(), static_cast<int>(pending.size()));
            pending.clear();
        }
    }
    if (!pending.empty()) emit(pending.data(), static_cast<int>(pending.size()));
    WaitForSingleObject(process.get(), INFINITE);
    DWORD result = 1;
    if (!GetExitCodeProcess(process.get(), &result)) return -1;
    return result == 0 ? 0 : 1;
}

fs::path private_tools()
{
    const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (!size) return {};
    std::wstring folder(size, L'\0');
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", folder.data(), size);
    if (!length || length >= size) return {};
    folder.resize(length);
    return fs::path(folder) / L"Galan Industries" / L"Vision Toolchain";
}

fs::path tool_path(const fs::path &root, const wchar_t *filename)
{
    return root / L"data/packages/arduino/tools/avr-gcc/7.3.0-atmel3.6.1-arduino7/bin" / filename;
}

bool installed(const fs::path &root)
{
    return fs::is_regular_file(root / L"arduino-cli-1.6.0.exe") &&
           fs::is_regular_file(root / L"arduino-cli.yaml") &&
           fs::is_regular_file(root / L"data/packages/arduino/hardware/avr/1.8.6/platform.txt") &&
           fs::is_regular_file(tool_path(root, L"avr-gcc.exe")) &&
           fs::is_regular_file(tool_path(root, L"avr-objcopy.exe"));
}

constexpr wchar_t bootstrap[] = LR"PS(
$ErrorActionPreference='Stop'
$root=Join-Path $env:LOCALAPPDATA 'Galan Industries\Vision Toolchain'
$lock=[Threading.Mutex]::new($false,'Local\VisionInteractiveArduinoCLI')
$locked=$false
$temp=$null
try {
    try { $locked=$lock.WaitOne([TimeSpan]::FromMinutes(10)) } catch [Threading.AbandonedMutexException] { $locked=$true }
    if (-not $locked) { throw 'Las herramientas ya se estan preparando en otra ventana.' }
    New-Item -ItemType Directory -Force -Path $root | Out-Null
    $cli=Join-Path $root 'arduino-cli-1.6.0.exe'
    if (-not (Test-Path -LiteralPath $cli -PathType Leaf)) {
        $temp=Join-Path ([IO.Path]::GetTempPath()) ('vision-cli-'+[Guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $temp | Out-Null
        $zip=Join-Path $temp 'cli.zip'
        Write-Output 'Descargando Arduino CLI oficial...'
        [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -UseBasicParsing -TimeoutSec 120 -Uri 'https://github.com/arduino/arduino-cli/releases/download/v1.6.0/arduino-cli_1.6.0_Windows_64bit.zip' -OutFile $zip
        if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne '2769b9b282ce597db9679d8ec14d726d57004ca4205ef4d7a795bf36b6cdc9d8') { throw 'El SHA-256 de Arduino CLI no coincide.' }
        Expand-Archive -LiteralPath $zip -DestinationPath $temp
        Move-Item -LiteralPath (Join-Path $temp 'arduino-cli.exe') -Destination $cli
    }
    $config=Join-Path $root 'arduino-cli.yaml'
    $data=Join-Path $root 'data'
    $settings=@{directories=@{data=$data;downloads=(Join-Path $root 'downloads');user=(Join-Path $root 'sketchbook')};build_cache=@{path=(Join-Path $root 'build-cache')}}
    [IO.File]::WriteAllText($config,($settings | ConvertTo-Json -Depth 4))
    $platform=Join-Path $data 'packages\arduino\hardware\avr\1.8.6\platform.txt'
    $compiler=Join-Path $data 'packages\arduino\tools\avr-gcc\7.3.0-atmel3.6.1-arduino7\bin\avr-gcc.exe'
    $objcopy=Join-Path $data 'packages\arduino\tools\avr-gcc\7.3.0-atmel3.6.1-arduino7\bin\avr-objcopy.exe'
    if (-not ((Test-Path -LiteralPath $platform) -and (Test-Path -LiteralPath $compiler) -and (Test-Path -LiteralPath $objcopy))) {
        Write-Output 'Preparando el paquete Arduino AVR Boards...'
        & $cli --config-file $config core update-index
        if ($LASTEXITCODE -ne 0) { throw 'No se pudo actualizar el indice de Arduino.' }
        & $cli --config-file $config core install arduino:avr@1.8.6
        if ($LASTEXITCODE -ne 0) { throw 'No se pudo instalar Arduino AVR Boards.' }
    }
    exit 0
} catch {
    Write-Output ('Error: '+$_.Exception.Message)
    exit 1
} finally {
    if ($temp) { Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue }
    if ($locked) { $lock.ReleaseMutex() }
    $lock.Dispose()
}
)PS";

constexpr const wchar_t *firmware_files[] = {
    L"firmware/main.c", L"kernel/scheduler.c", L"hal/avr/uno.c", L"graphics/protocol.c",
    L"graphics/draw.c", L"applications/desktop.c", L"applications/calc.c",
    L"applications/pong.c", L"applications/sport.c"
};

bool compile_line_os(const fs::path &source, const fs::path &output, const UploadLog &log)
{
    const auto root = private_tools();
    const auto elf = output / L"lineos.elf";
    std::vector<std::wstring> flags = {
        L"-mmcu=atmega328p", L"-DF_CPU=16000000UL", L"-std=c11", L"-Os",
        L"-ffunction-sections", L"-fdata-sections", L"-Wall", L"-Wextra", L"-Werror",
        L"-Ikernel", L"-Ihal", L"-Igraphics", L"-Iapplications"
    };
    flags.insert(flags.end(), std::begin(firmware_files), std::end(firmware_files));
    flags.insert(flags.end(), {L"-Wl,--gc-sections", L"-o", elf.wstring()});
    if (run(tool_path(root, L"avr-gcc.exe"), flags, source, log) != 0) return false;
    return run(tool_path(root, L"avr-objcopy.exe"),
        {L"-O", L"ihex", L"-R", L".eeprom", elf.wstring(), (output / L"lineos.hex").wstring()},
        source, log) == 0;
}

bool run_cli(const std::vector<std::wstring> &args, const UploadLog &log)
{
    const auto root = private_tools();
    std::vector<std::wstring> command = {L"--config-file", (root / L"arduino-cli.yaml").wstring()};
    command.insert(command.end(), args.begin(), args.end());
    return run(root / L"arduino-cli-1.6.0.exe", command, root, log) == 0;
}

fs::path build_folder()
{
    wchar_t id[40]{};
    GUID guid{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, id, ARRAYSIZE(id))) return {};
    const auto folder = private_tools() / L"builds" / id;
    fs::create_directories(folder);
    return folder;
}

} // namespace

FirmwareInput identify_firmware(const fs::path &path)
{
    if (fs::is_directory(path)) {
        const auto sketch = path / (path.filename().wstring() + L".ino");
        if (fs::is_regular_file(sketch)) return {FirmwareKind::sketch, sketch};
        for (auto file : firmware_files) {
            if (!fs::is_regular_file(path / file)) return {};
        }
        return {FirmwareKind::line_os, path};
    }
    if (!fs::is_regular_file(path)) return {};
    auto extension = path.extension().wstring();
    for (auto &ch : extension) ch = static_cast<wchar_t>(std::towlower(ch));
    if (extension == L".hex") return {FirmwareKind::image, path};
    if (extension == L".ino") return {FirmwareKind::sketch, path};
    return {};
}

bool prepare_arduino_tools(const UploadLog &log)
{
    const auto root = private_tools();
    if (root.empty()) {
        log(L"Windows no devolvió la carpeta privada del usuario.\r\n");
        return false;
    }
    if (installed(root)) return true;
    log(L"Preparando las herramientas de Arduino. La primera vez puede tardar varios minutos.\r\n");
    wchar_t system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system, ARRAYSIZE(system))) return false;
    const auto powershell = fs::path(system) / L"WindowsPowerShell/v1.0/powershell.exe";
    return run(powershell, {L"-NoProfile", L"-NonInteractive", L"-Command", bootstrap}, {}, log) == 0 &&
           installed(root);
}

bool program_uno(const FirmwareInput &input, const std::wstring &port, bool upload,
                 fs::path &compiled, const UploadLog &log)
{
    if (!prepare_arduino_tools(log)) return false;
    auto image = input.path;
    if (input.kind != FirmwareKind::image) {
        const auto output = build_folder();
        if (output.empty()) return false;
        log(L"Compilando para Arduino Uno clásico...\r\n");
        if (input.kind == FirmwareKind::line_os) {
            if (!compile_line_os(input.path, output, log)) return false;
            image = output / L"lineos.hex";
        } else if (input.kind == FirmwareKind::sketch) {
            if (!run_cli({L"compile", L"--fqbn", L"arduino:avr:uno", L"--output-dir",
                          output.wstring(), input.path.wstring()}, log)) return false;
            image = output / (input.path.filename().wstring() + L".hex");
        } else {
            return false;
        }
        if (!fs::is_regular_file(image)) {
            log(L"No se encontró la imagen compilada.\r\n");
            return false;
        }
        compiled = image;
        log(L"Firmware compilado:\r\n" + image.wstring() + L"\r\n");
    }
    if (!upload) return true;
    log(L"Cargando y verificando en " + port + L"...\r\n");
    return run_cli({L"upload", L"--fqbn", L"arduino:avr:uno", L"--port", port,
                    L"--verify", L"--input-file", image.wstring()}, log);
}
