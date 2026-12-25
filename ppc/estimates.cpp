// What the Gekko's reciprocal estimates give: straight lines, one per 32nd of the input range. Fitted to Dolphin's
// answers for every distinct input (as tools/dolphin_semantics.py asks them), all of which they reproduce.
#include "ppc_sem.h"

extern "C" {

// The mantissa's top 5 bits choose the line; result: 23-bit mantissa.
const PPCEstimate ppc_fres_table[32] = {
    {0x7FF800, 993}, {0x783800, 935}, {0x70EA00, 881}, {0x6A0800, 832}, {0x638800, 787}, {0x5D6200, 746},
    {0x579000, 708}, {0x520800, 672}, {0x4CC800, 639}, {0x47CA00, 609}, {0x430800, 581}, {0x3E8000, 554},
    {0x3A2C00, 530}, {0x360800, 507}, {0x321400, 485}, {0x2E4A00, 465}, {0x2AA800, 446}, {0x272C00, 428},
    {0x23D600, 411}, {0x209E00, 395}, {0x1D8800, 380}, {0x1A9000, 366}, {0x17AE00, 347}, {0x14F800, 347},
    {0x124400, 323}, {0xFBE00, 323}, {0xD3800, 301}, {0xADE00, 301}, {0x88400, 282}, {0x65000, 282},
    {0x41C00, 264}, {0x20C00, 262}};

// The exponent's low bit (inverted) and the mantissa's top 4 bits choose the line; result: 26-bit mantissa.
const PPCEstimate ppc_frsqrte_table[32] = {
    {0x3FFA000, 1956}, {0x3C29000, 1792}, {0x38AA000, 1648}, {0x3572000, 1522}, {0x3279000, 1412}, {0x2FB7000, 1316},
    {0x2D26000, 1228}, {0x2AC0000, 1150}, {0x2881000, 1082}, {0x2665000, 1018}, {0x2468000, 962}, {0x2287000, 910},
    {0x20C1000, 862}, {0x1F12000, 818}, {0x1D79000, 778}, {0x1BF4000, 742}, {0x1A7E800, 1384}, {0x17CB800, 1267},
    {0x1552800, 1165}, {0x130C000, 1077}, {0x10F2000, 999}, {0xEFF000, 930}, {0xD2E000, 869}, {0xB7C000, 814},
    {0x9E5000, 764}, {0x867000, 720}, {0x6FF000, 680}, {0x5AB800, 643}, {0x46A000, 609}, {0x339800, 579},
    {0x218800, 550}, {0x105800, 523}};

}  // extern "C"
