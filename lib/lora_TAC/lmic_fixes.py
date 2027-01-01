"""Compile corrected LMIC 4.1.1 sources without editing the dependency cache."""
from pathlib import Path

Import("env")


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise RuntimeError(f"Review TAC workaround for changed LMIC source near {old!r}")
    return text.replace(old, new)


def corrected_source(build, node):
    src = Path(node.srcnode().get_abspath())
    text = src.read_text(encoding="utf-8")
    header = "#include <lmic/lmic_bandplan.h>"
    if build["PIOENV"] == "KR":
        # The EU-like reset hook is empty. Call LMIC's own KR LBT setup
        # after each reset, including resets initiated inside the MAC.
        header += """
void LMICkr920_init(void);
#undef LMICbandplan_resetDefaultChannels
#define LMICbandplan_resetDefaultChannels() LMICkr920_init()"""
    elif src.name == "lmic_au915.c":
        # maxFrameLen selects dwell0 when the bit is set. Only invert this
        # table selection, leaving the timing logic in updateTx unchanged.
        text = replace_once(text, "if (LMICau915_getUplinkDwellBit()) {",
                            "if (!LMICau915_getUplinkDwellBit()) {")
    else:
        # DR0/1 have no legal frames with dwell enabled. Keep ADR and
        # confirmed retransmissions from dropping into an unusable rate.
        header += """
#undef LMICbandplan_isDataRateFeasible
#define LMICbandplan_isDataRateFeasible(dr) (LMICuslike_isDataRateFeasible(dr) && LMICau915_maxFrameLen(dr) != 0)"""
        text = replace_once(text, "adjustedDR = decDR(LMIC.datarate);",
                            """adjustedDR = decDR(LMIC.datarate);
                if (!LMICbandplan_isDataRateFeasible(adjustedDR))
                    adjustedDR = LMIC.datarate;""")
        text = replace_once(text, "LMIC.txParam = txParam;",
                            """LMIC.txParam = txParam;
            if (LMIC.datarate < LORAWAN_DR2 && !LMICau915_maxFrameLen(LMIC.datarate))
                setDrTxpow(DRCHG_NWKCMD, LORAWAN_DR2, KEEP_TXPOW);""")

    text = replace_once(text, '#include "lmic_bandplan.h"', header)
    out = build.File("$BUILD_DIR/tac_lmic/" + src.name)
    target = Path(out.get_abspath())
    target.parent.mkdir(parents=True, exist_ok=True)
    if not target.exists() or target.read_text(encoding="utf-8") != text:
        target.write_text(text, encoding="utf-8")
    return out


if env["PIOENV"] in ("AU", "KR"):
    env.AddBuildMiddleware(corrected_source, "*/lmic/lmic.c")
if env["PIOENV"] == "AU":
    env.AddBuildMiddleware(corrected_source, "*/lmic/lmic_au915.c")
