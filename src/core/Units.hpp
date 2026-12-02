#pragma once

#include <array>
#include <string_view>

namespace rgui
{

// REBOUND itself is unit-less: only the value of G matters. A unit system is a
// convenient way to pick G and to label quantities in the interface.
enum class UnitSystem
{
    Code,       // G = 1, dimensionless
    AuYearMsun, // G = 4 pi^2
    AuDayMsun,  // G = k^2 (Gaussian gravitational constant)
    SI,         // G = 6.674e-11
    Custom,     // user given G
};

struct UnitInfo
{
    UnitSystem system;
    std::string_view name;
    std::string_view length;
    std::string_view time;
    std::string_view mass;
    double G;
};

inline constexpr std::array unitSystems {
    UnitInfo { UnitSystem::Code, "Code units (G = 1)", "", "", "", 1.0 },
    UnitInfo { UnitSystem::AuYearMsun, "AU, yr, Msun", "AU", "yr", "Msun", 0.01720209895 * 0.01720209895 * 365.25 * 365.25 },
    UnitInfo { UnitSystem::AuDayMsun, "AU, day, Msun", "AU", "day", "Msun", 0.01720209895 * 0.01720209895 },
    UnitInfo { UnitSystem::SI, "SI (m, s, kg)", "m", "s", "kg", 6.67430e-11 },
    UnitInfo { UnitSystem::Custom, "Custom G", "", "", "", 1.0 },
};

UnitInfo const& unitInfo(UnitSystem system);

} // namespace rgui
