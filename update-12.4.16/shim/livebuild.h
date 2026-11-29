// Which Live binary this process is: the shim's address-based fixes are made
// for exact builds and choose their addresses (or stay off) by this.
#pragma once
#include <cstdint>

enum class LiveBuild { Unknown, Live12_4_7, Live11_3_43, Live12_4_16 };

// From the GNU build ID of the main program (its PT_NOTE), read once.
LiveBuild liveBuild();

// Live 12 (12.4.7 or 12.4.16): the builds whose fixes share one code path.
inline bool live12()
{
    return liveBuild() == LiveBuild::Live12_4_7 || liveBuild() == LiveBuild::Live12_4_16;
}

// The address for the running build: a12 on Live 12.4.7, a11 on Live 11.3.43,
// a1216 on Live 12.4.16, 0 (feature off) otherwise or when that build has no
// such address.
inline uintptr_t liveAddress(uintptr_t a12, uintptr_t a11, uintptr_t a1216)
{
    switch (liveBuild()) {
    case LiveBuild::Live12_4_7: return a12;
    case LiveBuild::Live11_3_43: return a11;
    case LiveBuild::Live12_4_16: return a1216;
    default: return 0;
    }
}

// The 12.4.7 or 12.4.16 value of a Live 12 constant.
template <typename T> inline T live12Pick(T a1247, T a12416)
{
    return liveBuild() == LiveBuild::Live12_4_16 ? a12416 : a1247;
}
