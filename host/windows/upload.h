#ifndef LINE_VISION_UPLOAD_H
#define LINE_VISION_UPLOAD_H

#include <filesystem>
#include <functional>
#include <string>

enum class FirmwareKind { invalid, image, sketch, line_os };

struct FirmwareInput {
    FirmwareKind kind = FirmwareKind::invalid;
    std::filesystem::path path;
};

using UploadLog = std::function<void(std::wstring)>;

FirmwareInput identify_firmware(const std::filesystem::path &path);
bool prepare_arduino_tools(const UploadLog &log);
bool program_uno(const FirmwareInput &input, const std::wstring &port,
                 bool upload, std::filesystem::path &compiled, const UploadLog &log);

#endif
