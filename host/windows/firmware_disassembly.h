#ifndef LINE_FIRMWARE_DISASSEMBLY_H
#define LINE_FIRMWARE_DISASSEMBLY_H

#include <filesystem>
#include <string>

std::wstring disassemble_avr(const std::filesystem::path &path);

#endif
