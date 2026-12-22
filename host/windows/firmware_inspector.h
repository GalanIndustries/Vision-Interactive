#ifndef LINE_FIRMWARE_INSPECTOR_H
#define LINE_FIRMWARE_INSPECTOR_H

#include <filesystem>
#include <string>

std::wstring inspect_firmware(const std::filesystem::path &path);

#endif
