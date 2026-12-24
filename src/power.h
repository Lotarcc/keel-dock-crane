// Is there current? The game's buildings have a named main switch each, filled while its outlet gets electricity, and
// every room waits for it: Requirements=(("Central_Warehouse_Alpha_Main_A", 1.000000)).
#pragma once
#include <string>
#include <string_view>

namespace power {
// Does a room wait for this one switch and nothing else? Rooms with a light switch of their own name two.
inline bool waits_only_for(std::string_view requirements, std::string_view name) {
    std::string start = "Requirements=((\"" + std::string(name) + "\",";
    auto i = requirements.find(start);
    if (i == requirements.npos || requirements.find("Requirements=((", i + start.size()) != requirements.npos)
        return false;
    auto end = requirements.find(')', i);
    return end != requirements.npos && end + 1 < requirements.size() && requirements[end + 1] == ')';
}
} // namespace power
