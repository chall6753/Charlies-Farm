/**
 * @file outlet_map.h
 * @brief Shared confirmed outlet-to-Uno map. No hardware or appliance policy.
 * Physical outlets are 1-based. Electrical levels are 0/1, independent of Arduino.
 * Outlet 2 uses NC: coil power is required to keep its load OFF.
 */
#pragma once
#include <stdint.h>
namespace farm {
struct Outlet { uint8_t pin; uint8_t onLevel; };
constexpr Outlet outlets[] = {{11, 0}, {8, 1}, {10, 0}, {9, 0}};
constexpr uint8_t outletCount = 4;
inline uint8_t offLevel(const Outlet &outlet) { return outlet.onLevel ? 0 : 1; }
/// Invalid physical outlet numbers cannot become arbitrary GPIO writes.
inline uint8_t outletMask(uint8_t outlet) {
    return outlet >= 1 && outlet <= outletCount ? static_cast<uint8_t>(1U << (outlet - 1)) : 0;
}
inline bool singleOutlet(uint8_t mask) {
    return mask && mask <= 8 && (mask & (mask - 1)) == 0;
}
} // namespace farm
