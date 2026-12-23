#include "nk.h"

/* AArch64 encoders used by the patch and hook layers. */

uint32_t nk_arm64_br(uint32_t rn)
{
    return 0xD61F0000u | ((rn & 0x1F) << 5);
}

/* LDR Xt, <label>  (PC-relative literal load) */
uint32_t nk_arm64_ldr_lit(uint32_t rt, int64_t byte_off)
{
    int64_t imm = byte_off / 4;
    return 0x58000000u | (((uint32_t)(imm & 0x7FFFF) << 5)) | (rt & 0x1F);
}

uint32_t nk_arm64_movz(uint32_t rd, uint16_t imm16, int shift)
{
    return 0xD2800000u | ((uint32_t)((shift / 16) & 3) << 21) | ((uint32_t)imm16 << 5) | (rd & 0x1F);
}

uint32_t nk_arm64_movk(uint32_t rd, uint16_t imm16, int shift)
{
    return 0xF2800000u | ((uint32_t)((shift / 16) & 3) << 21) | ((uint32_t)imm16 << 5) | (rd & 0x1F);
}

/* build a full 64-bit constant in rd, 1..4 instructions, returns count */
int nk_arm64_mov_imm(uint64_t value, uint32_t rd, uint32_t out[4])
{
    int n = 0;
    out[n++] = nk_arm64_movz(rd, (uint16_t)(value & 0xFFFF), 0);
    for (int shift = 16; shift < 64; shift += 16) {
        uint16_t part = (uint16_t)((value >> shift) & 0xFFFF);
        if (part) out[n++] = nk_arm64_movk(rd, part, shift);
    }
    return n;
}

/* absolute jump stub: LDR X16, #8 ; BR X16 ; .quad target  (16 bytes) */
uint8_t nk_arm64_jump(uint64_t from, uint64_t to, uint8_t out[16])
{
    uint32_t *w = (uint32_t *)out;
    w[0] = nk_arm64_ldr_lit(16, 8);
    w[1] = nk_arm64_br(16);
    for (int i = 0; i < 8; i++) out[8 + i] = (uint8_t)((to >> (i * 8)) & 0xFF);
    (void)from;
    return 16;
}
