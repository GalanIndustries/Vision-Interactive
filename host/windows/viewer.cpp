#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dbt.h>
#include <cfgmgr32.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <setupapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>
#include <cwchar>
#include <string>
#include <memory>
#include <thread>
#include <vector>

#include "protocol.h"
#include "ports.h"
#include "firmware_inspector.h"
#include "firmware_disassembly.h"
#include "upload.h"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) DWORD NvOptimusEnablement = 1;
extern "C" __declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;

namespace {
constexpr int port_list_id = 101;
constexpr int open_id = 102;
constexpr int refresh_id = 103;
constexpr int compile_id = 104;
constexpr int upload_id = 105;
constexpr int inspect_id = 107;
constexpr int select_file_id = 108;
constexpr int bundled_id = 109;
constexpr int folder_id = 110;
constexpr UINT upload_log_message = WM_APP + 10;
constexpr UINT upload_done_message = WM_APP + 11;
constexpr WPARAM prepare_action = 2;
constexpr wchar_t product[] = L"Vision Interactive";
constexpr int icon_id = 101;
constexpr GUID ports_class = {0x4d36e978, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

constexpr UINT canvas_status_message = WM_APP + 12;
constexpr UINT ports_ready_message = WM_APP + 13;
constexpr size_t max_scene = 2048;

struct Viewer {
    HWND launcher = nullptr;
    HWND ports = nullptr;
    HWND window = nullptr;
    bool enumerating = false;
    bool refresh_pending = false;
    bool left_down = false;
    bool port_missing = false;
    std::vector<Port> devices;
    Port preferred_port;
    ComPtr<ID2D1Factory1> factory;
    ComPtr<IDWriteFactory> write_factory;
    ComPtr<IDWriteTextFormat> font;
};

struct Session {
    HWND window = nullptr;
    std::wstring port;
    std::mutex mutex;
    std::wstring status = L"Abriendo el puerto USB...";
    std::wstring renderer;
    std::deque<LinePacket> input;
    std::vector<uint8_t> pending_scene;
    std::atomic_bool serial_closed{false};
    std::atomic_bool stop{false};
    std::atomic_bool painted{false};
    std::atomic_bool redraw{true};
    bool failed = false;

    // These resources are only used by the graphics worker.
    std::wstring adapter_name;
    ComPtr<ID2D1Factory1> factory;
    ComPtr<IDWriteTextFormat> font;
    ComPtr<ID3D11Device> gpu;
    ComPtr<IDXGISwapChain1> swap_chain;
    ComPtr<ID2D1DeviceContext> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    std::vector<uint8_t> scene;
    UINT width = 0, height = 0;

    // These resources are only used by the serial worker.
    HANDLE serial = INVALID_HANDLE_VALUE;
    LineDecoder decoder{};
    std::vector<uint8_t> staging;
    uint8_t sequence = 0, batch = 0;
    uint16_t frame = 0;
    ULONGLONG next_hello = 0, last_batch = 0;
    bool receiving = false, ready = false;

    ~Session()
    {
        if (serial != INVALID_HANDLE_VALUE) CloseHandle(serial);
    }
};

std::shared_ptr<Session> canvas;
std::weak_ptr<Session> closing_canvas;

Viewer viewer;

void message(HWND owner, const wchar_t *text)
{
    MessageBoxW(owner, text, product, MB_OK | MB_ICONINFORMATION);
}

bool com_name(const std::wstring &name)
{
    return name.size() > 3 && name.compare(0, 3, L"COM") == 0 &&
           name.find_first_not_of(L"0123456789", 3) == std::wstring::npos;
}

bool uno_hardware_id(const wchar_t *ids)
{
    for (const wchar_t *id = ids; *id; id += wcslen(id) + 1) {
        constexpr const wchar_t *compatible[] = {
            L"USB\\VID_2341&PID_0043", L"USB\\VID_2A03&PID_0043", L"USB\\VID_2341&PID_0001",
            L"USB\\VID_2341&PID_0243", L"USB\\VID_2341&PID_006A"
        };
        for (const auto prefix : compatible) {
            const size_t length = wcslen(prefix);
            if (_wcsnicmp(id, prefix, length) == 0 && (!id[length] || id[length] == L'&')) return true;
        }
    }
    return false;
}

std::vector<Port> enumerate_ports()
{
    std::vector<Port> ports;
    const HDEVINFO info = SetupDiGetClassDevsW(&ports_class, nullptr, nullptr, DIGCF_PRESENT);
    if (info != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA device{};
        device.cbSize = sizeof device;
        for (DWORD i = 0; SetupDiEnumDeviceInfo(info, i, &device); ++i) {
            const HKEY key = SetupDiOpenDevRegKey(info, &device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
            if (key == INVALID_HANDLE_VALUE) continue;
            wchar_t name[32]{};
            DWORD size = sizeof name, type = 0;
            const auto status = RegQueryValueExW(key, L"PortName", nullptr, &type,
                                                reinterpret_cast<BYTE *>(name), &size);
            RegCloseKey(key);
            name[ARRAYSIZE(name) - 1] = 0;
            if (status != ERROR_SUCCESS || type != REG_SZ || !com_name(name)) continue;

            wchar_t hardware[1026]{}, friendly[258]{};
            SetupDiGetDeviceRegistryPropertyW(info, &device, SPDRP_HARDWAREID, nullptr,
                reinterpret_cast<BYTE *>(hardware), sizeof hardware - 2 * sizeof(wchar_t), nullptr);
            SetupDiGetDeviceRegistryPropertyW(info, &device, SPDRP_FRIENDLYNAME, nullptr,
                reinterpret_cast<BYTE *>(friendly), sizeof friendly - sizeof(wchar_t), nullptr);
            wchar_t instance[MAX_DEVICE_ID_LEN]{};
            SetupDiGetDeviceInstanceIdW(info, &device, instance, ARRAYSIZE(instance), nullptr);
            const bool uno = uno_hardware_id(hardware);
            std::wstring label = name;
            if (uno) label += L"  |  Arduino Uno";
            else if (*friendly) label += L"  |  " + std::wstring(friendly);
            ports.push_back({name, label, instance, uno});
        }
        SetupDiDestroyDeviceInfoList(info);
    }

    std::vector<wchar_t> devices(65536);
    if (QueryDosDeviceW(nullptr, devices.data(), static_cast<DWORD>(devices.size()))) {
        for (const wchar_t *name = devices.data(); *name; name += wcslen(name) + 1) {
            if (com_name(name) && std::none_of(ports.begin(), ports.end(),
                    [name](const Port &port) { return port.name == name; })) {
                ports.push_back({name, name, {}, false});
            }
        }
    }
    std::sort(ports.begin(), ports.end(), [](const Port &a, const Port &b) {
        if (a.uno != b.uno) return a.uno;
        return a.name.size() == b.name.size() ? a.name < b.name : a.name.size() < b.name.size();
    });

    return ports;
}

void apply_ports(std::vector<Port> ports)
{
    SendMessageW(viewer.ports, LB_RESETCONTENT, 0, 0);
    viewer.devices = std::move(ports);

    for (const auto &port : viewer.devices) {
        SendMessageW(viewer.ports, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(port.label.c_str()));
    }
    const int choice = matching_port(viewer.devices, viewer.preferred_port);
    if (choice >= 0) {
        SendMessageW(viewer.ports, LB_SETCURSEL, static_cast<WPARAM>(choice), 0);
        viewer.preferred_port = viewer.devices[static_cast<size_t>(choice)];
    }
}

void refresh_ports(HWND window)
{
    if (viewer.enumerating) {
        viewer.refresh_pending = true;
        return;
    }

    viewer.enumerating = true;
    try {
        std::thread([window] {
            auto result = std::make_unique<std::vector<Port>>();
            try {
                *result = enumerate_ports();
            } catch (const std::exception &) {
            }
            if (PostMessageW(window, ports_ready_message, 0, reinterpret_cast<LPARAM>(result.get()))) {
                result.release();
            }
        }).detach();
    } catch (const std::exception &) {
        viewer.enumerating = false;
    }
}

std::wstring selected_port()
{
    const LRESULT index = SendMessageW(viewer.ports, LB_GETCURSEL, 0, 0);
    if (index < 0 || size_t(index) >= viewer.devices.size()) return {};
    return viewer.devices[size_t(index)].name;
}

bool open_serial(Session &session)
{
    session.serial = CreateFileW((L"\\\\.\\" + session.port).c_str(), GENERIC_READ | GENERIC_WRITE,
                                0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (session.serial == INVALID_HANDLE_VALUE) return false;

    DCB config{};
    config.DCBlength = sizeof config;
    if (!GetCommState(session.serial, &config)) return false;
    config.BaudRate = CBR_115200;
    config.ByteSize = 8;
    config.Parity = NOPARITY;
    config.StopBits = ONESTOPBIT;
    config.fBinary = TRUE;
    config.fParity = FALSE;
    config.fOutxCtsFlow = FALSE;
    config.fOutxDsrFlow = FALSE;
    config.fDtrControl = DTR_CONTROL_ENABLE;
    config.fDsrSensitivity = FALSE;
    config.fTXContinueOnXoff = TRUE;
    config.fOutX = FALSE;
    config.fInX = FALSE;
    config.fErrorChar = FALSE;
    config.fNull = FALSE;
    config.fRtsControl = RTS_CONTROL_DISABLE;
    config.fAbortOnError = FALSE;
    COMMTIMEOUTS timeouts{};
    timeouts.ReadIntervalTimeout = MAXDWORD;
    timeouts.WriteTotalTimeoutConstant = 30;
    return SetCommState(session.serial, &config) &&
           SetCommTimeouts(session.serial, &timeouts) &&
           PurgeComm(session.serial, PURGE_RXCLEAR | PURGE_TXCLEAR);
}

void close_serial(Session &session)
{
    if (session.serial != INVALID_HANDLE_VALUE) CloseHandle(session.serial);
    session.serial = INVALID_HANDLE_VALUE;
}

bool send(Session &session, const LinePacket &packet)
{
    uint8_t wire[LINE_WIRE_MAX];
    DWORD written = 0;
    const DWORD length = line_encode(wire, &packet, session.sequence++);
    return WriteFile(session.serial, wire, length, &written, nullptr) && written == length;
}

bool resync(Session &session)
{
    session.ready = session.receiving = false;
    session.next_hello = GetTickCount64() + 750;
    session.staging.clear();
    LinePacket packet{};
    packet.type = LINE_RESYNC;
    return send(session, packet);
}

bool valid_operations(const uint8_t *data, size_t size)
{
    while (size >= 2) {
        const size_t length = data[1];
        if (length > size - 2) return false;
        switch (data[0]) {
        case LINE_CLEAR: if (length != 2) return false; break;
        case LINE_RECT: if (length != 10) return false; break;
        case LINE_TEXT:
            if (length < 6) return false;
            for (size_t i = 8; i < 2 + length; ++i) {
                if (data[i] < 32 || data[i] > 126) return false;
            }
            break;
        default: return false;
        }
        data += 2 + length;
        size -= 2 + length;
    }
    return size == 0;
}

bool accept_packet(Session &session, const LinePacket &packet)
{
    if (packet.type == LINE_HELLO_ACK && packet.length == 4 &&
        line_get16(packet.payload) == LINE_WIDTH && line_get16(packet.payload + 2) == LINE_HEIGHT) {
        session.ready = true;
        session.receiving = false;
        return true;
    }
    if (!session.ready || packet.type != LINE_DRAW || packet.length < 4) return true;
    const uint16_t frame = line_get16(packet.payload);
    const uint8_t index = packet.payload[2];
    const uint8_t flags = packet.payload[3];
    const bool start = (flags & LINE_START) != 0;
    if (flags & ~(LINE_START | LINE_END | LINE_FULL)) return resync(session);
    if (start) {
        if (index || !(flags & LINE_FULL)) return resync(session);
        session.receiving = true;
        session.staging.clear();
        session.frame = frame;
        session.batch = 0;
    } else if (flags & LINE_FULL) {
        return resync(session);
    }
    if (!session.receiving || frame != session.frame || index != session.batch ||
        session.staging.size() + packet.length - 4 > max_scene ||
        !valid_operations(packet.payload + 4, packet.length - 4)) return resync(session);
    ++session.batch;
    session.last_batch = GetTickCount64();
    session.staging.insert(session.staging.end(), packet.payload + 4, packet.payload + packet.length);
    if (!(flags & LINE_END)) return true;
    {
        const std::lock_guard<std::mutex> lock(session.mutex);
        session.pending_scene.swap(session.staging);
    }
    session.receiving = false;
    session.next_hello = session.last_batch + 4000;
    session.redraw.store(true);

    LinePacket ack{};
    ack.type = LINE_FRAME_ACK;
    ack.length = 2;
    line_put16(ack.payload, frame);
    return send(session, ack);
}

struct Viewport {
    float x, y, scale;
};

Viewport viewport(HWND window)
{
    RECT bounds{};
    GetClientRect(window, &bounds);
    const float scale = std::min(bounds.right / float(LINE_WIDTH), bounds.bottom / float(LINE_HEIGHT));
    return {(bounds.right - LINE_WIDTH * scale) * .5f, (bounds.bottom - LINE_HEIGHT * scale) * .5f, scale};
}

void release_graphics(Session &session)
{
    session.brush.Reset();
    session.target.Reset();
    session.swap_chain.Reset();
    session.gpu.Reset();
}

HRESULT bind_back_buffer(Session &session)
{
    ComPtr<IDXGISurface> buffer;
    HRESULT result = session.swap_chain->GetBuffer(0, IID_PPV_ARGS(&buffer));
    if (FAILED(result)) return result;
    const auto properties = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
    ComPtr<ID2D1Bitmap1> bitmap;
    result = session.target->CreateBitmapFromDxgiSurface(buffer.Get(), &properties, &bitmap);
    if (SUCCEEDED(result)) session.target->SetTarget(bitmap.Get());
    return result;
}

HRESULT prepare_graphics(Session &session, UINT width, UINT height)
{
    if (session.target) return S_OK;
    ComPtr<IDXGIFactory2> dxgi;
    HRESULT result = CreateDXGIFactory1(IID_PPV_ARGS(&dxgi));
    if (FAILED(result)) return result;

    ComPtr<IDXGIAdapter1> preferred;
    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        if (dxgi->EnumAdapters1(index, &adapter) != S_OK) break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        preferred = adapter;
        break;
    }
    if (!preferred) return DXGI_ERROR_UNSUPPORTED;
    DXGI_ADAPTER_DESC1 desc{};
    result = preferred->GetDesc1(&desc);
    if (FAILED(result)) return result;
    result = D3D11CreateDevice(preferred.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &session.gpu, nullptr, nullptr);
    if (FAILED(result)) return result;

    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<ID2D1Device> drawing;
    result = session.gpu.As(&dxgi_device);
    if (SUCCEEDED(result)) result = session.factory->CreateDevice(dxgi_device.Get(), &drawing);
    if (SUCCEEDED(result)) result = drawing->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &session.target);
    if (FAILED(result)) return result;
    session.target->SetDpi(96, 96);

    DXGI_SWAP_CHAIN_DESC1 surface{};
    surface.Width = width;
    surface.Height = height;
    surface.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    surface.SampleDesc.Count = 1;
    surface.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    surface.BufferCount = 2;
    surface.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    result = dxgi->CreateSwapChainForHwnd(session.gpu.Get(), session.window, &surface, nullptr, nullptr, &session.swap_chain);
    if (SUCCEEDED(result)) result = bind_back_buffer(session);
    if (SUCCEEDED(result)) {
        result = session.target->CreateSolidColorBrush(D2D1::ColorF(0xffffff), &session.brush);
    }
    if (FAILED(result)) {
        release_graphics(session);
    } else {
        session.adapter_name = desc.Description;
        session.width = width;
        session.height = height;
    }
    return result;
}

D2D1_COLOR_F color(uint16_t rgb)
{
    return D2D1::ColorF((rgb >> 11) / 31.0f, ((rgb >> 5) & 63) / 63.0f, (rgb & 31) / 31.0f);
}

void draw_scene(Session &session)
{
    auto &target = *session.target.Get();
    for (size_t offset = 0; offset < session.scene.size();) {
        const uint8_t code = session.scene[offset];
        const uint8_t length = session.scene[offset + 1];
        const uint8_t *data = session.scene.data() + offset + 2;
        if (code == LINE_CLEAR) {
            session.brush->SetColor(color(line_get16(data)));
            target.FillRectangle(D2D1::RectF(0, 0, LINE_WIDTH, LINE_HEIGHT), session.brush.Get());
        } else {
            const float x = line_get16(data), y = line_get16(data + 2);
            if (code == LINE_RECT) {
                session.brush->SetColor(color(line_get16(data + 8)));
                target.FillRectangle(D2D1::RectF(x, y, x + line_get16(data + 4),
                                               y + line_get16(data + 6)), session.brush.Get());
            } else if (code == LINE_TEXT) {
                const std::wstring text(data + 6, data + length);
                session.brush->SetColor(color(line_get16(data + 4)));
                target.DrawText(text.c_str(), static_cast<UINT32>(text.size()), session.font.Get(),
                                D2D1::RectF(x, y - 1, LINE_WIDTH + 1, y + 15), session.brush.Get());
            }
        }
        offset += length + 2;
    }
}

bool draw_frame(Session &session)
{
    RECT bounds{};
    if (!GetClientRect(session.window, &bounds)) return false;
    if (bounds.right <= 0 || bounds.bottom <= 0) return true;
    const UINT width = static_cast<UINT>(bounds.right);
    const UINT height = static_cast<UINT>(bounds.bottom);
    if (FAILED(prepare_graphics(session, width, height))) return false;
    if (session.width != width || session.height != height) {
        session.target->SetTarget(nullptr);
        if (FAILED(session.swap_chain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0)) ||
            FAILED(bind_back_buffer(session))) return false;
        session.width = width;
        session.height = height;
    }

    if (session.stop.load()) return true;
    auto &target = *session.target.Get();
    target.BeginDraw();
    target.SetTransform(D2D1::Matrix3x2F::Identity());
    target.Clear(D2D1::ColorF(0x09111b));
    const auto view = viewport(session.window);
    target.SetTransform(D2D1::Matrix3x2F(view.scale, 0, 0, view.scale, view.x, view.y));
    target.PushAxisAlignedClip(D2D1::RectF(0, 0, LINE_WIDTH, LINE_HEIGHT), D2D1_ANTIALIAS_MODE_ALIASED);
    draw_scene(session);
    target.PopAxisAlignedClip();
    if (FAILED(target.EndDraw())) return false;
    return SUCCEEDED(session.swap_chain->Present(1, 0));
}

LinePacket click_packet(HWND window, int x, int y, bool pressed)
{
    const auto view = viewport(window);
    uint16_t px = UINT16_MAX, py = UINT16_MAX;
    if (view.scale > 0 && x >= view.x && y >= view.y &&
        x < view.x + LINE_WIDTH * view.scale && y < view.y + LINE_HEIGHT * view.scale) {
        px = static_cast<uint16_t>((x - view.x) / view.scale);
        py = static_cast<uint16_t>((y - view.y) / view.scale);
    }
    LinePacket packet{};
    packet.type = LINE_INPUT;
    packet.length = 7;
    packet.payload[2] = pressed ? 1 : 0;
    line_put16(packet.payload + 3, px);
    line_put16(packet.payload + 5, py);
    return packet;
}

bool poll_serial(Session &session)
{
    uint8_t data[2048];
    DWORD count = 0;
    if (!ReadFile(session.serial, data, sizeof data, &count, nullptr)) return false;
    LinePacket packet{};
    for (DWORD i = 0; i < count; ++i) {
        if (line_decode_byte(&session.decoder, data[i], &packet) && !accept_packet(session, packet)) return false;
    }
    const ULONGLONG now = GetTickCount64();
    if (session.receiving && now - session.last_batch >= 350) return resync(session);
    if (!session.receiving && now >= session.next_hello) {
        session.next_hello = now + 750;
        packet.type = LINE_HELLO;
        packet.length = 0;
        if (!send(session, packet)) return false;
    }
    return true;
}

void report_canvas(Session &session, std::wstring status, bool failed = false)
{
    {
        const std::lock_guard<std::mutex> lock(session.mutex);
        if (session.failed) return;
        session.status = std::move(status);
        session.failed = failed;
        if (failed) session.painted.store(false);
    }
    if (!session.stop.load()) PostMessageW(session.window, canvas_status_message, 0, 0);
}

void run_serial(Session &session)
{
    if (!open_serial(session)) {
        report_canvas(session, L"No se pudo abrir el puerto. Cierra el monitor serie o la ventana de carga y vuelve a intentar.", true);
        return;
    }
    report_canvas(session, L"Esperando un firmware compatible con Line Graphics...");
    const auto started = GetTickCount64();
    bool reported_timeout = false;
    while (!session.stop.load()) {
        if (!poll_serial(session)) {
            report_canvas(session, L"Se perdió el puerto USB. Cierra esta ventana y vuelve a conectar el Uno.", true);
            return;
        }

        std::deque<LinePacket> input;
        {
            const std::lock_guard<std::mutex> lock(session.mutex);
            input.swap(session.input);
        }
        if (session.ready) {
            for (const auto &packet : input) {
                if (session.stop.load()) return;
                if (!send(session, packet)) {
                    report_canvas(session, L"El puerto dejó de aceptar datos. Vuelve a conectar el Uno.", true);
                    return;
                }
            }
        }
        if (!session.last_batch && !reported_timeout && GetTickCount64() - started >= 5000) {
            reported_timeout = true;
            report_canvas(session, L"El puerto está abierto. El firmware todavía no responde al protocolo Line Graphics.");
        }
        Sleep(8);
    }
}

void run_renderer(Session &session)
{
    while (!session.stop.load()) {
        if (session.redraw.exchange(false)) {
            {
                const std::lock_guard<std::mutex> lock(session.mutex);
                if (!session.pending_scene.empty()) {
                    session.scene.swap(session.pending_scene);
                    session.pending_scene.clear();
                }
            }

            if (!session.scene.empty()) {
                const bool first = !session.painted.load();
                if (first) report_canvas(session, L"Firmware conectado. Preparando la GPU...");
                if (session.stop.load()) return;
                if (!draw_frame(session)) {
                    report_canvas(session, L"El firmware respondió, pero no se pudo dibujar con Direct2D. Cierra esta ventana y vuelve a abrir el visor.", true);
                    return;
                }
                if (first && session.target) {
                    {
                        const std::lock_guard<std::mutex> lock(session.mutex);
                        if (session.failed) return;
                        session.renderer = session.adapter_name;
                        session.painted.store(true);
                    }
                    if (!session.stop.load()) PostMessageW(session.window, canvas_status_message, 0, 0);
                }
            }
        }
        Sleep(8);
    }
}

void enqueue_packet(const LinePacket &packet)
{
    if (!canvas || !canvas->painted.load()) return;
    const std::lock_guard<std::mutex> lock(canvas->mutex);
    if (canvas->input.size() < 32) canvas->input.push_back(packet);
}

LRESULT CALLBACK canvas_proc(HWND window, UINT event, WPARAM wparam, LPARAM lparam)
{
    switch (event) {
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        if (!canvas || !canvas->painted.load()) {
            RECT bounds{};
            GetClientRect(window, &bounds);
            FillRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
            InflateRect(&bounds, -24, -24);
            std::wstring text = L"Abriendo el visor Line Graphics...";
            if (canvas) {
                const std::lock_guard<std::mutex> lock(canvas->mutex);
                text = canvas->status;
            }
            DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &bounds, DT_LEFT | DT_WORDBREAK);
        } else {
            canvas->redraw.store(true);
        }
        EndPaint(window, &paint);
        return 0;
    }
    case canvas_status_message:
        if (canvas && canvas->window == window) {
            std::wstring adapter;
            {
                const std::lock_guard<std::mutex> lock(canvas->mutex);
                adapter = canvas->renderer;
            }
            if (!adapter.empty()) {
                const auto title = std::wstring(product) + L"  |  " + canvas->port + L"  |  " + adapter;
                SetWindowTextW(window, title.c_str());
            }
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    case WM_SIZE:
        if (canvas && canvas->window == window) canvas->redraw.store(true);
        return 0;
    case WM_LBUTTONDOWN:
        if (!canvas || !canvas->painted.load()) return 0;
        SetFocus(window);
        SetCapture(window);
        viewer.left_down = true;
        enqueue_packet(click_packet(window, GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam), true));
        return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (viewer.left_down) {
            viewer.left_down = false;
            if (GetCapture() == window) ReleaseCapture();
            enqueue_packet(click_packet(window, -1, -1, false));
        }
        return 0;
    case WM_CHAR:
        if (wparam <= 127) {
            LinePacket packet{};
            packet.type = LINE_CONSOLE_IN;
            packet.length = 1;
            packet.payload[0] = wparam == '\r' ? '=' : static_cast<uint8_t>(wparam);
            enqueue_packet(packet);
        }
        return 0;
    case WM_DESTROY:
        viewer.left_down = false;
        if (canvas) {
            canvas->stop.store(true);
            closing_canvas = canvas;
            canvas.reset();
        }
        viewer.window = nullptr;
        ShowWindow(viewer.launcher, SW_SHOWNORMAL);
        return 0;
    default: return DefWindowProcW(window, event, wparam, lparam);
    }
}

void open_selected(HWND launcher)
{
    if (viewer.window) {
        SetForegroundWindow(viewer.window);
        return;
    }
    const auto port = selected_port();
    if (port.empty()) {
        message(launcher, L"Conecta el Arduino por USB y pulsa Actualizar.");
        return;
    }
    if (const auto closing = closing_canvas.lock(); closing && !closing->serial_closed.load()) {
        message(launcher, L"Se está cerrando la conexión anterior. Intenta de nuevo en unos segundos.");
        return;
    }

    const std::wstring title = std::wstring(product) + L"  |  " + port;
    viewer.window = CreateWindowExW(0, L"LineCanvas", title.c_str(), WS_OVERLAPPEDWINDOW,
                                    CW_USEDEFAULT, CW_USEDEFAULT, 980, 598, nullptr, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
    if (!viewer.window) {
        message(launcher, L"No se pudo abrir el visor Line Graphics.");
        return;
    }
    try {
        canvas = std::make_shared<Session>();
        canvas->port = port;
        canvas->window = viewer.window;
        canvas->factory = viewer.factory;
        canvas->font = viewer.font;
        std::thread([session = canvas] {
            try {
                run_serial(*session);
            } catch (const std::exception &) {
                report_canvas(*session, L"No se pudo completar la conexión Line Graphics.", true);
            }
            close_serial(*session);
            session->serial_closed.store(true);
            session->stop.store(true);
        }).detach();
        std::thread([session = canvas] {
            try {
                run_renderer(*session);
            } catch (const std::exception &) {
                report_canvas(*session, L"No se pudo iniciar el dibujo con la GPU.", true);
            }
            session->stop.store(true);
            release_graphics(*session);
        }).detach();
    } catch (const std::exception &) {
        DestroyWindow(viewer.window);
        message(launcher, L"No se pudo iniciar la conexión con el Arduino.");
        return;
    }
    ShowWindow(viewer.window, SW_SHOW);
}

HWND control(HWND parent, const wchar_t *type, const wchar_t *label, DWORD style,
             int x, int y, int width, int height, int id)
{
    HWND child = CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | style, x, y, width, height,
                                 parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
    SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    return child;
}

struct ProgramPanel {
    FirmwareInput input;
    std::filesystem::path package;
    HWND filename = nullptr;
    HWND status = nullptr;
    HWND log = nullptr;
    bool busy = false;
};

ProgramPanel panel;

struct FirmwareWorkResult {
    bool success = false;
    bool serial_config_failed = false;
    std::filesystem::path compiled;
};

std::filesystem::path application_folder()
{
    wchar_t name[32768]{};
    const DWORD size = GetModuleFileNameW(nullptr, name, ARRAYSIZE(name));
    if (!size || size == ARRAYSIZE(name)) return {};
    return std::filesystem::path(name).parent_path();
}

void refresh_actions(HWND window)
{
    const bool source = panel.input.kind == FirmwareKind::line_os || panel.input.kind == FirmwareKind::sketch;
    SetWindowTextW(GetDlgItem(window, upload_id), source ? L"Compilar y cargar firmware" : L"Cargar sistema operativo o firmware");
    EnableWindow(GetDlgItem(window, compile_id), source && !panel.busy);
    EnableWindow(GetDlgItem(window, upload_id), panel.input.kind != FirmwareKind::invalid &&
                                                 !selected_port().empty() && !panel.busy);
    EnableWindow(GetDlgItem(window, open_id), !panel.busy && !selected_port().empty());
    std::error_code demo_error;
    EnableWindow(GetDlgItem(window, bundled_id), !panel.busy &&
                 std::filesystem::is_regular_file(panel.package / L"lineos.hex", demo_error));
    for (int id : {port_list_id, folder_id, select_file_id}) {
        EnableWindow(GetDlgItem(window, id), !panel.busy);
    }
}

void select_firmware(HWND window, const std::filesystem::path &path)
{
    try {
        auto input = identify_firmware(path);
        if (input.kind == FirmwareKind::invalid) {
            panel.input = {};
            SetWindowTextW(panel.filename, L"Sin archivo");
            SetWindowTextW(panel.status, L"Elige un .hex, un .ino o una carpeta con un sketch.");
            refresh_actions(window);
            return;
        }
        panel.input = std::move(input);
        const auto label = panel.input.path.filename().wstring() +
            (panel.input.kind == FirmwareKind::image ? L"   |   Listo para cargar" : L"   |   Código fuente");
        SetWindowTextW(panel.filename, label.c_str());
        SetWindowTextW(panel.status, L"");
        refresh_actions(window);
    } catch (const std::exception &) {
        SetWindowTextW(panel.status, L"No se pudo leer esa ubicación.");
    }
}

void choose_firmware(HWND owner)
{
    wchar_t path[32768]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = owner;
    dialog.lpstrTitle = L"Selecciona el firmware o sketch";
    dialog.lpstrFilter = L"Firmware y sketch (*.hex;*.ino)\0*.hex;*.ino\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = ARRAYSIZE(path);
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog)) select_firmware(owner, path);
}

void work_on_firmware(HWND window, WPARAM action)
{
    if (panel.busy) return;
    if (action == upload_id) {
        const auto closing = closing_canvas.lock();
        if (viewer.window || (closing && !closing->serial_closed.load())) {
            SetWindowTextW(panel.status, L"Cierra el visor de gráficos para liberar el puerto antes de cargar.");
            return;
        }
    }
    const auto input = panel.input;
    const auto port = selected_port();
    if (action != prepare_action && (input.kind == FirmwareKind::invalid || (action == upload_id && port.empty()))) {
        SetWindowTextW(panel.status, L"Selecciona un archivo y el puerto del Arduino.");
        return;
    }

    panel.busy = true;
    SetWindowTextW(panel.log, L"");
    SetWindowTextW(panel.status, action == prepare_action ? L"Preparando las herramientas de Arduino..."
                                                         : L"Operación en curso...");
    refresh_actions(window);
    try {
        std::thread([window, input, port, action] {
            auto result = std::make_unique<FirmwareWorkResult>();
            const auto log = [window, &result](std::wstring text) {
                if (text.find(L"can't set com-state") != std::wstring::npos) {
                    result->serial_config_failed = true;
                }
                auto copy = std::make_unique<std::wstring>(std::move(text));
                if (PostMessageW(window, upload_log_message, 0, reinterpret_cast<LPARAM>(copy.get()))) {
                    copy.release();
                }
            };
            try {
                result->success = action == prepare_action ? prepare_arduino_tools(log) :
                    program_uno(input, port, action == upload_id, result->compiled, log);
            } catch (const std::exception &) {
                log(L"Windows no pudo completar la operación. Comprueba el acceso a los archivos.\r\n");
            }
            if (PostMessageW(window, upload_done_message, action, reinterpret_cast<LPARAM>(result.get()))) {
                result.release();
            }
        }).detach();
    } catch (const std::exception &) {
        panel.busy = false;
        refresh_actions(window);
        SetWindowTextW(panel.status, L"No se pudo iniciar la operación.");
    }
}

void choose_project_folder(HWND owner)
{
    BROWSEINFOW dialog{};
    dialog.hwndOwner = owner;
    dialog.lpszTitle = L"Elige la carpeta del proyecto";
    dialog.ulFlags = BIF_RETURNONLYFSDIRS;
    const auto item = SHBrowseForFolderW(&dialog);
    if (!item) return;
    wchar_t path[MAX_PATH]{};
    const bool has_path = SHGetPathFromIDListW(item, path);
    CoTaskMemFree(item);
    if (has_path) select_firmware(owner, path);
    else message(owner, L"No se pudo leer la ruta de la carpeta.");
}

struct Inspector {
    HWND window = nullptr;
    HWND text = nullptr;
    std::filesystem::path path;
};

Inspector inspector;

enum { report_id = 201, disassemble_id = 202 };

void show_inspector_view(bool disassemble)
{
    try {
        const auto report = disassemble ? disassemble_avr(inspector.path) : inspect_firmware(inspector.path);
        SetWindowTextW(inspector.text, report.c_str());
    } catch (const std::exception &) {
        SetWindowTextW(inspector.text, L"No se pudo preparar la vista del archivo.");
    }
}

LRESULT CALLBACK inspector_proc(HWND window, UINT event, WPARAM wparam, LPARAM lparam)
{
    switch (event) {
    case WM_CREATE: {
        control(window, L"BUTTON", L"Mapa y bits", BS_PUSHBUTTON, 12, 12, 125, 28, report_id);
        control(window, L"BUTTON", L"Desensamblar AVR5", BS_PUSHBUTTON, 148, 12, 167, 28, disassemble_id);
        inspector.text = control(window, L"EDIT", L"",
            WS_BORDER | WS_VSCROLL | WS_HSCROLL | ES_READONLY | ES_MULTILINE | ES_AUTOHSCROLL,
            12, 49, 600, 320, 0);
        SendMessageW(inspector.text, WM_SETFONT,
            reinterpret_cast<WPARAM>(GetStockObject(ANSI_FIXED_FONT)), TRUE);
        show_inspector_view(false);
        return 0;
    }
    case WM_SIZE:
        if (inspector.text && wparam != SIZE_MINIMIZED) {
            MoveWindow(inspector.text, 12, 49, std::max(1, int(LOWORD(lparam)) - 24),
                       std::max(1, int(HIWORD(lparam)) - 61), TRUE);
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wparam) == report_id || LOWORD(wparam) == disassemble_id) {
            show_inspector_view(LOWORD(wparam) == disassemble_id);
        }
        return 0;
    case WM_DESTROY:
        inspector = {};
        return 0;
    default: return DefWindowProcW(window, event, wparam, lparam);
    }
}

void inspect_image(HWND owner)
{
    wchar_t path[32768]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = owner;
    dialog.lpstrTitle = L"Elige una imagen de firmware";
    dialog.lpstrFilter = L"Imágenes de firmware (*.hex;*.elf;*.bin;*.rom)\0*.hex;*.elf;*.bin;*.rom\0"
                         L"Todos los archivos (*.*)\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = ARRAYSIZE(path);
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return;
    if (inspector.window) DestroyWindow(inspector.window);
    inspector.path = path;
    const auto title = L"Inspección de firmware  |  " + inspector.path.filename().wstring();
    inspector.window = CreateWindowExW(0, L"LineInspector", title.c_str(), WS_OVERLAPPEDWINDOW,
                                        CW_USEDEFAULT, CW_USEDEFAULT, 765, 540, owner, nullptr,
                                        GetModuleHandleW(nullptr), nullptr);
    if (!inspector.window) {
        message(owner, L"No se pudo abrir el inspector de firmware.");
        return;
    }
    ShowWindow(inspector.window, SW_SHOW);
}

LRESULT CALLBACK launcher_proc(HWND window, UINT event, WPARAM wparam, LPARAM lparam)
{
    switch (event) {
    case WM_CREATE: {
        const HWND brand = control(window, L"STATIC", L"", SS_ICON | SS_CENTERIMAGE,
                                  18, 10, 48, 48, 0);
        const auto icon = LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(icon_id),
                                     IMAGE_ICON, 48, 48, LR_SHARED);
        SendMessageW(brand, STM_SETIMAGE, IMAGE_ICON, reinterpret_cast<LPARAM>(icon));
        control(window, L"STATIC", L"Vision Interactive  |  Galan INDS", 0,
                77, 12, 372, 20, 0);
        control(window, L"STATIC", L"1. Elige el Arduino Uno conectado por USB", 0, 77, 34, 475, 20, 0);
        viewer.ports = control(window, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | WS_TABSTOP |
                               LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, 18, 64, 560, 67, port_list_id);
        control(window, L"BUTTON", L"Actualizar puertos", BS_PUSHBUTTON, 590, 64, 153, 30, refresh_id);

        control(window, L"STATIC", L"2. Selecciona el firmware o el código fuente", 0, 18, 147, 600, 20, 0);
        control(window, L"BUTTON", L"Arrastra un .hex, un .ino o una carpeta de proyecto aquí\r\n"
                L"También puedes hacer clic para buscar un archivo", BS_PUSHBUTTON | BS_MULTILINE | WS_TABSTOP,
                18, 171, 725, 64, select_file_id);
        panel.filename = control(window, L"STATIC", L"Sin archivo", SS_PATHELLIPSIS, 18, 244, 725, 20, 0);
        control(window, L"BUTTON", L"Ejemplo: Line OS", BS_PUSHBUTTON, 18, 270, 168, 27, bundled_id);
        control(window, L"BUTTON", L"Elegir carpeta...", BS_PUSHBUTTON, 194, 270, 175, 27, folder_id);

        control(window, L"STATIC", L"3. Carga el sistema operativo o firmware", 0, 18, 315, 660, 20, 0);
        control(window, L"BUTTON", L"Cargar sistema operativo o firmware", BS_DEFPUSHBUTTON | WS_TABSTOP, 18, 341, 300, 35, upload_id);
        control(window, L"BUTTON", L"Solo compilar", BS_PUSHBUTTON | WS_TABSTOP, 326, 341, 133, 35, compile_id);
        control(window, L"BUTTON", L"Abrir visor", BS_PUSHBUTTON | WS_TABSTOP, 467, 341, 157, 35, open_id);

        panel.status = control(window, L"STATIC", L"", 0, 18, 387, 725, 22, 0);
        panel.log = control(window, L"EDIT", L"", WS_BORDER | WS_VSCROLL | ES_READONLY |
                            ES_MULTILINE | ES_AUTOVSCROLL, 18, 416, 725, 122, 0);
        SendMessageW(panel.log, EM_SETLIMITTEXT, 65536, 0);
        control(window, L"BUTTON", L"Inspeccionar imagen...", BS_PUSHBUTTON, 18, 549, 166, 27, inspect_id);

        panel.package = application_folder();
        DragAcceptFiles(window, TRUE);
        refresh_ports(window);
        refresh_actions(window);
        return 0;
    }
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(wparam);
        if (!panel.busy && DragQueryFileW(drop, UINT_MAX, nullptr, 0) == 1) {
            const UINT length = DragQueryFileW(drop, 0, nullptr, 0);
            std::wstring path(size_t(length) + 1, L'\0');
            if (length && DragQueryFileW(drop, 0, path.data(), length + 1) == length) {
                path.resize(length);
                select_firmware(window, path);
            }
        } else if (!panel.busy) {
            SetWindowTextW(panel.status, L"Arrastra un solo archivo o carpeta.");
        }
        DragFinish(drop);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case refresh_id: refresh_ports(window); refresh_actions(window); break;
        case select_file_id: if (!panel.busy) choose_firmware(window); break;
        case bundled_id: if (!panel.busy) select_firmware(window, panel.package / L"lineos.hex"); break;
        case folder_id: if (!panel.busy) choose_project_folder(window); break;
        case compile_id: case upload_id: work_on_firmware(window, LOWORD(wparam)); break;
        case inspect_id: inspect_image(window); break;
        case open_id: if (!panel.busy) open_selected(window); break;
        case port_list_id: {
            const LRESULT index = SendMessageW(viewer.ports, LB_GETCURSEL, 0, 0);
            if (!panel.busy && index >= 0 && static_cast<size_t>(index) < viewer.devices.size()) {
                viewer.preferred_port = viewer.devices[static_cast<size_t>(index)];
                if (viewer.port_missing) {
                    viewer.port_missing = false;
                    SetWindowTextW(panel.status, L"Puerto seleccionado. Ya puedes volver a intentar la carga.");
                }
            }
            refresh_actions(window);
            if (!panel.busy && HIWORD(wparam) == LBN_DBLCLK) open_selected(window);
            break;
        }
        }
        return 0;
    case upload_log_message: {
        const std::unique_ptr<std::wstring> line(reinterpret_cast<std::wstring *>(lparam));
        SendMessageW(panel.log, EM_SETREADONLY, FALSE, 0);
        if (GetWindowTextLengthW(panel.log) > 50000) {
            SendMessageW(panel.log, EM_SETSEL, 0, 30000);
            SendMessageW(panel.log, EM_REPLACESEL, FALSE, 0);
        }
        SendMessageW(panel.log, EM_SETSEL, WPARAM(-1), LPARAM(-1));
        SendMessageW(panel.log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line->c_str()));
        SendMessageW(panel.log, EM_SCROLLCARET, 0, 0);
        SendMessageW(panel.log, EM_SETREADONLY, TRUE, 0);
        return 0;
    }
    case upload_done_message: {
        const std::unique_ptr<FirmwareWorkResult> result(reinterpret_cast<FirmwareWorkResult *>(lparam));
        panel.busy = false;
        if (!result->compiled.empty()) select_firmware(window, result->compiled);
        refresh_actions(window);
        const wchar_t *summary = L"No se completó. Revisa el detalle de la operación.";
        if (result->serial_config_failed) {
            summary = L"Windows no pudo configurar el puerto USB. Reconecta el Uno antes de reintentar.";
        } else if (result->success) {
            summary = wparam == prepare_action ? L"Herramientas de Arduino listas." :
                      wparam == upload_id ? L"Firmware cargado y verificado. Usa el visor si el firmware implementa Line Graphics." :
                                           L"Firmware compilado. Ya puedes cargar la imagen resultante.";
        }
        SetWindowTextW(panel.status, summary);
        if (wparam == upload_id && !result->success) refresh_ports(window);
        return 0;
    }
    case ports_ready_message: {
        const std::unique_ptr<std::vector<Port>> ports(reinterpret_cast<std::vector<Port> *>(lparam));
        viewer.enumerating = false;
        apply_ports(std::move(*ports));
        refresh_actions(window);
        if (!panel.busy) {
            const bool missing = selected_port().empty() && !viewer.preferred_port.name.empty();
            if (missing) {
                const auto status = viewer.preferred_port.name + L" ya no aparece. Reconecta el Uno y actualiza los puertos.";
                SetWindowTextW(panel.status, status.c_str());
            } else if (viewer.port_missing) {
                SetWindowTextW(panel.status, L"El puerto volvió a aparecer. Ya puedes reintentar la carga.");
            }
            viewer.port_missing = missing;
        }
        if (viewer.refresh_pending) {
            viewer.refresh_pending = false;
            refresh_ports(window);
        }
        return 0;
    }
    case WM_DEVICECHANGE:
        if (wparam != DBT_DEVNODES_CHANGED && wparam != DBT_DEVICEARRIVAL && wparam != DBT_DEVICEREMOVECOMPLETE) return 0;
        refresh_ports(window);
        refresh_actions(window);
        return 0;
    case WM_CLOSE:
        if (panel.busy) {
            message(window, L"Espera a que termine la operación antes de cerrar.");
            return 0;
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(window, event, wparam, lparam);
    }
    return DefWindowProcW(window, event, wparam, lparam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int show)
{
    SetProcessDPIAware();
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, viewer.factory.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown **>(viewer.write_factory.GetAddressOf()))) ||
        FAILED(viewer.write_factory->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10, L"es", &viewer.font))) {
        message(nullptr, L"No se pudo iniciar Direct2D y DirectWrite.");
        return 1;
    }
    viewer.font->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    WNDCLASSW window_class{};
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(icon_id));
    window_class.lpszClassName = L"LineCanvas";
    window_class.lpfnWndProc = canvas_proc;
    if (!RegisterClassW(&window_class)) return 1;
    window_class.lpszClassName = L"LineLauncher";
    window_class.lpfnWndProc = launcher_proc;
    window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    if (!RegisterClassW(&window_class)) return 1;
    window_class.lpszClassName = L"LineInspector";
    window_class.lpfnWndProc = inspector_proc;
    if (!RegisterClassW(&window_class)) return 1;

    viewer.launcher = CreateWindowExW(0, L"LineLauncher", product,
                                     WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                     CW_USEDEFAULT, CW_USEDEFAULT, 780, 631, nullptr, nullptr, instance, nullptr);
    if (!viewer.launcher) return 1;
    ShowWindow(viewer.launcher, show);
    if (wcscmp(args, L"--prepare") == 0) work_on_firmware(viewer.launcher, prepare_action);

    MSG event{};
    int result;
    while ((result = GetMessageW(&event, nullptr, 0, 0)) > 0) {
        TranslateMessage(&event);
        DispatchMessageW(&event);
    }
    return result < 0 ? 1 : static_cast<int>(event.wParam);
}
