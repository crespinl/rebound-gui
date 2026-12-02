#include "core/Units.hpp"

#include <algorithm>

namespace rgui
{

UnitInfo const& unitInfo(UnitSystem system)
{
    auto const it = std::ranges::find(unitSystems, system, &UnitInfo::system);
    return it != unitSystems.end() ? *it : unitSystems.front();
}

} // namespace rgui
