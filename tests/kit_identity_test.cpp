#include "../include/kit_identity.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace KitIdentity;
    assert(replaceStored(1051, 1014));
    assert(replaceStored(1051, 0));
    assert(!replaceStored(1051, 1051));
    assert(!replaceStored(0, 1051)); // generic OTA
    assert(replaceStored(1000, 1051)); // personalized kit 1000
    assert(!allowPortal(1051, 1051, 1014, true, true, true, false));
    assert(allowPortal(1051, 1051, 1051, false, false, false, false));
    assert(!allowPortal(0, 1014, 1051, true, false, false, false));
    assert(!allowPortal(0, 1014, 1051, true, true, false, false));
    assert(!allowPortal(0, 1014, 1051, false, true, true, false));
    assert(allowPortal(0, 1014, 1051, true, true, true, false));
    assert(allowPortal(0, 1014, 1051, true, false, false, true));
    puts("Kit identity tests passed");
}
