#include "firmware_inspector.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace {

void expect(const std::wstring &report, const wchar_t *fragment)
{
    assert(report.find(fragment) != std::wstring::npos);
}

std::wstring inspect_sample(const std::filesystem::path &directory, const char *name,
                            std::string_view bytes)
{
    const auto path = directory / name;
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.close();
    assert(output);
    return inspect_firmware(path);
}

} // namespace

int main(int argc, char **argv)
{
    assert(argc == 4);
    auto report = inspect_firmware(argv[1]);
    expect(report, L"ELF de 32 bits");
    expect(report, L"Arquitectura: AVR");

    report = inspect_firmware(argv[2]);
    expect(report, L"Checksum correcto");
    expect(report, L"Primera dirección: 0x0");

    const std::filesystem::path samples = argv[3];
    std::filesystem::create_directories(samples);
    report = inspect_sample(samples, "extended.hex",
        ":020000040001F9\r\n:02001000AA55EF\r\n:010011005599\r\n"
        ":01001300FEEE\r\n:00000001FF\r\n");
    expect(report, L"3 bytes en 2 bloques");
    expect(report, L"Primera dirección: 0x10010");
    expect(report, L"Última dirección: 0x10013");
    expect(report, L"superpuestos");
    expect(report, L"10101010 01010101");

    report = inspect_sample(samples, "bad-checksum.hex", ":0100000001FF\n:00000001FF");
    expect(report, L"Intel HEX inválido");

    report = inspect_sample(samples, "truncated.hex", ":0100000042BD");
    expect(report, L"Falta el registro de fin");

    report = inspect_sample(samples, "raw.bin", std::string_view("\x00\xff\xa5", 3));
    expect(report, L"Binario sin formato identificado");
    expect(report, L"00000000 11111111 10100101");

    report = inspect_sample(samples, "truncated.elf", "\x7f""ELF");
    expect(report, L"Identificador truncado");
}
