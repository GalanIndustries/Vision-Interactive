#include "firmware_inspector.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string_view>
#include <vector>

namespace {

constexpr size_t file_limit = 64u * 1024u * 1024u;
constexpr size_t record_limit = 256u * 1024u;
constexpr size_t preview_size = 64;
using Bytes = std::vector<uint8_t>;

std::wstring hex(uint64_t value)
{
    std::wostringstream out;
    out << L"0x" << std::uppercase << std::hex << value;
    return out.str();
}

std::wstring preview(const uint8_t *data, size_t size, uint64_t address)
{
    std::wostringstream out;
    for (size_t row = 0; row < std::min(size, preview_size); row += 16) {
        out << std::uppercase << std::hex << std::setfill(L'0') << std::setw(8)
            << address + row << L"  ";
        const auto end = std::min(row + 16, size);
        for (size_t i = row; i < end; ++i) out << std::setw(2) << unsigned(data[i]) << L' ';
        out << L"\r\n";
    }
    out << L"\r\nPrimeros bytes en binario\r\n";
    for (size_t i = 0; i < std::min(size, size_t(8)); ++i) {
        for (uint8_t mask = 0x80; mask; mask >>= 1) out << (data[i] & mask ? L'1' : L'0');
        out << L' ';
    }
    return out.str();
}

std::wstring architecture(uint16_t machine)
{
    switch (machine) {
    case 3: return L"x86";
    case 40: return L"ARM";
    case 62: return L"x86-64";
    case 83: return L"AVR";
    case 94: return L"Xtensa";
    case 183: return L"AArch64";
    case 243: return L"RISC-V";
    default: return L"e_machine " + std::to_wstring(machine);
    }
}

uint64_t read_field(const uint8_t *bytes, size_t size, bool little)
{
    uint64_t value = 0;
    for (size_t i = 0; i < size; ++i) {
        value = (value << 8) | bytes[little ? size - i - 1 : i];
    }
    return value;
}

std::wstring inspect_elf(const Bytes &bytes)
{
    if (bytes.size() < 16) return L"ELF dañado. Identificador truncado.";
    const bool elf64 = bytes[4] == 2;
    const bool little = bytes[5] == 1;
    const size_t header = elf64 ? 64 : 52;
    if ((bytes[4] != 1 && !elf64) || (bytes[5] != 2 && !little) || bytes[6] != 1 ||
        bytes.size() < header || read_field(bytes.data() + 20, 4, little) != 1 ||
        read_field(bytes.data() + (elf64 ? 52 : 40), 2, little) != header) {
        return L"ELF dañado o encabezado sin soporte.";
    }
    const auto machine = static_cast<uint16_t>(read_field(bytes.data() + 18, 2, little));
    const auto entry = read_field(bytes.data() + 24, elf64 ? 8 : 4, little);
    return std::wstring(elf64 ? L"ELF de 64 bits" : L"ELF de 32 bits") + L"\r\nArquitectura: " +
        architecture(machine) + (little ? L"\r\nOrden: little-endian" : L"\r\nOrden: big-endian") +
        L"\r\nPunto de entrada declarado: " + hex(entry) +
        L"\r\n\r\nPrimeros bytes (posición en archivo)\r\n" + preview(bytes.data(), bytes.size(), 0);
}

int digit(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

bool parse_hex_line(std::string_view line, uint8_t *record)
{
    if (line.size() < 11 || line.size() > 521 || line.size() % 2 == 0 || line.front() != ':') return false;
    uint8_t sum = 0;
    const size_t length = (line.size() - 1) / 2;
    for (size_t i = 0; i < length; ++i) {
        const int hi = digit(line[1 + i * 2]);
        const int lo = digit(line[2 + i * 2]);
        if (hi < 0 || lo < 0) return false;
        record[i] = static_cast<uint8_t>(hi * 16 + lo);
        sum = static_cast<uint8_t>(sum + record[i]);
    }
    return sum == 0 && length == size_t(record[0]) + 5;
}

struct Range {
    uint64_t first, end;
};

std::wstring inspect_hex(std::string_view input)
{
    std::vector<Range> ranges;
    uint32_t base = 0;
    size_t line_number = 0;
    bool ended = false;
    Bytes first_data;
    uint64_t first_address = std::numeric_limits<uint64_t>::max();
    const auto error = [&] {
        return L"Intel HEX inválido en línea " + std::to_wstring(line_number) +
               L". Comprueba el formato, el checksum y el registro final.";
    };

    while (!input.empty()) {
        auto line = input.substr(0, input.find('\n'));
        input.remove_prefix(std::min(line.size() + 1, input.size()));
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        ++line_number;
        if (line.empty()) continue;

        uint8_t record[260];
        if (ended || !parse_hex_line(line, record)) return error();
        const uint8_t count = record[0];
        const auto offset = static_cast<uint16_t>(read_field(record + 1, 2, false));
        const uint8_t type = record[3];
        const auto data = record + 4;
        switch (type) {
        case 0: {
            if (!count) break;
            const uint64_t start = uint64_t(base) + offset;
            const uint64_t end = start + count;
            if (end > (uint64_t(1) << 32)) return error();
            if (ranges.size() == record_limit) return L"Intel HEX supera el límite de 262144 registros de datos.";
            ranges.push_back({start, end});
            if (start < first_address) {
                first_address = start;
                first_data.assign(data, data + count);
            }
            break;
        }
        case 1:
            if (count || offset) return error();
            ended = true;
            break;
        case 2:
        case 4:
            if (count != 2 || offset) return error();
            base = static_cast<uint32_t>(read_field(data, 2, false)) << (type == 2 ? 4 : 16);
            break;
        case 3:
        case 5:
            if (count != 4 || offset) return error();
            break;
        default:
            return error();
        }
    }
    if (!ended) return L"Intel HEX incompleto. Falta el registro de fin.";
    if (ranges.empty()) return L"Intel HEX válido. No hay registros de datos.";

    std::sort(ranges.begin(), ranges.end(), [](const Range &a, const Range &b) {
        return a.first < b.first;
    });
    uint64_t end = 0, unique_bytes = 0;
    size_t blocks = 0;
    bool overlaps = false;
    for (const auto &range : ranges) {
        if (range.first < end) overlaps = true;
        if (range.first > end || blocks == 0) ++blocks;
        const uint64_t start = std::max(end, range.first);
        if (range.end > start) unique_bytes += range.end - start;
        end = std::max(end, range.end);
    }
    return L"Intel HEX. Checksum correcto para cada registro.\r\n"
        L"Datos: " + std::to_wstring(unique_bytes) + L" bytes en " + std::to_wstring(blocks) +
        L" bloques de direcciones\r\nPrimera dirección: " + hex(first_address) +
        L"\r\nÚltima dirección: " + hex(end - 1) +
        (overlaps ? L"\r\nHay registros superpuestos. Los contenidos no se compararon." : L"") +
        L"\r\nArquitectura: depende de la placa.\r\n\r\nPrimer registro por dirección\r\n" +
        preview(first_data.data(), first_data.size(), first_address);
}

} // namespace

std::wstring inspect_firmware(const std::filesystem::path &path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return L"No se pudo abrir la imagen para lectura.";
    const auto length = file.tellg();
    if (length < 0 || uint64_t(length) > file_limit) return L"Tamaño de archivo no disponible o superior a 64 MiB.";
    if (length == 0) return L"La imagen está vacía.";

    Bytes bytes(static_cast<size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
        return L"No se pudo leer la imagen completa.";
    }
    std::wstring summary = L"Archivo: " + std::to_wstring(bytes.size()) + L" bytes\r\n\r\n";
    if (bytes.size() >= 4 && bytes[0] == 0x7f && bytes[1] == 'E' && bytes[2] == 'L' && bytes[3] == 'F') {
        return summary + inspect_elf(bytes);
    }

    std::string_view input(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    if (input.substr(0, 3) == "\xef\xbb\xbf") input.remove_prefix(3);
    if (!input.empty() && input.front() == ':') return summary + inspect_hex(input);
    return summary + L"Binario sin formato identificado.\r\n"
        L"El procesador, el mapa de memoria y el punto de entrada quedan por identificar.\r\n\r\n"
        L"Primeros bytes (posición en archivo)\r\n" + preview(bytes.data(), bytes.size(), 0);
}
