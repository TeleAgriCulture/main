#pragma once

// Only flash_board.py personalizes an image. Generic updates and manual
// builds use the identity configured in the portal, even for kit 1000.
namespace KitIdentity {
#ifdef TAC_PROVISIONED_ID
constexpr int provisioned = TAC_PROVISIONED_ID;
#else
constexpr int provisioned = 0;
#endif

inline bool replaceStored(int target, int stored) {
    return target != 0 && target != stored;
}

inline bool allowPortal(int target, int current, int requested,
                        bool newApi, bool newDev, bool newKey, bool noLora) {
    if (requested == current) return true;
    if (target || requested < 1000 || requested > 1999) return false;
    return newApi && (noLora || (newDev && newKey));
}
}
