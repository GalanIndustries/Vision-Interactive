#include "ports.h"

#include <cassert>

int main()
{
    const Port builtin{L"COM1", L"Puerto de comunicaciones", L"ACPI\\UART", false};
    const Port bluetooth{L"COM3", L"Bluetooth", L"BTH\\SERIAL", false};
    const Port uno{L"COM5", L"Arduino Uno", L"USB\\UNO-1", true};
    const Port moved{L"COM6", L"Arduino Uno", uno.instance, true};
    const Port other{L"COM5", L"Arduino Uno", L"USB\\UNO-2", true};

    assert(matching_port({builtin, bluetooth, uno}, {}) == 2);
    assert(matching_port({builtin, bluetooth}, {}) == -1);
    assert(matching_port({builtin, bluetooth}, uno) == -1);
    assert(matching_port({builtin, other}, uno) == -1);
    assert(matching_port({builtin, other, moved}, uno) == 2);
    assert(matching_port({builtin, bluetooth}, bluetooth) == 1);
    assert(matching_port({uno}, {L"COM5", L"", L"", false}) == 0);
}
