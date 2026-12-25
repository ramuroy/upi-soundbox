#!/usr/bin/env python3
"""Order data for every part of the main board: value, maker, part number, datasheet file, symbol and footprint.

Typed by hand from ../../design/parts.md and the datasheets on purpose: sb_check.py reads parts.md itself and compares, so
a slip on either side is found.
"""

from __future__ import annotations

from dataclasses import dataclass

R0603, R1206 = "R_0603_1608Metric", "R_1206_3216Metric"
KOA, KOA_DS = "KOA Speer", "koa-RK73-RT.pdf"
SUS, SUS_DS = "Susumu", "susumu-RG-catalog-partition01.pdf"
MUR = "Murata"


@dataclass(frozen=True)
class Part:
    value: str        # shown on the sheet
    maker: str
    mpn: str
    datasheet: str    # file in ../../datasheets/
    symbol: str
    footprint: str    # "" = not on the board
    note: str = ""    # bought with it


def _r(value: str, mpn: str, maker: str = KOA, ds: str = KOA_DS, fp: str = R0603) -> Part:
    return Part(value, maker, mpn, ds, "R", fp)


KINDS: dict[str, Part] = {
    "U1": Part("ESP32-S3-WROOM-1-N16", "Espressif", "ESP32-S3-WROOM-1-N16", "espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf",
               "ESP32-S3-WROOM-1-N16", "ESP32-S3-WROOM-1"),
    "U2": Part("TPS25974LRPWR", "Texas Instruments", "TPS25974LRPWR", "ti-TPS2597-SLVSGG5D.pdf", "TPS25974LRPWR", "TI_RPW0010A_VQFN-HR-10_2x2mm"),
    "U3": Part("TPS629210DRLR", "Texas Instruments", "TPS629210DRLR", "ti-TPS629210-SLVSGE0B.pdf", "TPS629210DRLR", "TI_DRL0008A_SOT-5X3-8"),
    "U4": Part("TLV809EA29DBZR", "Texas Instruments", "TLV809EA29DBZR", "ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf", "TLV809EA29DBZR", "TI_DBZ0003A_SOT-23-3"),
    "U5": Part("MAX98357AETE+T", "Analog Devices", "MAX98357AETE+T", "adi-MAX98357A-MAX98357B-rev16.pdf", "MAX98357AETE+T",
               "ADI_T1633+4_TQFN-16_3x3mm_EP1.23mm"),
    "ESD": Part("TPD4E05U06DQAR", "Texas Instruments", "TPD4E05U06DQAR", "ti-TPDxE05U06-SLVSBO7O.pdf", "TPD4E05U06DQAR", "TI_DQA0010A_USON-10_1x2.5mm"),
    "Q1": Part("AO3400A", "Alpha & Omega Semiconductor", "AO3400A", "aos-AO3400A-rev3.1.pdf", "AO3400A", "AOS_SOT23_PO-00001"),
    "D1": Part("APT1608SURCK red", "Kingbright", "APT1608SURCK", "kingbright-APT1608SURCK-V22A.pdf", "LED", "LED_Kingbright_APT1608_0603"),
    "L1": Part("2.2 µH 20 %", MUR, "DFE252012F-2R2M=P2", "murata-DFE252012F-spec-JETE243A-0017D-01.pdf", "L", "L_Murata_DFE252012F_2.5x2.0mm"),
    "J1": Part("USB4105-GF-A", "GCT", "USB4105-GF-A", "gct-USB4105-drawing-revB4.pdf", "USB4105-GF-A",
               "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal"),
    "J2": Part("54132-4062", "Molex", "54132-4062", "molex-54132-4062-SD-54132-064-revG.pdf", "54132-4062",
               "Molex_54132-4062_1x40_P0.5mm_BottomContact"),
    "J3": Part("B2B-XH-A", "JST", "B2B-XH-A(LF)(SN)", "jst-XH-catalog-eXH-2025-07.pdf", "Conn_01x02", "JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
               "XHP-2, 2 × SXH-001T-P0.6"),
    "DS1": Part("NHD-2.8-240320AF-CSXP-F", "Newhaven Display", "NHD-2.8-240320AF-CSXP-F", "newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf",
                "OffBoardPart", "", "Rev1B only"),
    "LS1": Part("FRS 7 - 8 OHM", "Visaton", "FRS 7 - 8 OHM", "visaton-FRS-7-2011-2012.pdf", "Speaker", "", "article 2012"),
    "SW": Part("B3W-4150", "Omron/Aratas", "B3W-4150", "aratas-omron-B3W-A075-E1-08.pdf", "B3W-4150", "Omron_B3W-4150_12x12mm"),
    # capacitors
    "C4u7": Part("4.7 µF 50 V X7R", MUR, "GCJ32ER71H475KA12L", "murata-GCJ32ER71H475KA12-02B.pdf", "C", "C_Murata_GCJ_1210"),
    "C10u": Part("10 µF 16 V X7R", MUR, "GCJ31CR71C106KA15K", "murata-GCJ31CR71C106KA15-02B.pdf", "C", "C_Murata_GCJ_1206"),
    "C22u": Part("22 µF 25 V X7S", MUR, "GCJ32EC71E226KE02L", "murata-GCJ32EC71E226KE02-01A.pdf", "C", "C_Murata_GCJ_1210"),
    "C100n": Part("0.1 µF 100 V X7R", MUR, "GCJ188R72A104KA01D", "murata-GCJ188R72A104KA01-02B.pdf", "C", "C_Murata_GCJ_0603"),
    "C4n7": Part("4.7 nF 50 V X7R", MUR, "GCJ188R71H472KA01D", "murata-GCJ188R71H472KA01-02D.pdf", "C", "C_Murata_GCJ_0603"),
    "C10n": Part("10 nF 50 V X7R", MUR, "GCJ188R71H103KA01D", "murata-GCJ188R71H103KA01-02D.pdf", "C", "C_Murata_GCJ_0603"),
    # resistors
    "5.1k": _r("5.1 kΩ 1 %", "RK73H1JRTTD5101F"),
    "3.32k": _r("3.32 kΩ 1 %", "RK73H1JRTTD3321F"),
    "499k": _r("499 kΩ 1 %", "RK73H1JRTTD4993F"),
    "200k": _r("200 kΩ 1 %", "RK73H1JRTTD2003F"),
    "100k": _r("100 kΩ 1 %", "RK73H1JRTTD1003F"),
    "1.02k": _r("1.02 kΩ 1 %", "RK73H1JRTTD1021F"),
    "22R": _r("22 Ω 1 %", "RK73H1JRTTD22R0F"),
    "49R9": _r("49.9 Ω 1 %", "RK73H1JRTTD49R9F"),
    "2.2k": _r("2.2 kΩ 1 %", "RK73H1JRTTD2201F"),
    "130R": _r("130 Ω 1 % 0.25 W", "RK73H2BTTD1300F", ds="koa-RK73H.pdf", fp=R1206),
    "2R7": _r("2.7 Ω 5 % 1 W pulse", "SG73P2BTTD2R7J", ds="koa-SG73P.pdf", fp=R1206),
    "43.2k": _r("43.2 kΩ 0.1 %", "RG1608P-4322-B-T5", SUS, SUS_DS),
    "11.5k": _r("11.5 kΩ 0.1 %", "RG1608P-1152-B-T5", SUS, SUS_DS),
    "10.0k": _r("10.0 kΩ 0.1 %", "RG1608P-103-B-T5", SUS, SUS_DS),
}

# Key legends and key top colours, SW1 to SW16 row by row, as the keys are seen from the front (firmware KEY_MAP in
# firmware/components/keypad/src/sb_keypad.c; colours from docs/research/hardware-components.md).
KEYS = ["1", "2", "3", "CLEAR", "4", "5", "6", "CANCEL", "7", "8", "9", "MENU", ".", "0", "REPEAT", "ENTER"]
KEY_TOP = {"CLEAR": "B32-1330 yellow", "CANCEL": "B32-1380 red", "ENTER": "B32-1350 green"}
KEY_TOP_DEFAULT = "B32-1310 black"
