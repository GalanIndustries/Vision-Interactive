#ifndef LINE_VISION_PORTS_H
#define LINE_VISION_PORTS_H

#include <algorithm>
#include <string>
#include <vector>

struct Port {
    std::wstring name;
    std::wstring label;
    std::wstring instance;
    bool uno = false;
};

inline int matching_port(const std::vector<Port> &ports, const Port &preferred)
{
    const auto match = std::find_if(ports.begin(), ports.end(), [&preferred](const Port &port) {
        if (!preferred.instance.empty()) return port.instance == preferred.instance;
        if (!preferred.name.empty()) return port.name == preferred.name;
        return port.uno;
    });
    return match == ports.end() ? -1 : static_cast<int>(match - ports.begin());
}

#endif
