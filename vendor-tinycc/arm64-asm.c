/*************************************************************/
/*
 *  ARM64 (AArch64) assembler for TCC
 *
 *  Based on ARM64 Architecture Reference Manual
 *  Supports AArch64 assembler parsing and extended inline asm
 *  with operands, constraints, and clobbers.
 */

#ifdef TARGET_DEFS_ONLY

#define CONFIG_TCC_ASM
/* 32 general purpose + 32 SIMD/FP registers */
#define NB_ASM_REGS 64

ST_FUNC void g(int c);
ST_FUNC void gen_le16(int c);
ST_FUNC void gen_le32(int c);

/*************************************************************/
#else
/*************************************************************/

#define USING_GLOBALS
#include "tcc.h"

/* Register type flags */
#define REG_X     0x01  /* 64-bit general purpose */
#define REG_W     0x02  /* 32-bit general purpose */
#define REG_V     0x04  /* 128-bit SIMD */
#define REG_D     0x08  /* 64-bit FP */
#define REG_S     0x10  /* 32-bit FP */
#define REG_H     0x20  /* 16-bit FP */
#define REG_B     0x40  /* 8-bit SIMD */

/* Operand types */
enum {
    OPT_REG,
    OPT_IM,
    OPT_ADDR,
    OPT_COND,
};

#define OP_REG     (1 << OPT_REG)
#define OP_IM      (1 << OPT_IM)
#define OP_ADDR    (1 << OPT_ADDR)
#define OP_COND    (1 << OPT_COND)

/* Register allocation masks */
#define REG_OUT_MASK 0x01
#define REG_IN_MASK  0x02

#define is_reg_allocated(reg) (regs_allocated[reg] & reg_mask)

/* ARM64 register constants */
#define TREG_X0  0
#define TREG_X1  1
#define TREG_X2  2
#define TREG_X3  3
#define TREG_X4  4
#define TREG_X5  5
#define TREG_X6  6
#define TREG_X7  7
#define TREG_X8  8
#define TREG_X9  9
#define TREG_X10 10
#define TREG_X11 11
#define TREG_X12 12
#define TREG_X13 13
#define TREG_X14 14
#define TREG_X15 15
#define TREG_X16 16
#define TREG_X17 17
#define TREG_X18 18
#define TREG_X19 19
#define TREG_X20 20
#define TREG_X21 21
#define TREG_X22 22
#define TREG_X23 23
#define TREG_X24 24
#define TREG_X25 25
#define TREG_X26 26
#define TREG_X27 27
#define TREG_X28 28
#define TREG_X29 29
#define TREG_X30 30
#define TREG_SP  31

#define ARM64_FREG_BASE 20
#define ARM64_FREG_LAST (ARM64_FREG_BASE + 7)

typedef struct Operand {
    uint32_t type;
    int8_t reg;
    int8_t reg2;
    uint8_t reg_type;
    uint8_t shift;
    uint8_t addr_mode;
    int reg_tok;
    ExprValue e;
} Operand;

enum {
    ADDR_OFF,
    ADDR_PRE,
    ADDR_POST,
};

/* Forward declaration */
static void parse_addr_operand(TCCState *s1, Operand *op);

/* XXX: make it faster ? */
ST_FUNC void g(int c)
{
    int ind1;
    if (nocode_wanted)
        return;
    ind1 = ind + 1;
    if (ind1 > cur_text_section->data_allocated)
        section_realloc(cur_text_section, ind1);
    cur_text_section->data[ind] = c;
    ind = ind1;
}

ST_FUNC void gen_le16(int c)
{
    g(c);
    g(c >> 8);
}

ST_FUNC void gen_le32(int c)
{
    gen_le16(c);
    gen_le16(c >> 16);
}

ST_FUNC void gen_expr32(ExprValue *pe)
{
    gen_le32(pe->v);
}

/* Emit 32-bit instruction */
static void emit_instr32(uint32_t val)
{
    if (nocode_wanted)
        return;
    if (ind + 4 > cur_text_section->data_allocated)
        section_realloc(cur_text_section, ind + 4);
    write32le(cur_text_section->data + ind, val);
    ind += 4;
}

/* Parse ARM64 register token for assembler syntax. */
static int arm64_parse_asm_reg(int t)
{
    /* X registers (64-bit) */
    if (t >= TOK_ASM_x0 && t <= TOK_ASM_x30)
        return t - TOK_ASM_x0;
    /* W registers (32-bit) */
    if (t >= TOK_ASM_w0 && t <= TOK_ASM_w30)
        return t - TOK_ASM_w0;
    /* V registers (128-bit SIMD) */
    if (t >= TOK_ASM_v0 && t <= TOK_ASM_v31)
        return (t - TOK_ASM_v0) + 32;
    /* D registers (64-bit FP) */
    if (t >= TOK_ASM_d0 && t <= TOK_ASM_d31)
        return (t - TOK_ASM_d0) + 32;
    /* S registers (32-bit FP) */
    if (t >= TOK_ASM_s0 && t <= TOK_ASM_s31)
        return (t - TOK_ASM_s0) + 32;
    /* H registers (16-bit FP) */
    if (t >= TOK_ASM_h0 && t <= TOK_ASM_h31)
        return (t - TOK_ASM_h0) + 32;
    /* B registers (8-bit SIMD) */
    if (t >= TOK_ASM_b0 && t <= TOK_ASM_b31)
        return (t - TOK_ASM_b0) + 32;
    /* Special registers */
    if (t == TOK_ASM_sp || t == TOK_ASM_xzr || t == TOK_ASM_wzr)
        return 31;  /* SP/ZR encoded as 31 */
    return -1;
}

/* Get register type from token */
static uint8_t get_reg_type(int t)
{
    if (t >= TOK_ASM_x0 && t <= TOK_ASM_x30)
        return REG_X;
    if (t >= TOK_ASM_w0 && t <= TOK_ASM_w30)
        return REG_W;
    if (t >= TOK_ASM_v0 && t <= TOK_ASM_v31)
        return REG_V;
    if (t >= TOK_ASM_d0 && t <= TOK_ASM_d31)
        return REG_D;
    if (t >= TOK_ASM_s0 && t <= TOK_ASM_s31)
        return REG_S;
    if (t >= TOK_ASM_h0 && t <= TOK_ASM_h31)
        return REG_H;
    if (t >= TOK_ASM_b0 && t <= TOK_ASM_b31)
        return REG_B;
    /* Special registers - sp is 64-bit, xzr is 64-bit, wzr is 32-bit */
    if (t == TOK_ASM_sp || t == TOK_ASM_xzr)
        return REG_X;
    if (t == TOK_ASM_wzr)
        return REG_W;
    return REG_X;
}

/* Parse condition code */
static int parse_condition(int t)
{
    switch (t) {
        case TOK_ASM_eq: return 0;
        case TOK_ASM_ne: return 1;
        case TOK_ASM_cs:
        case TOK_ASM_hs: return 2;
        case TOK_ASM_cc:
        case TOK_ASM_lo: return 3;
        case TOK_ASM_mi: return 4;
        case TOK_ASM_pl: return 5;
        case TOK_ASM_vs: return 6;
        case TOK_ASM_vc: return 7;
        case TOK_ASM_hi: return 8;
        case TOK_ASM_ls: return 9;
        case TOK_ASM_ge: return 10;
        case TOK_ASM_lt: return 11;
        case TOK_ASM_gt: return 12;
        case TOK_ASM_le: return 13;
        case TOK_ASM_al: return 14;
        default: return -1;
    }
}

static int parse_barrier_option_name(int t)
{
    const char *name;

    if (t < TOK_IDENT)
        return -1;
    name = get_tok_str(t, NULL);
    if (!strcmp(name, "oshld")) return 0x1;
    if (!strcmp(name, "oshst")) return 0x2;
    if (!strcmp(name, "osh"))   return 0x3;
    if (!strcmp(name, "nshld")) return 0x5;
    if (!strcmp(name, "nshst")) return 0x6;
    if (!strcmp(name, "nsh"))   return 0x7;
    if (!strcmp(name, "ishld")) return 0x9;
    if (!strcmp(name, "ishst")) return 0xA;
    if (!strcmp(name, "ish"))   return 0xB;
    if (!strcmp(name, "ld"))    return 0xD;
    if (!strcmp(name, "st"))    return 0xE;
    if (!strcmp(name, "sy"))    return 0xF;
    return -1;
}

static int arm64_parse_regvar(int t)
{
    if (t >= TOK_ASM_x0 && t <= TOK_ASM_x30)
        return t - TOK_ASM_x0;
    if (t >= TOK_ASM_v0 && t <= TOK_ASM_v7)
        return ARM64_FREG_BASE + (t - TOK_ASM_v0);
    if (t >= TOK_ASM_d0 && t <= TOK_ASM_d7)
        return ARM64_FREG_BASE + (t - TOK_ASM_d0);
    if (t >= TOK_ASM_s0 && t <= TOK_ASM_s7)
        return ARM64_FREG_BASE + (t - TOK_ASM_s0);
    if (t >= TOK_ASM_h0 && t <= TOK_ASM_h7)
        return ARM64_FREG_BASE + (t - TOK_ASM_h0);
    if (t >= TOK_ASM_b0 && t <= TOK_ASM_b7)
        return ARM64_FREG_BASE + (t - TOK_ASM_b0);
    return -1;
}

/* Parse a single operand */
static void parse_operand(TCCState *s1, Operand *op)
{
    int reg;

    op->type = 0;
    op->reg = -1;
    op->reg2 = -1;
    op->reg_type = 0;
    op->shift = 0;
    op->addr_mode = ADDR_OFF;
    op->reg_tok = 0;

    /* Address operand in brackets [xn, ...] */
    if (tok == '[') {
        parse_addr_operand(s1, op);
        return;
    }

    /* Register */
    reg = arm64_parse_asm_reg(tok);
    if (reg >= 0) {
        op->type = OP_REG;
        op->reg = reg;
        op->reg_type = get_reg_type(tok);
        op->reg_tok = tok;
        next();
        return;
    }

    /* Condition code */
    reg = parse_condition(tok);
    if (reg >= 0) {
        op->type = OP_COND;
        op->reg = reg;
        next();
        return;
    }

    /* Immediate or address expression */
    if (tok == '#' || tok == ':' || tok == '@' || tok == '$') {
        next();
        asm_expr(s1, &op->e);
        op->type = OP_IM;
    } else if (tok >= TOK_IDENT) {
        tcc_error("invalid operand '%s'", get_tok_str(tok, &tokc));
        op->type = OP_IM;
    } else {
        asm_expr(s1, &op->e);
        op->type = OP_IM;
    }
}

/* Parse a symbolic/immediate expression operand used by branch instructions. */
static void parse_expr_operand(TCCState *s1, Operand *op)
{
    op->type = OP_IM;
    op->reg = -1;
    op->reg2 = -1;
    op->reg_type = 0;
    op->shift = 0;
    op->addr_mode = ADDR_OFF;
    op->reg_tok = 0;

    if (tok == '#' || tok == ':' || tok == '@' || tok == '$')
        next();
    asm_expr(s1, &op->e);
}

/* Parse address operand in brackets [xn, ...] */
static void parse_addr_operand(TCCState *s1, Operand *op)
{
    int reg;

    op->type = OP_ADDR;
    op->reg = -1;
    op->reg2 = -1;
    op->e.v = 0;
    op->e.sym = NULL;
    op->addr_mode = ADDR_OFF;
    op->reg_tok = 0;

    skip('[');
    reg = arm64_parse_asm_reg(tok);
    if (reg < 0 || reg >= 32) {
        tcc_error("invalid register in address operand");
        return;
    }
    op->reg = reg;
    op->reg_tok = tok;
    next();
    /* Check for offset */
    if (tok == ',') {
        next();
        if (tok == '#' || tok == '@' || tok == '$')
            next();
        asm_expr(s1, &op->e);
    }
    skip(']');
    if (tok == '!') {
        op->addr_mode = ADDR_PRE;
        next();
    } else if (tok == ',') {
        op->addr_mode = ADDR_POST;
        next();
        if (tok == '#' || tok == '@' || tok == '$')
            next();
        asm_expr(s1, &op->e);
    }
}

/* Generate MOVZ/MOVN/MOVK with base opcode */
static void gen_mov_with_base(int rd, uint16_t imm, int shift,
                              int is_64bit, uint32_t base_opcode)
{
    uint32_t instr = base_opcode;
    if (is_64bit) instr |= ARM64_SF(1);
    /* shift is halfword index (0-3), encode as LSL #0/16/32/48 */
    instr |= ARM64_IMM_HW(imm, shift);
    instr |= ARM64_RD(rd);
    emit_instr32(instr);
}

static void gen_movz(int rd, uint16_t imm, int shift, int is_64bit)
{
    gen_mov_with_base(rd, imm, shift, is_64bit, ARM64_MOVZ);
}

/* Generate MOVN instruction */
static void gen_movn(int rd, uint16_t imm, int shift, int is_64bit)
{
    gen_mov_with_base(rd, imm, shift, is_64bit, ARM64_MOVN);
}

/* Generate MOVK instruction */
static void gen_movk(int rd, uint16_t imm, int shift, int is_64bit)
{
    gen_mov_with_base(rd, imm, shift, is_64bit, ARM64_MOVK);
}

/* Generate ADD (immediate) */
static void gen_add_imm(int rd, int rn, uint32_t imm, int is_64bit, int setflags)
{
    uint32_t instr = ARM64_ADD_IMM;
    uint32_t imm12;

    if (is_64bit) instr |= ARM64_SF(1);
    if (setflags) instr |= ARM64_S(1);

    if (imm <= 0xFFF) {
        imm12 = imm;
    } else if (!(imm & 0xFFF) && (imm >> 12) <= 0xFFF) {
        instr |= ARM64_SH(1);
        imm12 = imm >> 12;
    } else {
        tcc_error("add immediate out of range");
        return;
    }

    instr |= ARM64_IMM12(imm12);
    instr |= ARM64_RN(rn);
    instr |= ARM64_RD(rd);
    emit_instr32(instr);
}

/* Generate SUB (immediate) */
static void gen_sub_imm(int rd, int rn, uint32_t imm, int is_64bit, int setflags)
{
    uint32_t instr = ARM64_SUB_IMM;
    uint32_t imm12;

    if (is_64bit) instr |= ARM64_SF(1);
    if (setflags) instr |= ARM64_S(1);

    if (imm <= 0xFFF) {
        imm12 = imm;
    } else if (!(imm & 0xFFF) && (imm >> 12) <= 0xFFF) {
        instr |= ARM64_SH(1);
        imm12 = imm >> 12;
    } else {
        tcc_error("sub immediate out of range");
        return;
    }

    instr |= ARM64_IMM12(imm12);
    instr |= ARM64_RN(rn);
    instr |= ARM64_RD(rd);
    emit_instr32(instr);
}

/* Generate data processing register instruction */
static void gen_dp_reg(uint32_t opcode, int rd, int rn, int rm, int is_64bit)
{
    uint32_t instr = opcode;
    if (is_64bit) instr |= ARM64_SF(1);
    instr |= ARM64_RM(rm);
    instr |= ARM64_RN(rn);
    instr |= ARM64_RD(rd);
    emit_instr32(instr);
}

/* Generate LDR/STR (unsigned immediate) */
static void gen_ldst_imm(uint32_t base_opcode, int rt, int rn,
                         int32_t offset, int size_log2)
{
    uint32_t instr = base_opcode;
    uint32_t unscaled_opcode = 0;
    uint32_t imm12;

    if (offset >= 0 && !(offset & ((1 << size_log2) - 1))) {
    imm12 = offset >> size_log2;
        if (imm12 <= 0xFFF) {
    instr |= ARM64_IMM12(imm12);
    instr |= ARM64_RN(rn);
    instr |= ARM64_RT(rt);
    emit_instr32(instr);
            return;
        }
    }

    switch (base_opcode) {
    case ARM64_LDR_X: unscaled_opcode = ARM64_LDUR_X; break;
    case ARM64_LDR_W: unscaled_opcode = ARM64_LDUR_W; break;
    case ARM64_LDR_B: unscaled_opcode = ARM64_LDUR_B; break;
    case ARM64_LDR_H: unscaled_opcode = ARM64_LDUR_H; break;
    case ARM64_LDR_D: unscaled_opcode = ARM64_LDUR_D_SIMD; break;
    case ARM64_STR_X: unscaled_opcode = ARM64_STUR_X; break;
    case ARM64_STR_W: unscaled_opcode = ARM64_STUR_W; break;
    case ARM64_STR_B: unscaled_opcode = ARM64_STUR_B; break;
    case ARM64_STR_H: unscaled_opcode = ARM64_STUR_H; break;
    case ARM64_STR_D: unscaled_opcode = ARM64_STUR_D_SIMD; break;
    }

    if (unscaled_opcode && offset >= -256 && offset <= 255) {
        instr = unscaled_opcode;
        instr |= ((uint32_t)offset & 0x1FFU) << 12;
        instr |= ARM64_RN(rn);
        instr |= ARM64_RT(rt);
        emit_instr32(instr);
        return;
    }

    if (offset & ((1 << size_log2) - 1))
        tcc_error("invalid load/store offset");
    tcc_error("load/store offset out of range");
}

/* Generate STP/LDP (signed immediate) */
static void gen_ldst_pair(uint32_t base_opcode, int rt, int rt2, int rn,
                          int32_t offset, int size_log2)
{
    int32_t imm7;
    uint32_t instr = base_opcode;

    if (offset & ((1 << size_log2) - 1))
        tcc_error("invalid pair load/store offset");
    imm7 = offset >> size_log2;
    if (imm7 < -64 || imm7 > 63)
        tcc_error("pair load/store offset out of range");

    instr |= ARM64_IMM7(imm7);
    instr |= ARM64_RT2(rt2);
    instr |= ARM64_RN(rn);
    instr |= ARM64_RT(rt);
    emit_instr32(instr);
}

static void gen_ldst_excl(uint32_t base_opcode, int rs, int rt, int rn) {
	uint32_t instr = base_opcode;
	instr |= ARM64_RS(rs);
	instr |= ARM64_RN(rn);
	instr |= ARM64_RT(rt);
	emit_instr32(instr);
}

/* Generate B (branch) */
/* Generate B/BL with base opcode */
static void gen_b_or_bl(int32_t offset, uint32_t base_opcode)
{
    uint32_t instr = base_opcode;
    instr |= ARM64_OFFSET26(offset);
    emit_instr32(instr);
}

static void gen_b(int32_t offset)
{
    gen_b_or_bl(offset, ARM64_B);
}

/* Generate BL (branch with link) */
static void gen_bl(int32_t offset)
{
    gen_b_or_bl(offset, ARM64_BL);
}

/* Generate BR (branch to register) */
static void gen_br(int rn)
{
    uint32_t instr = ARM64_BR;
    instr |= ARM64_RN(rn);
    emit_instr32(instr);
}

/* Generate BLR (branch with link to register) */
static void gen_blr(int rn)
{
    uint32_t instr = ARM64_BLR;
    instr |= ARM64_RN(rn);
    emit_instr32(instr);
}

/* Generate RET */
static void gen_ret(int rn)
{
    uint32_t instr = ARM64_RET;
    instr |= ARM64_RN(rn);
    emit_instr32(instr);
}

/* Generate conditional branch */
static void gen_b_cond(int cond, int32_t offset)
{
    uint32_t instr = ARM64_B_COND;
    instr |= ARM64_OFFSET19(offset);
    instr |= ARM64_COND(cond);
    emit_instr32(instr);
}

/* Generate CBZ */
/* Generate CBZ/CBNZ with base opcode */
static void gen_cbz_or_cbnz(int rt, int32_t offset, int is_64bit, uint32_t base_opcode)
{
    uint32_t instr = base_opcode;
    if (is_64bit) instr |= ARM64_SF(1);
    instr |= ARM64_OFFSET19(offset);
    instr |= ARM64_RT(rt);
    emit_instr32(instr);
}

static void gen_cbz(int rt, int32_t offset, int is_64bit)
{
    gen_cbz_or_cbnz(rt, offset, is_64bit, ARM64_CBZ);
}

/* Generate CBNZ */
static void gen_cbnz(int rt, int32_t offset, int is_64bit)
{
    gen_cbz_or_cbnz(rt, offset, is_64bit, ARM64_CBNZ);
}

/* Generate MOV (register) - ORR with zero register */
static void gen_mov_reg(int rd, int rm, int is_64bit)
{
    uint32_t instr = ARM64_MOV_REG;
    if (is_64bit) instr |= ARM64_SF(1);
    instr |= ARM64_RM(rm);
    instr |= ARM64_RD(rd);
    emit_instr32(instr);
}

static int arm64_asm_encode_bimm64(uint64_t x)
{
    int neg, rep, pos, len;

    neg = x & 1;
    if (neg)
        x = ~x;
    if (!x)
        return -1;

    if (x >> 2 == (x & ((((uint64_t)1) << (64 - 2)) - 1)))
        rep = 2, x &= (((uint64_t)1) << 2) - 1;
    else if (x >> 4 == (x & ((((uint64_t)1) << (64 - 4)) - 1)))
        rep = 4, x &= (((uint64_t)1) << 4) - 1;
    else if (x >> 8 == (x & ((((uint64_t)1) << (64 - 8)) - 1)))
        rep = 8, x &= (((uint64_t)1) << 8) - 1;
    else if (x >> 16 == (x & ((((uint64_t)1) << (64 - 16)) - 1)))
        rep = 16, x &= (((uint64_t)1) << 16) - 1;
    else if (x >> 32 == (x & ((((uint64_t)1) << (64 - 32)) - 1)))
        rep = 32, x &= (((uint64_t)1) << 32) - 1;
    else
        rep = 64;

    pos = 0;
    if (!(x & ((((uint64_t)1) << 32) - 1)))
        x >>= 32, pos += 32;
    if (!(x & ((((uint64_t)1) << 16) - 1)))
        x >>= 16, pos += 16;
    if (!(x & ((((uint64_t)1) << 8) - 1)))
        x >>= 8, pos += 8;
    if (!(x & ((((uint64_t)1) << 4) - 1)))
        x >>= 4, pos += 4;
    if (!(x & ((((uint64_t)1) << 2) - 1)))
        x >>= 2, pos += 2;
    if (!(x & ((((uint64_t)1) << 1) - 1)))
        x >>= 1, pos += 1;

    len = 0;
    if (!(~x & ((((uint64_t)1) << 32) - 1)))
        x >>= 32, len += 32;
    if (!(~x & ((((uint64_t)1) << 16) - 1)))
        x >>= 16, len += 16;
    if (!(~x & ((((uint64_t)1) << 8) - 1)))
        x >>= 8, len += 8;
    if (!(~x & ((((uint64_t)1) << 4) - 1)))
        x >>= 4, len += 4;
    if (!(~x & ((((uint64_t)1) << 2) - 1)))
        x >>= 2, len += 2;
    if (!(~x & ((((uint64_t)1) << 1) - 1)))
        x >>= 1, len += 1;

    if (x)
        return -1;
    if (neg) {
        pos = (pos + len) & (rep - 1);
        len = rep - len;
    }
    return ((0x1000 & rep << 6) | (((rep - 1) ^ 31) << 1 & 63) |
            ((rep - pos) & (rep - 1)) << 6 | (len - 1));
}

static void gen_logical_imm(uint32_t opcode, int rd, int rn,
                            uint64_t imm, int is_64bit)
{
    uint32_t instr;
    uint64_t val;
    int enc;

    if (is_64bit)
        val = imm;
    else {
        val = (uint32_t)imm;
        val |= val << 32;
    }

    enc = arm64_asm_encode_bimm64(val);
    if (enc < 0) {
        tcc_error("logical immediate out of range");
        return;
    }

    instr = opcode;
    if (is_64bit)
        instr |= ARM64_SF(1);
    instr |= ARM64_N(enc >> 12);
    instr |= ARM64_IMM_R(enc >> 6);
    instr |= ARM64_IMM_S(enc);
    instr |= ARM64_RN(rn);
    instr |= ARM64_RD(rd);
    emit_instr32(instr);
}

/* return the constraint priority (we allocate first the lowest
   numbered constraints) */
static inline int constraint_priority(const char *str)
{
    int priority, c, pr;

    priority = 0;
    for (;;) {
        c = *str++;
        if (c == '\0')
            break;
        switch (c) {
        case '=':
        case '+':
        case '&':
            continue;
        case 'r':
            pr = 1;
            break;
        case 'w':
        case 'f':
        case 'x':
        case 'y':
            pr = 3;
            break;
        case 'm':
        case 'Q':
            pr = 4;
            break;
        case 'i':
        case 'S':
            pr = 5;
            break;
        case 'U':
            if (str[0] == 'm' && str[1] == 'p') {
                str += 2;
                pr = 4;
                break;
            }
            tcc_warning("unknown constraint '%c'", c);
            pr = 0;
            break;
        case 'I':
        case 'J':
        case 'K':
        case 'L':
        case 'M':
        case 'N':
        case 'Z':
            pr = 6;
            break;
        case 'n':
            pr = 7;
            break;
        case 'g':
            pr = 8;
            break;
        default:
            tcc_warning("unknown constraint '%c'", c);
            pr = 0;
            break;
        }
        if (pr > priority)
            priority = pr;
    }
    return priority;
}

static const char *skip_constraint_modifiers(const char *p)
{
    while (*p == '=' || *p == '&' || *p == '+' || *p == '%')
        p++;
    return p;
}

static int is_valid_add_imm(int64_t val)
{
    return val >= 0 && val <= 4095;
}

static int is_valid_logical_imm(int64_t val, int bits)
{
    uint64_t uval;

    uval = (uint64_t)val;
    if (bits == 32) {
        uval = (uint32_t)uval;
        uval |= uval << 32;
    }
    return arm64_asm_encode_bimm64(uval) >= 0;
}

static int is_valid_movw_imm(int64_t val)
{
    uint64_t uval = (uint64_t)val;

    if (uval <= 0xFFFF)
        return 1;
    if (uval >= 0xFFFF0000 && (uval & 0xFFFF) == 0)
        return 1;
    if (uval >= 0xFFFF00000000ULL && (uval & 0xFFFFFFFFULL) == 0)
        return 1;
    if ((uval & 0xFFFFFFFF00000000ULL) == 0)
        return 1;

    return 0;
}

static int is_valid_movw_shift(int shift, int is_64bit)
{
    if (shift < 0 || (shift & 15))
        return 0;
    if (shift > (is_64bit ? 48 : 16))
        return 0;
    return 1;
}

static int arm64_memory_is_base_only(const SValue *sv)
{
    int r;

    r = sv->r;
    if ((r & VT_VALMASK) == VT_CONST)
        return 0;
    if ((r & VT_VALMASK) == VT_LOCAL)
        return 0;
    if ((r & VT_VALMASK) == VT_LLOCAL)
        return 1;
    if (r & VT_LVAL)
        return (r & VT_VALMASK) < VT_CONST;
    return 0;
}

static int arm64_memory_is_pair_suitable(const SValue *sv)
{
    int64_t offset;

    if (arm64_memory_is_base_only(sv))
        return 1;
    if ((sv->r & VT_VALMASK) != VT_LOCAL)
        return 0;

    offset = (int64_t)sv->c.i;
    return (offset & 7) == 0 && offset >= -512 && offset <= 504;
}

static int arm64_int_reg_is_allocatable(int reg)
{
#ifdef TCC_TARGET_PE
    return reg >= TREG_X0 && reg <= TREG_X17;
#else
    return reg >= TREG_X0 && reg <= TREG_X30;
#endif
}

static int arm64_memory_needs_address_reg(const SValue *sv)
{
    int r;

    r = sv->r & ~(VT_BOUNDED | VT_NONCONST);
    if (!(r & VT_LVAL))
        return 0;
    switch (r & VT_VALMASK) {
    case VT_LOCAL:
    case VT_LLOCAL:
    case VT_CONST:
        return 1;
    }
    return 0;
}

static int arm64_prepare_memory_operand(ASMOperand *op, uint8_t *regs_allocated)
{
    int reg;

    if (!arm64_memory_needs_address_reg(op->vt))
        return 1;

    for (reg = 0; reg < 31; reg++) {
        if (arm64_int_reg_is_allocatable(reg)
            && !(regs_allocated[reg] & REG_IN_MASK)) {
            regs_allocated[reg] |= REG_IN_MASK;
            op->reg = reg;
            op->is_memory = 1;
            return 1;
        }
    }
    return 0;
}

static void arm64_load_memory_operand_base(int reg, SValue *sv)
{
    SValue base;
    int rval;

    base = *sv;
    base.type.t = VT_PTR;
    rval = base.r & VT_VALMASK;
    if (rval == VT_LLOCAL) {
        base.r = (base.r & ~VT_VALMASK) | VT_LOCAL | VT_LVAL;
    } else if (rval == VT_CONST || rval == VT_LOCAL) {
        base.r &= ~VT_LVAL;
    } else {
        tcc_internal_error("unsupported ARM64 memory operand base");
    }
    load(reg, &base);
}

static int operand_is_sp(const Operand *op)
{
    return op->reg_tok == TOK_ASM_sp;
}

static int parse_sysreg_name(int t)
{
    const char *name;

    if (t < TOK_IDENT)
        return -1;
    name = get_tok_str(t, NULL);
    if (!strcmp(name, "FPCR") || !strcmp(name, "fpcr"))
        return 0;
    if (!strcmp(name, "FPSR") || !strcmp(name, "fpsr"))
        return 1;
    return -1;
}

static void gen_mrs(int rt, int sysreg)
{
    uint32_t instr;

    switch (sysreg) {
        case 0: /* FPCR */
            instr = ARM64_MRS_FPCR;
            break;
        case 1: /* FPSR */
            instr = ARM64_MRS_FPSR;
            break;
        default:
            tcc_error("unsupported system register");
            return;
    }
    emit_instr32(instr | ARM64_RD(rt));
}

static void gen_msr(int rt, int sysreg)
{
    uint32_t instr;

    switch (sysreg) {
        case 0: /* FPCR */
            instr = ARM64_MSR_FPCR;
            break;
        case 1: /* FPSR */
            instr = ARM64_MSR_FPSR;
            break;
        default:
            tcc_error("unsupported system register");
            return;
    }
    emit_instr32(instr | ARM64_RD(rt));
}

/* Generate NOP */
static void gen_nop(void)
{
    emit_instr32(ARM64_NOP);
}

/* Generate shift operations (LSL, LSR, ASR, ROR) */
static void gen_shift(int rd, int rn, int rm_or_imm, int shift_type, int is_imm, int is_64bit)
{
    uint32_t instr;
    int width = is_64bit ? 64 : 32;

    if (is_imm) {
        /* Shift by immediate */
        switch (shift_type) {
            case 0: /* LSL - UBFM alias */
                if (rm_or_imm < 0 || rm_or_imm >= width) {
                    tcc_error("shift immediate out of range");
                    return;
                }
                instr = is_64bit ? ARM64_LSL_IMM : ARM64_LSR_IMM_32;
                instr |= ARM64_IMM_R((width - rm_or_imm) & (width - 1));
                instr |= ARM64_IMM_S(width - rm_or_imm - 1);
                break;
            case 1: /* LSR - UBFM alias: immr = shift, imms = width - 1 */
                if (rm_or_imm < 0 || rm_or_imm >= width) {
                    tcc_error("shift immediate out of range");
                    return;
                }
                instr = is_64bit ? ARM64_LSL_IMM : ARM64_LSR_IMM_32;
                instr |= ARM64_IMM_R(rm_or_imm);
                instr |= ARM64_IMM_S(width - 1);
                break;
            case 2: /* ASR - SBFM alias: immr = shift, imms = width - 1 */
                if (rm_or_imm < 0 || rm_or_imm >= width) {
                    tcc_error("shift immediate out of range");
                    return;
                }
                instr = is_64bit ? ARM64_ASR_IMM : (ARM64_ASR_IMM & ~(1U << 31));
                instr |= ARM64_IMM_R(rm_or_imm);
                instr |= ARM64_IMM_S(width - 1);
                break;
            case 3: /* ROR - EXTR alias: Rm = source, Rn = source, imms = shift */
                if (rm_or_imm < 0 || rm_or_imm >= width) {
                    tcc_error("shift immediate out of range");
                    return;
                }
                instr = is_64bit ? ARM64_EXTR64 : ARM64_EXTR;
                instr |= ARM64_RM(rn);
                instr |= ARM64_IMM_S(rm_or_imm);
                instr |= ARM64_RN(rn);
                instr |= ARM64_RD(rd);
                emit_instr32(instr);
                return;
            default:
                tcc_error("unknown shift type");
                return;
        }
        instr |= ARM64_RN(rn);
        instr |= ARM64_RD(rd);
    } else {
        /* Shift by register */
        switch (shift_type) {
            case 0: /* LSL */
                instr = ARM64_LSL_REG;
                break;
            case 1: /* LSR */
                instr = ARM64_LSR_REG;
                break;
            case 2: /* ASR */
                instr = ARM64_ASR_REG;
                break;
            case 3: /* ROR */
                instr = ARM64_ROR_REG;
                break;
            default:
                tcc_error("unknown shift type");
                return;
        }
        if (is_64bit)
            instr |= ARM64_SF(1);
        instr |= ARM64_RM(rm_or_imm);
        instr |= ARM64_RN(rn);
        instr |= ARM64_RD(rd);
    }
    emit_instr32(instr);
}

/* Handle shift instructions */
static void asm_shift(TCCState *s1, int token)
{
    Operand op1, op2, op3;
    int rd, rn, shift_amount;
    int shift_type;
    int is_64bit = 1;

    switch (token) {
        case TOK_ASM_lsl:
            shift_type = 0;
            break;
        case TOK_ASM_lsr:
            shift_type = 1;
            break;
        case TOK_ASM_asr:
            shift_type = 2;
            break;
        case TOK_ASM_ror:
            shift_type = 3;
            break;
        default:
            tcc_error("unknown shift instruction");
            return;
    }

    parse_operand(s1, &op1);
    if (tok == ',') next();
    parse_operand(s1, &op2);

    if (!(op1.type & OP_REG)) {
        tcc_error("expected register in first operand");
        return;
    }
    if (!(op2.type & OP_REG)) {
        tcc_error("expected register in second operand");
        return;
    }

    rd = op1.reg;
    rn = op2.reg;

    if (tok == ',') {
        next();
        parse_operand(s1, &op3);
        is_64bit = (op1.reg_type & REG_X);
        if (is_64bit != !!(op2.reg_type & REG_X)) {
            tcc_error("mismatched register widths");
            return;
        }
        if (op3.type & OP_REG) {
            if (is_64bit != !!(op3.reg_type & REG_X)) {
                tcc_error("mismatched register widths");
                return;
            }
            gen_shift(rd, rn, op3.reg, shift_type, 0, is_64bit);
        } else if (op3.type & OP_IM) {
            shift_amount = op3.e.v;
            gen_shift(rd, rn, shift_amount, shift_type, 1, is_64bit);
        } else {
            tcc_error("shift requires immediate or register operand");
        }
    } else {
        tcc_error("shift requires immediate or register operand");
        return;
    }
}

/* Generate barrier instructions (ISB, DSB, DMB) */
static void gen_barrier(int barrier_type, int option)
{
    uint32_t instr;

    switch (barrier_type) {
        case 0: /* ISB - Instruction Synchronization Barrier */
            instr = ARM64_ISB;
            break;
        case 1: /* DSB - Data Synchronization Barrier */
            instr = ARM64_DSB;
            break;
        case 2: /* DMB - Data Memory Barrier */
            instr = ARM64_DMB;
            break;
        default:
            tcc_error("unknown barrier type");
            return;
    }
    instr |= ARM64_ISB_OPTION(option);
    emit_instr32(instr);
}

/* Handle barrier instructions */
static void asm_barrier(TCCState *s1, int token)
{
    int barrier_type, option;
    Operand op;

    switch (token) {
        case TOK_ASM_isb:
            barrier_type = 0;
            break;
        case TOK_ASM_dsb:
            barrier_type = 1;
            break;
        case TOK_ASM_dmb:
            barrier_type = 2;
            break;
        default:
            tcc_error("unknown barrier instruction");
            return;
    }

    /* Default option = sy/full system. */
    option = 0xF;

    /* Check for an optional named or numeric barrier scope. */
    if (tok != TOK_LINEFEED) {
        option = parse_barrier_option_name(tok);
        if (option >= 0) {
            next();
        } else {
            parse_operand(s1, &op);
            if (!(op.type & OP_IM) || op.e.sym) {
                tcc_error("barrier option must be an immediate or scope name");
                return;
            }
            if (op.e.v > 0xF) {
                tcc_error("barrier option out of range");
                return;
            }
            option = op.e.v;
        }
    }

    gen_barrier(barrier_type, option);
}

/* Generate immediate move sequence */
static void gen_mov_imm(int rd, uint64_t imm, int is_64bit)
{
    uint16_t hw;
    int i, first = 1;

    for (i = 0; i < (is_64bit ? 4 : 2); i++) {
        hw = (imm >> (i * 16)) & 0xFFFF;
        if (hw != 0 || i == 0) {
            if (first) {
                /* Pass halfword index (0-3), not bit count */
                gen_movz(rd, hw, i, is_64bit);
                first = 0;
            } else {
                gen_movk(rd, hw, i, is_64bit);
            }
        } else if (!first) {
            gen_movk(rd, hw, i, is_64bit);
        }
    }
}

/* Handle mov instruction */
static void asm_mov(TCCState *s1)
{
    Operand op1, op2;
    int rd, rn;
    int is_64bit;

    parse_operand(s1, &op1);
    if (tok == ',') next();
    parse_operand(s1, &op2);
    rd = op1.reg;
    is_64bit = (op1.reg_type & REG_X);

    if (op2.type & OP_IM) {
        /* Handle immediate: mov x0, #123 */
        if (operand_is_sp(&op1)) {
            tcc_error("cannot move an immediate into sp");
            return;
        }
        gen_mov_imm(rd, op2.e.v, is_64bit);
    } else if (op2.type & OP_REG) {
        /* Handle register: mov x0, x1 */
        rn = op2.reg;
        if (operand_is_sp(&op1) || operand_is_sp(&op2))
            gen_add_imm(rd, rn, 0, 1, 0);
        else
            gen_mov_reg(rd, rn, is_64bit);
    } else {
        tcc_error("invalid operand for mov");
    }
}

/* Handle data processing instructions */
static void asm_data_proc(TCCState *s1, int token)
{
    Operand op1, op2, op3;
    int rd, rn, rm;
    int is_64bit = 1;
    uint32_t opcode;

    switch (token) {
        case TOK_ASM_add:
        case TOK_ASM_adds:
            opcode = token == TOK_ASM_add ? ARM64_ADD_REG : ARM64_ADDS_REG;
            break;
        case TOK_ASM_sub:
        case TOK_ASM_subs:
            opcode = token == TOK_ASM_sub ? ARM64_SUB_REG : ARM64_SUBS_REG;
            break;
        case TOK_ASM_and:
        case TOK_ASM_ands:
            opcode = token == TOK_ASM_and ? ARM64_AND_REG : ARM64_ANDS_REG;
            break;
        case TOK_ASM_orr:
            opcode = ARM64_ORR_REG;
            break;
        case TOK_ASM_eor:
            opcode = ARM64_EOR_REG;
            break;
        case TOK_ASM_mul:
            opcode = ARM64_MUL_REG;
            break;
        default:
            tcc_error("unsupported data processing instruction");
            return;
    }

    parse_operand(s1, &op1);
    if (tok == ',') next();
    parse_operand(s1, &op2);

    if (!(op1.type & OP_REG)) {
        tcc_error("expected register in first operand");
        return;
    }
    if (!(op2.type & OP_REG)) {
        tcc_error("expected register in second operand");
        return;
    }

    rd = op1.reg;
    rn = op2.reg;

    if (tok == ',') {
        next();
        parse_operand(s1, &op3);
        is_64bit = (op1.reg_type & REG_X);
        if (is_64bit != !!(op2.reg_type & REG_X)) {
            tcc_error("mismatched register widths");
            return;
        }
        if (op3.type & OP_IM) {
            if (token == TOK_ASM_add || token == TOK_ASM_adds)
                gen_add_imm(rd, rn, op3.e.v, is_64bit,
                            token == TOK_ASM_adds);
            else if (token == TOK_ASM_sub || token == TOK_ASM_subs)
                gen_sub_imm(rd, rn, op3.e.v, is_64bit,
                            token == TOK_ASM_subs);
            else if (token == TOK_ASM_and)
                gen_logical_imm(ARM64_AND_IMM, rd, rn, op3.e.v, is_64bit);
            else if (token == TOK_ASM_ands)
                gen_logical_imm(ARM64_ANDS_IMM, rd, rn, op3.e.v, is_64bit);
            else if (token == TOK_ASM_orr)
                gen_logical_imm(ARM64_ORR_IMM_BASE, rd, rn, op3.e.v, is_64bit);
            else if (token == TOK_ASM_eor)
                gen_logical_imm(ARM64_EOR_IMM, rd, rn, op3.e.v, is_64bit);
            else
                tcc_error("immediate operand not valid for this instruction");
        } else {
            if (!(op3.type & OP_REG)) {
                tcc_error("expected register in third operand");
                return;
            }
            rm = op3.reg;
            if (is_64bit != !!(op2.reg_type & REG_X) || is_64bit != !!(op3.reg_type & REG_X)) {
                tcc_error("mismatched register widths");
                return;
            }
            gen_dp_reg(opcode, rd, rn, rm, is_64bit);
        }
    } else if (op2.type & OP_IM) {
        tcc_error("missing source register for immediate form");
    } else {
        tcc_error("missing third operand");
    }
}

/* Handle load/store instructions */
static void asm_ldst(TCCState *s1, int token)
{
    Operand op1, op2;
    int rt, rn;
    int32_t offset = 0;
    int size_log2 = 3;
    uint32_t base_opcode;

    parse_operand(s1, &op1);
    if (tok == ',') next();
    parse_operand(s1, &op2);

    if (!(op1.type & OP_REG)) {
        tcc_error("expected register in first operand");
        return;
    }
    if (op2.type != OP_ADDR) {
        tcc_error("expected address operand in second operand");
        return;
    }

    rt = op1.reg;
    rn = op2.reg;
    offset = op2.e.v;

    switch (token) {
        case TOK_ASM_ldr:
            if (op1.reg_type & REG_X) {
                base_opcode = ARM64_LDR_X;
                size_log2 = 3;
            } else if (op1.reg_type & REG_W) {
                base_opcode = ARM64_LDR_W;
                size_log2 = 2;
            } else if (op1.reg_type & REG_D) {
                base_opcode = ARM64_LDR_D;
                size_log2 = 3;
            } else {
                tcc_error("ldr requires a w, x, or d register");
                return;
            }
            break;
        case TOK_ASM_ldrb:
            base_opcode = ARM64_LDR_B;
            size_log2 = 0;
            break;
        case TOK_ASM_ldrh:
            base_opcode = ARM64_LDR_H;
            size_log2 = 1;
            break;
        case TOK_ASM_str:
            if (op1.reg_type & REG_X) {
                base_opcode = ARM64_STR_X;
                size_log2 = 3;
            } else if (op1.reg_type & REG_W) {
                base_opcode = ARM64_STR_W;
                size_log2 = 2;
            } else if (op1.reg_type & REG_D) {
                base_opcode = ARM64_STR_D;
                size_log2 = 3;
            } else {
                tcc_error("str requires a w, x, or d register");
                return;
            }
            break;
        case TOK_ASM_strb:
            base_opcode = ARM64_STR_B;
            size_log2 = 0;
            break;
        case TOK_ASM_strh:
            base_opcode = ARM64_STR_H;
            size_log2 = 1;
            break;
        default:
            tcc_error("unsupported load/store instruction");
            return;
    }

    if (op2.addr_mode != ADDR_OFF)
        tcc_error("only offset addressing is implemented for ldr/str");
    gen_ldst_imm(base_opcode, rt, rn, offset, size_log2);
}

static void asm_ldst_pair(TCCState *s1, int token)
{
    Operand op1, op2, op3;
    uint32_t base_opcode;
    int size_log2 = 3;

    parse_operand(s1, &op1);
    if (tok == ',')
        next();
    parse_operand(s1, &op2);
    if (tok == ',')
        next();
    parse_operand(s1, &op3);

    if (!(op1.type & OP_REG)) {
        tcc_error("expected register in first operand");
        return;
    }
    if (!(op2.type & OP_REG)) {
        tcc_error("expected register in second operand");
        return;
    }
    if (!(op3.type & OP_ADDR))
        tcc_error("pair load/store requires an address operand");

    if ((op1.reg_type & REG_X) && (op2.reg_type & REG_X)) {
        if (token == TOK_ASM_stp) {
            base_opcode = op3.addr_mode == ADDR_PRE ? ARM64_STP_X_PRE :
                          op3.addr_mode == ADDR_POST ? ARM64_STP_X_POST :
                          ARM64_STP_X;
        } else {
            base_opcode = op3.addr_mode == ADDR_PRE ? ARM64_LDP_X_PRE :
                          op3.addr_mode == ADDR_POST ? ARM64_LDP_X_POST :
                          ARM64_LDP_X;
        }
    } else if ((op1.reg_type & REG_D) && (op2.reg_type & REG_D)) {
        if (token == TOK_ASM_stp) {
            base_opcode = op3.addr_mode == ADDR_PRE ? ARM64_STP_D_PRE :
                          op3.addr_mode == ADDR_POST ? ARM64_STP_D_POST :
                          ARM64_STP_D;
        } else {
            base_opcode = op3.addr_mode == ADDR_PRE ? ARM64_LDP_D_PRE :
                          op3.addr_mode == ADDR_POST ? ARM64_LDP_D_POST :
                          ARM64_LDP_D;
        }
    } else {
        tcc_error("stp/ldp requires matching x or d registers");
        return;
    }

    gen_ldst_pair(base_opcode, op1.reg, op2.reg, op3.reg, op3.e.v, size_log2);
}

static void asm_ldst_excl(TCCState *s1, int token) {
    Operand status, op1, op2;
    int rs = 0, rt, rn;
    int32_t offset = 0;
    uint32_t base_opcode;

	int arity = 2;
	switch (token) {
        case TOK_ASM_stxr:
        case TOK_ASM_stxrb:
        case TOK_ASM_stxrh:
        case TOK_ASM_stlxr:
        case TOK_ASM_stlxrb:
        case TOK_ASM_stlxrh:
            arity = 3;
            parse_operand(s1, &status);
            if (tok == ',') next();
            if (!(status.type & OP_REG) || !(status.reg_type & REG_W)) {
                tcc_error("expected w register in first operand");
                return;
            }
            break;
	}

    parse_operand(s1, &op1);
    if (tok == ',') next();
    parse_operand(s1, &op2);

    if (!(op1.type & OP_REG)) {
        tcc_error(arity == 2 ?
            "expected register in first operand" :
            "expected register in second operand");
        return;
    }
    if (op2.type != OP_ADDR) {
        tcc_error(arity == 2 ?
            "expected address operand in second operand" :
            "expected address operand in third operand");
        return;
    }

    if (arity == 3) rs = status.reg;
    rt = op1.reg;
    rn = op2.reg;
    offset = op2.e.v;

    if (offset != 0) {
        tcc_error("immediate offset to exclusive load/store must be 0");
        return;
    }

    switch (token) {
        case TOK_ASM_ldxrb:
        case TOK_ASM_ldxrh:
        case TOK_ASM_ldaxrb:
        case TOK_ASM_ldaxrh:
        case TOK_ASM_stxrb:
        case TOK_ASM_stxrh:
        case TOK_ASM_stlxrb:
        case TOK_ASM_stlxrh:
            if (!(op1.reg_type & REG_W)) {
                tcc_error("%s requires a w register", get_tok_str(token, NULL));
                return;
            }
            break;
    }

    switch (token) {
        case TOK_ASM_ldxr:
            if (op1.reg_type & REG_X) {
                base_opcode = ARM64_LDXR_X;
            } else if (op1.reg_type & REG_W) {
                base_opcode = ARM64_LDXR_W;
            } else {
                tcc_error("ldxr requires a w or x register");
                return;
            }
            break;
        case TOK_ASM_ldxrb:
            base_opcode = ARM64_LDXR_B;
            break;
        case TOK_ASM_ldxrh:
            base_opcode = ARM64_LDXR_H;
            break;
        case TOK_ASM_ldaxr:
            if (op1.reg_type & REG_X) {
                base_opcode = ARM64_LDAXR_X;
            } else if (op1.reg_type & REG_W) {
                base_opcode = ARM64_LDAXR_W;
            } else {
                tcc_error("ldaxr requires a w or x register");
                return;
            }
            break;
        case TOK_ASM_ldaxrb:
            base_opcode = ARM64_LDAXR_B;
            break;
        case TOK_ASM_ldaxrh:
            base_opcode = ARM64_LDAXR_H;
            break;
        case TOK_ASM_stxr:
            if (op1.reg_type & REG_X) {
                base_opcode = ARM64_STXR_X;
            } else if (op1.reg_type & REG_W) {
                base_opcode = ARM64_STXR_W;
            } else {
                tcc_error("stxr requires a w or x register");
                return;
            }
            break;
        case TOK_ASM_stxrb:
            base_opcode = ARM64_STXR_B;
            break;
        case TOK_ASM_stxrh:
            base_opcode = ARM64_STXR_H;
            break;
        case TOK_ASM_stlxr:
            if (op1.reg_type & REG_X) {
                base_opcode = ARM64_STLXR_X;
            } else if (op1.reg_type & REG_W) {
                base_opcode = ARM64_STLXR_W;
            } else {
                tcc_error("stxr requires a w or x register");
                return;
            }
            break;
        case TOK_ASM_stlxrb:
            base_opcode = ARM64_STLXR_B;
            break;
        case TOK_ASM_stlxrh:
            base_opcode = ARM64_STLXR_H;
            break;
        default:
            tcc_error("unsupported exclusive load/store instruction");
            return;
    }

    gen_ldst_excl(base_opcode, rs, rt, rn);
}

static void asm_sysreg(TCCState *s1, int token)
{
    Operand op;
    int sysreg;

    if (token == TOK_ASM_mrs) {
        parse_operand(s1, &op);
        if (tok == ',')
            next();
        sysreg = parse_sysreg_name(tok);
        if (sysreg < 0)
            tcc_error("unsupported system register");
        next();
        gen_mrs(op.reg, sysreg);
        return;
    }

    sysreg = parse_sysreg_name(tok);
    if (sysreg < 0)
        tcc_error("unsupported system register");
    next();
    if (tok == ',')
        next();
    parse_operand(s1, &op);
    gen_msr(op.reg, sysreg);
}

/* Get condition code from branch instruction token */
static int get_branch_condition(int branch_token)
{
    int cond_token;

    /* Map branch token to condition token (strip 'b' prefix) */
    switch (branch_token) {
        case TOK_ASM_beq: cond_token = TOK_ASM_eq; break;
        case TOK_ASM_bne: cond_token = TOK_ASM_ne; break;
        case TOK_ASM_bcs:
        case TOK_ASM_bhs: cond_token = TOK_ASM_cs; break;
        case TOK_ASM_bcc:
        case TOK_ASM_blo: cond_token = TOK_ASM_cc; break;
        case TOK_ASM_bmi: cond_token = TOK_ASM_mi; break;
        case TOK_ASM_bpl: cond_token = TOK_ASM_pl; break;
        case TOK_ASM_bvs: cond_token = TOK_ASM_vs; break;
        case TOK_ASM_bvc: cond_token = TOK_ASM_vc; break;
        case TOK_ASM_bhi: cond_token = TOK_ASM_hi; break;
        case TOK_ASM_bls: cond_token = TOK_ASM_ls; break;
        case TOK_ASM_bge: cond_token = TOK_ASM_ge; break;
        case TOK_ASM_blt: cond_token = TOK_ASM_lt; break;
        case TOK_ASM_bgt: cond_token = TOK_ASM_gt; break;
        case TOK_ASM_ble: cond_token = TOK_ASM_le; break;
        default: return -1;
    }

    return parse_condition(cond_token);
}

/* Handle branch instructions */
static void asm_branch(TCCState *s1, int token)
{
    Operand op;
    int cond;
    Sym *sym;
    int32_t offset;

    /* ret can be used without operand */
    if (token == TOK_ASM_ret && (tok == TOK_LINEFEED || tok == ';' || tok == TOK_EOF)) {
        gen_ret(30);  /* x30 is the link register */
        return;
    }

    if (token == TOK_ASM_br || token == TOK_ASM_blr || token == TOK_ASM_ret)
        parse_operand(s1, &op);
    else
        parse_expr_operand(s1, &op);

    if (op.type & OP_IM) {
        sym = op.e.sym;
        if (sym) {
            /* Symbolic address - emit relocation */
            offset = 0;

            cond = get_branch_condition(token);
            if (cond >= 0) {
                /* Conditional branch - use CONDBR19 relocation */
                gen_b_cond(cond, 0);
                greloca(cur_text_section, sym, ind - 4, R_AARCH64_CONDBR19, 0);
            } else {
                switch (token) {
                    case TOK_ASM_b:
                        gen_b(0);
                        greloca(cur_text_section, sym, ind - 4, R_AARCH64_JUMP26, 0);
                        break;
                    case TOK_ASM_bl:
                        gen_bl(0);
                        greloca(cur_text_section, sym, ind - 4, R_AARCH64_CALL26, 0);
                        break;
                    default:
                        tcc_error("unsupported branch");
                }
            }
        } else {
            offset = (int32_t)op.e.v - ind;

            cond = get_branch_condition(token);
            if (cond >= 0) {
                gen_b_cond(cond, offset);
            } else {
                switch (token) {
                    case TOK_ASM_b:
                        gen_b(offset);
                        break;
                    case TOK_ASM_bl:
                        gen_bl(offset);
                        break;
                    default:
                        tcc_error("unsupported branch");
                }
            }
        }
    } else if (op.type & OP_REG) {
        switch (token) {
            case TOK_ASM_br:
                gen_br(op.reg);
                break;
            case TOK_ASM_blr:
                gen_blr(op.reg);
                break;
            case TOK_ASM_ret:
                gen_ret(op.reg);
                break;
            default:
                tcc_error("register branch not valid");
        }
    }
}

/* Handle CBZ/CBNZ */
static void asm_cb(TCCState *s1, int token)
{
    Operand op1, op2;
    int rt, is_64bit;
    int32_t offset;
    Sym *sym;

    parse_operand(s1, &op1);
    if (tok == ',') next();
    parse_expr_operand(s1, &op2);

    rt = op1.reg;
    is_64bit = (op1.reg_type & REG_X);
    sym = op2.e.sym;

    if (sym) {
        /* Symbolic address - emit relocation */
        offset = 0;
        if (token == TOK_ASM_cbz) {
            gen_cbz(rt, offset, is_64bit);
            greloca(cur_text_section, sym, ind - 4, R_AARCH64_CONDBR19, 0);
        } else {
            gen_cbnz(rt, offset, is_64bit);
            greloca(cur_text_section, sym, ind - 4, R_AARCH64_CONDBR19, 0);
        }
    } else {
        offset = (int32_t)op2.e.v - ind;
        if (token == TOK_ASM_cbz)
            gen_cbz(rt, offset, is_64bit);
        else
            gen_cbnz(rt, offset, is_64bit);
    }
}

/* Handle MOVZ/MOVN/MOVK */
static void asm_move_wide(TCCState *s1, int token)
{
    Operand op1, op2;
    int rd, is_64bit = 1;
    uint16_t imm;
    int shift = 0;

    parse_operand(s1, &op1);
    if (tok == ',') next();
    parse_operand(s1, &op2);

    if (!(op1.type & OP_REG)) {
        tcc_error("expected register in first operand");
        return;
    }
    if (!(op2.type & OP_IM) || op2.e.sym) {
        tcc_error("expected immediate in second operand");
        return;
    }

    rd = op1.reg;
    is_64bit = (op1.reg_type & REG_X);
    if ((uint64_t)op2.e.v > 0xFFFF) {
        tcc_error("move wide immediate out of range");
        return;
    }
    imm = op2.e.v;

    if (tok == ',') {
        next();
        if (tok != TOK_ASM_lsl) {
            tcc_error("move wide shift must use lsl");
            return;
        }
            next();
            if (tok == '#') next();
            asm_expr(s1, &op2.e);
        if (op2.e.sym || !is_valid_movw_shift((int)op2.e.v, is_64bit)) {
            tcc_error("move wide shift out of range");
            return;
        }
            shift = (int)op2.e.v / 16;
        }

    switch (token) {
        case TOK_ASM_movz:
            gen_movz(rd, imm, shift, is_64bit);
            break;
        case TOK_ASM_movn:
            gen_movn(rd, imm, shift, is_64bit);
            break;
        case TOK_ASM_movk:
            gen_movk(rd, imm, shift, is_64bit);
            break;
        default:
            tcc_error("unknown move wide instruction");
    }
}

/* Handle WFE,WFI,SEV,SEVL */
static void asm_wait(TCCState *s1, int token) {
    uint32_t instr;
    switch (token) {
        case TOK_ASM_yield: instr = ARM64_YIELD; break;
        case TOK_ASM_wfe: instr = ARM64_WFE; break;
        case TOK_ASM_wfi: instr = ARM64_WFI; break;
        case TOK_ASM_sev: instr = ARM64_SEV; break;
        case TOK_ASM_sevl: instr = ARM64_SEVL; break;
        default:
            tcc_error("unknown wait instruction");
            return;
    }
    emit_instr32(instr);
}

/* Handle WFET,WFIT */
static void asm_wait_timeout(TCCState *s1, int token) {
    Operand op;
    uint32_t instr;
    switch (token) {
        case TOK_ASM_wfet: instr = ARM64_WFET; break;
        case TOK_ASM_wfit: instr = ARM64_WFIT; break;
        default:
            tcc_error("unknown wait instruction");
            return;
    }
    parse_operand(s1, &op);
    if (!(op.type & OP_REG)) {
        tcc_error("expected register in first operand");
        return;
    }
    if (!(op.reg_type & REG_X)) {
        tcc_error("%s requires X register", get_tok_str(token, NULL));
    }
    instr |= ARM64_RD(op.reg);
    emit_instr32(instr);
}

/* Main assembler opcode dispatcher */
ST_FUNC void asm_opcode(TCCState *s1, int opcode)
{
    switch (opcode) {
        case TOK_ASM_add:
        case TOK_ASM_adds:
        case TOK_ASM_sub:
        case TOK_ASM_subs:
        case TOK_ASM_and:
        case TOK_ASM_ands:
        case TOK_ASM_orr:
        case TOK_ASM_eor:
        case TOK_ASM_mul:
            asm_data_proc(s1, opcode);
            break;

        case TOK_ASM_mov:
            /* mov is handled separately - it's ORR with zero register */
            asm_mov(s1);
            break;

        case TOK_ASM_lsl:
        case TOK_ASM_lsr:
        case TOK_ASM_asr:
        case TOK_ASM_ror:
            asm_shift(s1, opcode);
            break;

        case TOK_ASM_ldr:
        case TOK_ASM_ldrb:
        case TOK_ASM_ldrh:
        case TOK_ASM_str:
        case TOK_ASM_strb:
        case TOK_ASM_strh:
            asm_ldst(s1, opcode);
            break;

        case TOK_ASM_ldp:
        case TOK_ASM_stp:
            asm_ldst_pair(s1, opcode);
            break;

        case TOK_ASM_ldxr:
        case TOK_ASM_ldxrb:
        case TOK_ASM_ldxrh:
        case TOK_ASM_stxr:
        case TOK_ASM_stxrb:
        case TOK_ASM_stxrh:
        case TOK_ASM_ldaxr:
        case TOK_ASM_ldaxrb:
        case TOK_ASM_ldaxrh:
        case TOK_ASM_stlxr:
        case TOK_ASM_stlxrb:
        case TOK_ASM_stlxrh:
            asm_ldst_excl(s1, opcode);
            break;

        case TOK_ASM_b:
        case TOK_ASM_bl:
        case TOK_ASM_br:
        case TOK_ASM_blr:
        case TOK_ASM_ret:
        case TOK_ASM_beq:
        case TOK_ASM_bne:
        case TOK_ASM_bcs:
        case TOK_ASM_bhs:
        case TOK_ASM_bcc:
        case TOK_ASM_blo:
        case TOK_ASM_bmi:
        case TOK_ASM_bpl:
        case TOK_ASM_bvs:
        case TOK_ASM_bvc:
        case TOK_ASM_bhi:
        case TOK_ASM_bls:
        case TOK_ASM_bge:
        case TOK_ASM_blt:
        case TOK_ASM_bgt:
        case TOK_ASM_ble:
            asm_branch(s1, opcode);
            break;

        case TOK_ASM_cbz:
        case TOK_ASM_cbnz:
            asm_cb(s1, opcode);
            break;

        case TOK_ASM_movz:
        case TOK_ASM_movn:
        case TOK_ASM_movk:
            asm_move_wide(s1, opcode);
            break;

        case TOK_ASM_mrs:
        case TOK_ASM_msr:
            asm_sysreg(s1, opcode);
            break;

        case TOK_ASM_isb:
        case TOK_ASM_dsb:
        case TOK_ASM_dmb:
            asm_barrier(s1, opcode);
            break;

        case TOK_ASM_yield:
        case TOK_ASM_wfe:
        case TOK_ASM_wfi:
        case TOK_ASM_sev:
        case TOK_ASM_sevl:
            asm_wait(s1, opcode);
            break;

        case TOK_ASM_wfet:
        case TOK_ASM_wfit:
            asm_wait_timeout(s1, opcode);
            break;

        case TOK_ASM_nop:
            gen_nop();
            break;

        default:
            tcc_error("ARM64 instruction '%s' not implemented",
                     get_tok_str(opcode, NULL));
            break;
    }
}

/* Substitute assembler operand */
ST_FUNC void subst_asm_operand(CString *add_str, SValue *sv, int modifier)
{
    int r, reg, size, fp_reg, align;
    int64_t val;
    uint64_t uval;

    r = sv->r;
    if ((r & VT_VALMASK) == VT_CONST) {
        if ((modifier == 'w' || modifier == 'x') && !(r & VT_LVAL)
            && !(r & VT_SYM) && sv->c.i == 0) {
            cstr_cat(add_str, modifier == 'w' ? "wzr" : "xzr", -1);
            return;
        }
        if (!(r & VT_LVAL) && modifier != 'c' && modifier != 'n' &&
            modifier != 'P')
            cstr_ccat(add_str, '#');
        if (r & VT_SYM) {
            const char *name = get_tok_str(sv->sym->v, NULL);
            if (sv->sym->v >= SYM_FIRST_ANOM)
                get_asm_sym(tok_alloc(name, strlen(name))->tok, sv->sym);
            if (tcc_state->leading_underscore)
                cstr_ccat(add_str, '_');
            cstr_cat(add_str, name, -1);
            if ((uint32_t) sv->c.i == 0)
                goto no_offset;
            cstr_ccat(add_str, '+');
        }
        uval = sv->c.i;
        if (modifier == 'n') {
            val = -(int64_t)uval;
            cstr_printf(add_str, "%lld", (long long)val);
        } else if (uval > 0x7fffffffffffffffULL) {
            cstr_printf(add_str, "0x%llx", (unsigned long long)uval);
        } else {
            val = (int64_t)uval;
            cstr_printf(add_str, "%lld", (long long)val);
        }
      no_offset:;
    } else if ((r & VT_VALMASK) == VT_LOCAL) {
        cstr_printf(add_str, "[x29,#%d]", (int) sv->c.i);
    } else if (r & VT_LVAL) {
        reg = r & VT_VALMASK;
        if (reg >= VT_CONST)
            tcc_internal_error("");
        cstr_printf(add_str, "[x%d]", reg);
    } else {
        /* register case */
        reg = r & VT_VALMASK;
        if (reg >= VT_CONST)
            tcc_internal_error("");

        if (ARM64_FREG_BASE <= reg && reg <= ARM64_FREG_LAST) {
            fp_reg = reg - ARM64_FREG_BASE;
            size = type_size(&sv->type, &align);

            if (modifier == 0)
                modifier = size <= 4 ? 's'
                         : size == 8 ? 'd'
                         : 'q';

            switch (modifier) {
            case 'b':
            case 'h':
            case 's':
            case 'd':
            case 'q':
            case 'Z':
                cstr_printf(add_str, "%c%d", modifier == 'Z' ? 'z' : modifier,
                            fp_reg);
                return;
            default:
                tcc_error("invalid operand modifier for SIMD/FP register");
                return;
            }
        }

        /* choose register operand size */
        if ((sv->type.t & VT_BTYPE) == VT_BYTE ||
            (sv->type.t & VT_BTYPE) == VT_BOOL)
            size = 1;
        else if ((sv->type.t & VT_BTYPE) == VT_SHORT)
            size = 2;
        else if ((sv->type.t & VT_BTYPE) == VT_LLONG ||
                 (sv->type.t & VT_BTYPE) == VT_PTR)
            size = 8;
        else
            size = 4;

        if (modifier == 'x') {
            size = 8;
        } else if (modifier == 'w' || modifier == 'k') {
            size = 4;
        } else if (modifier == 'b') {
            size = 1;
        } else if (modifier == 'h') {
            size = 2;
        } else if (modifier == 'q') {
            size = 8;
        }

        if (size <= 4) {
            cstr_printf(add_str, "w%d", reg);
        } else {
            cstr_printf(add_str, "x%d", reg);
        }
    }
}

ST_FUNC void asm_gen_code(ASMOperand *operands, int nb_operands,
                          int nb_outputs, int is_output,
                          uint8_t *clobber_regs,
                          int out_reg)
{
    uint8_t regs_allocated[NB_ASM_REGS];
    ASMOperand *op;
    int i, reg, saved_count, stack_size, stack_off;
    int saved_regs[12];
    static const uint8_t reg_saved[] = {
        19, 20, 21, 22, 23, 24, 25, 26, 27, 28,
        29, 30
    };

    memcpy(regs_allocated, clobber_regs, sizeof(regs_allocated));
    for (i = 0; i < nb_operands; i++) {
        op = &operands[i];
        if (op->reg >= 0)
            regs_allocated[op->reg] = 1;
    }

    saved_count = 0;
    for (i = 0; i < sizeof(reg_saved) / sizeof(reg_saved[0]); i++) {
        reg = reg_saved[i];
        if (regs_allocated[reg])
            saved_regs[saved_count++] = reg;
    }
    stack_size = ((saved_count + 1) / 2) * 16;

    if (!is_output) {
        if (saved_count > 0) {
            gen_sub_imm(31, 31, stack_size, 1, 0);

            for (i = stack_off = 0; i < saved_count; ) {
                if (i + 1 < saved_count) {
                    gen_ldst_pair(ARM64_STP_X, saved_regs[i], saved_regs[i + 1],
                                  TREG_SP, stack_off, 3);
                    stack_off += 16;
                    i += 2;
                } else {
                    gen_ldst_imm(ARM64_STR_X, saved_regs[i], TREG_SP,
                                 stack_off, 3);
                    i++;
                }
            }
        }

        for (i = 0; i < nb_operands; i++) {
            op = &operands[i];
            if (op->reg >= 0) {
                if (op->is_memory) {
                    arm64_load_memory_operand_base(op->reg, op->vt);
                } else if (i >= nb_outputs || op->is_rw) {
                    load(op->reg, op->vt);
                }
            }
        }
    } else {
        for (i = 0; i < nb_outputs; i++) {
            op = &operands[i];
            if (op->reg >= 0) {
                if (op->is_memory)
                    continue;
                if ((op->vt->r & VT_VALMASK) == VT_LLOCAL) {
                    if (!op->is_memory) {
                        SValue sv;
                        sv = *op->vt;
                        sv.r = (sv.r & ~VT_VALMASK) | VT_LOCAL;
                        sv.type.t = VT_PTR;
                        load(out_reg, &sv);

                        sv = *op->vt;
                        sv.r = (sv.r & ~VT_VALMASK) | out_reg;
                        store(op->reg, &sv);
                    }
                } else {
                    store(op->reg, op->vt);
                }
            }
        }

        if (saved_count > 0) {
            for (i = stack_off = 0; i < saved_count; ) {
                if (i + 1 < saved_count) {
                    gen_ldst_pair(ARM64_LDP_X, saved_regs[i], saved_regs[i + 1],
                                  TREG_SP, stack_off, 3);
                    stack_off += 16;
                    i += 2;
                } else {
                    gen_ldst_imm(ARM64_LDR_X, saved_regs[i], TREG_SP,
                                 stack_off, 3);
                    i++;
                }
            }
            gen_add_imm(31, 31, stack_size, 1, 0);
        }
    }
}

ST_FUNC void asm_compute_constraints(ASMOperand *operands,
                                    int nb_operands, int nb_outputs,
                                    const uint8_t *clobber_regs,
                                    int *pout_reg)
{
    ASMOperand *op;
    int sorted_op[MAX_ASM_OPERANDS];
    int i, j, k, p1, p2, tmp, reg, c, reg_mask;
    const char *str;
    uint8_t regs_allocated[NB_ASM_REGS];

    for (i = 0; i < nb_operands; i++) {
        op = &operands[i];
        op->input_index = -1;
        op->ref_index = -1;
        op->reg = -1;
        op->is_memory = 0;
        op->is_rw = 0;
        op->is_llong = 0;
    }

    for (i = 0; i < nb_operands; i++) {
        op = &operands[i];
        str = op->constraint;
        str = skip_constraint_modifiers(str);
        if (isnum(*str) || *str == '[') {
            k = find_constraint(operands, nb_operands, str, NULL);
            if ((unsigned)k >= i || i < nb_outputs)
                tcc_error("invalid reference in constraint %d ('%s')", i, str);
            op->ref_index = k;
            if (operands[k].input_index >= 0)
                tcc_error("cannot reference twice the same operand");
            operands[k].input_index = i;
            op->priority = 5;
        } else if ((op->vt->r & VT_VALMASK) == VT_LOCAL
                   && op->vt->sym
                   && (reg = op->vt->sym->r & VT_VALMASK) < VT_CONST) {
            op->priority = 1;
            op->reg = reg;
        } else {
            op->priority = constraint_priority(str);
        }
    }

    for (i = 0; i < nb_operands; i++)
        sorted_op[i] = i;
    for (i = 0; i < nb_operands - 1; i++) {
        for (j = i + 1; j < nb_operands; j++) {
            p1 = operands[sorted_op[i]].priority;
            p2 = operands[sorted_op[j]].priority;
            if (p2 < p1) {
                tmp = sorted_op[i];
                sorted_op[i] = sorted_op[j];
                sorted_op[j] = tmp;
            }
        }
    }

    for (i = 0; i < NB_ASM_REGS; i++) {
        if (clobber_regs[i])
            regs_allocated[i] = REG_IN_MASK | REG_OUT_MASK;
        else
            regs_allocated[i] = 0;
    }

    for (i = 0; i < nb_operands; i++) {
        j = sorted_op[i];
        op = &operands[j];
        str = op->constraint;
        if (op->ref_index >= 0)
            continue;
        if (op->input_index >= 0) {
            reg_mask = REG_IN_MASK | REG_OUT_MASK;
        } else if (j < nb_outputs) {
            reg_mask = REG_OUT_MASK;
        } else {
            reg_mask = REG_IN_MASK;
        }
        if (op->reg >= 0) {
            if (is_reg_allocated(op->reg))
                tcc_error("asm regvar requests register that's taken already");
            reg = op->reg;
            goto reg_found;
        }
    try_next:
        c = *str++;
        switch (c) {
        case '=':
            goto try_next;
        case '+':
            op->is_rw = 1;
        case '&':
            if (j >= nb_outputs)
                tcc_error("'%c' modifier can only be applied to outputs", c);
            reg_mask = REG_IN_MASK | REG_OUT_MASK;
            goto try_next;
        case 'r':
            for (reg = 0; reg < 31; reg++) {
                if (arm64_int_reg_is_allocatable(reg)
                    && !is_reg_allocated(reg))
                    goto reg_found;
            }
            goto try_next;
        case 'w':
        case 'f':
            for (reg = ARM64_FREG_BASE; reg <= ARM64_FREG_LAST; reg++) {
                if (!is_reg_allocated(reg))
                    goto reg_found;
            }
            goto try_next;
        case 'x':
        case 'y':
            for (reg = ARM64_FREG_BASE; reg <= ARM64_FREG_LAST; reg++) {
                if (!is_reg_allocated(reg))
                    goto reg_found;
            }
            goto try_next;
        case 'm':
        case 'g':
            if (j < nb_outputs || c == 'm') {
                if (!arm64_prepare_memory_operand(op, regs_allocated))
                    goto try_next;
            }
            break;
        case 'Q':
            if (!arm64_memory_is_base_only(op->vt))
                goto try_next;
            if (!arm64_prepare_memory_operand(op, regs_allocated))
                goto try_next;
            break;
        case 'S':
            if ((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != (VT_CONST | VT_SYM))
                goto try_next;
            break;
        case 'U':
            if (str[0] != 'm' || str[1] != 'p')
                goto try_next;
            str += 2;
            if (!arm64_memory_is_pair_suitable(op->vt))
                goto try_next;
            if (!arm64_prepare_memory_operand(op, regs_allocated))
                goto try_next;
            break;
        case 'i':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL)) == VT_CONST))
                goto try_next;
            break;
        case 'I':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
                goto try_next;
            if (!is_valid_add_imm(op->vt->c.i))
                goto try_next;
            break;
        case 'J':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
                goto try_next;
            if (!is_valid_add_imm(-op->vt->c.i))
                goto try_next;
            break;
        case 'K':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
                goto try_next;
            if (!is_valid_logical_imm(op->vt->c.i, 32))
                goto try_next;
            break;
        case 'L':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
                goto try_next;
            if (!is_valid_logical_imm(op->vt->c.i, 64))
                goto try_next;
            break;
        case 'M':
        case 'N':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
                goto try_next;
            if (!is_valid_movw_imm(op->vt->c.i))
                goto try_next;
            break;
        case 'Z':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
                goto try_next;
            if (op->vt->c.i != 0)
                goto try_next;
            break;
        case 'n':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL)) == VT_CONST))
                goto try_next;
            break;
        default:
            tcc_error("asm constraint %d ('%s') could not be satisfied",
                       j, op->constraint);
            break;
        }
        if (op->input_index >= 0) {
            operands[op->input_index].reg = op->reg;
            operands[op->input_index].is_llong = op->is_llong;
        }
        continue;
    reg_found:
        op->is_llong = 0;
        op->reg = reg;
        regs_allocated[reg] |= reg_mask;
        if (op->input_index >= 0) {
            operands[op->input_index].reg = op->reg;
            operands[op->input_index].is_llong = op->is_llong;
        }
    }

    *pout_reg = -1;
    for (i = 0; i < nb_operands; i++) {
        op = &operands[i];
        if (op->reg >= 0 &&
            (op->vt->r & VT_VALMASK) == VT_LLOCAL &&
            !op->is_memory) {
            for (reg = 0; reg < 31; reg++) {
                if (!(regs_allocated[reg] & REG_OUT_MASK))
                    goto reg_found2;
            }
            tcc_error("could not find free output register for reloading");
        reg_found2:
            *pout_reg = reg;
            break;
        }
    }
}

/* Handle clobber list */
ST_FUNC void asm_clobber(uint8_t *clobber_regs, const char *str)
{
    int reg;

    if (!strcmp(str, "memory") ||
        !strcmp(str, "cc") ||
        !strcmp(str, "flags"))
        return;

    reg = arm64_parse_regvar(tok_alloc_const(str));
    if (reg == -1)
        tcc_error("invalid clobber register '%s'", str);
    clobber_regs[reg] = 1;
}

/* Parse register variable - this is the ST_FUNC that tcc.h expects */
ST_FUNC int asm_parse_regvar(int t)
{
    return arm64_parse_regvar(t);
}

/* ------------------------------------------------------------------ */
/* MSVC-style inline asm: the aarch64 path.
 *
 * The shared front end (msvc_asm_instr in tccasm.c) captures the
 * raw text of a __asm block or of a single __asm instruction and
 * hands the instruction lines here, one per line.  The lines are
 * written in this target's own assembler dialect (fused branch
 * mnemonics such as beq, not b.eq) and, once C variable operands
 * have been rewritten as described below, are assembled by this
 * target's own assembler through asm_ms_feed.  This parser is the
 * one and only path from this syntax to code: there is no retry
 * with another syntax and no silent fallback, and a name that
 * belongs to another target stops the compile with an error that
 * says so.
 *
 * Operand model (the register snapshot model of this face, unlike
 * the memory-direct model of the x86_64 face): a bare C variable
 * name stands for a register holding the variable's value.
 * Before the block, every variable the block names is loaded from
 * its home (frame slot or global) into an allocated snapshot
 * register; the name is rewritten to that register in the
 * assembled text; after the block, every value snapshot is stored
 * back to its home.  The register's width view is the variable's
 * C type: x for 8-byte values, w for the other integer sizes,
 * d for double, s for float.  An array or struct name stands for
 * its address (loaded like lea, never stored back), and a name
 * where an address is grammatically required (a branch target,
 * the symbol operand of adr/adrp, a bare load/store symbol)
 * keeps denoting the symbol itself.
 *
 * Consequences of the model, by design:
 *  - inside the block the register is the variable: a write to
 *    the variable's memory through a pointer, or by a function
 *    the block calls, is not seen by later reads of the name,
 *    and the store-back after the block overwrites it;
 *  - a snapshot register is never one the block text names
 *    itself: the compiler scans the whole block for register
 *    names before allocating, and allocates around them;
 *  - snapshot registers come from the callee-saved set first
 *    (x19-x23), then -- only when the block contains no call --
 *    from the caller-saved set (x0-x15; x16-x18 are never used:
 *    the code generator's own address materialisation and the
 *    platform ABI reserve them).  Floating-point snapshots use
 *    v0-v7 and likewise require a call-free block.  The
 *    callee-saved registers the block uses, its own or the
 *    snapshots', are saved before the block and restored after
 *    it by the compiler, never by hand in the block;
 *  - sp and x29 (the frame base this compiler addresses locals
 *    through) may not be an instruction's first operand in the
 *    block: the snapshot machinery itself works through them.
 */

#define MS_TNAME "aarch64"

/* ----- text helpers ----- */

static void ms_lower(char *buf)
{
    for (; *buf; buf++)
        if (*buf >= 'A' && *buf <= 'Z')
            *buf += 'a' - 'A';
}

static int ms_id0(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           c == '_' || c == '$';
}

static int ms_idc(int c)
{
    return ms_id0(c) || (c >= '0' && c <= '9');
}

/* ----- other-architecture hints for diagnostics ----- */

/* If NAME is a register or instruction name of another target,
   return that target's name ("x86_64" / "RISC-V"), else NULL.
   Used only to make wrong-architecture errors explicit; the name
   is an error either way. */
static const char *ms_other_arch(const char *name)
{
    static const char *const x86_regs[] = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
        "ax", "cx", "dx", "bx", "si", "di",
        "al", "cl", "dl", "bl", "ah", "ch", "dh", "bh",
        "spl", "bpl", "sil", "dil", "rip", "eip", NULL
    };
    static const char *const x86_ops[] = {
        "movabs", "lea", "xchg", "xadd", "pushf", "popf", "pusha",
        "popa", "loop", "loope", "loopne", "enter", "leave",
        "cpuid", "rdtsc", "rdtscp", "syscall", "sysenter", "int",
        "into", "iret", "bsr", "bsf", "imul", "idiv", "div",
        "sal", "shl", "shr", "sar", "rol", "ror", "rcl", "rcr",
        "lodsb", "lodsw", "lodsd", "lodsq", "stosb", "stosw",
        "stosd", "stosq", "movsb", "movsw", "movsq", "cmpsb",
        "cmpsw", "scasb", "scasw", "insb", "insw", "insd",
        "outsb", "outsw", "outsd", "in", "out", "jmp", "call",
        "retf", NULL
    };
    static const char *const x86_cc[] = {
        "e", "ne", "a", "ae", "b", "be", "g", "ge", "l", "le",
        "o", "no", "s", "ns", "p", "np", "cxz", "ecxz", "rcxz",
        NULL
    };
    static const char *const rv_regs[] = {
        "zero", "ra", "gp", "tp",
        "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
        "t0", "t1", "t2", "t3", "t4", "t5", "t6",
        "fa0", "fa1", "fa2", "fa3", "fa4", "fa5", "fa6", "fa7",
        "fs0", "fs1", "fs2", "fs3", "fs4", "fs5", "fs6", "fs7",
        "fs8", "fs9", "fs10", "fs11",
        "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7",
        "ft8", "ft9", "ft10", "ft11", NULL
    };
    static const char *const rv_ops[] = {
        "addi", "addiw", "slti", "sltiu", "xori", "ori", "andi",
        "slli", "srli", "srai", "slliw", "srliw", "sraiw", "lui",
        "auipc", "jal", "jalr", "lb", "lh", "lw", "ld", "sb",
        "sh", "sw", "sd", "lbu", "lhu", "lwu", "mv", "li", "la",
        "ecall", "ebreak", "fence", "csrrw", "csrrs", "csrrc",
        "csrr", "csrw", "mulh", "mulhsu", "mulhu", "rem", "remu",
        "divu", "divw", "remw", "remuw", "addw", "subw", "sllw",
        "srlw", "sraw", NULL
    };
    const char *const *tab;
    char *e;
    long v;

    /* x86_64: r8-r15 with an optional b/w/d suffix */
    if (name[0] == 'r' && name[1] >= '0' && name[1] <= '9') {
        v = strtol(name + 1, &e, 10);
        if (v >= 8 && v <= 15 && (*e == '\0' ||
            (e[1] == '\0' && (*e == 'b' || *e == 'w' || *e == 'd'))))
            return "an x86_64";
    }
    /* x86_64: xmm/ymm/zmm and mm register files */
    if ((name[0] == 'x' || name[0] == 'y' || name[0] == 'z') &&
        name[1] == 'm' && name[2] == 'm' && name[3]) {
        v = strtol(name + 3, &e, 10);
        if (*e == '\0' && v >= 0 && v <= 31)
            return "an x86_64";
    }
    if (name[0] == 'm' && name[1] == 'm' && name[2]) {
        v = strtol(name + 2, &e, 10);
        if (*e == '\0' && v >= 0 && v <= 7)
            return "an x86_64";
    }
    /* x86_64: the jcc / setcc / cmovcc families */
    if ((name[0] == 'j' && name[1]) ||
        (!strncmp(name, "set", 3) && name[3]) ||
        (!strncmp(name, "cmov", 4) && name[4])) {
        const char *cc = name[0] == 'j' ? name + 1 :
                         name[0] == 's' ? name + 3 : name + 4;
        for (tab = x86_cc; *tab; tab++)
            if (!strcmp(cc, *tab))
                return "an x86_64";
    }
    /* RISC-V: f0-f31 are its FP registers (aarch64 has none named
       f), x31 is its alone (aarch64 has sp/zr there), and the
       ft/fs/fa ABI names are its alone */
    if (name[0] == 'f' && name[1]) {
        v = strtol(name + 1, &e, 10);
        if (*e == '\0' && v >= 0 && v <= 31)
            return "a RISC-V";
    }
    if (!strcmp(name, "x31"))
        return "a RISC-V";
    if (name[0] == 'f' && (name[1] == 't' || name[1] == 's' ||
                           name[1] == 'a') && name[2]) {
        v = strtol(name + 2, &e, 10);
        if (*e == '\0' && v >= 0 && v <= 11)
            return "a RISC-V";
    }
    for (tab = x86_regs; *tab; tab++)
        if (!strcmp(name, *tab))
            return "an x86_64";
    for (tab = x86_ops; *tab; tab++)
        if (!strcmp(name, *tab))
            return "an x86_64";
    for (tab = rv_regs; *tab; tab++)
        if (!strcmp(name, *tab))
            return "a RISC-V";
    for (tab = rv_ops; *tab; tab++)
        if (!strcmp(name, *tab))
            return "a RISC-V";
    return NULL;
}

/* Fail for a name that is not valid on this target, saying so. */
static void ms_fail_name(const char *name, const char *what)
{
    const char *arch = ms_other_arch(name);
    if (arch)
        tcc_error("'%s' is %s %s, but the target here is %s: "
                  "MSVC-style asm is assembled with the target's own "
                  "instruction set only", name, arch, what, MS_TNAME);
    tcc_error("unknown %s '%s' in MSVC-style asm for target %s",
              what, name, MS_TNAME);
}

/* ----- registers of this target ----- */

/* If NAME (already lowercased) is an aarch64 register, return 1
   and set *fp (0 = general file, 1 = FP/SIMD file) and *phys
   (the hardware register number; 31 stands for sp and for the
   zero register views). */
static int ms_reg_lookup(const char *name, int *fp, int *phys)
{
    char *e;
    long v;
    if (!strcmp(name, "sp") || !strcmp(name, "xzr") ||
        !strcmp(name, "wzr")) {
        *fp = 0;
        *phys = 31;
        return 1;
    }
    if ((name[0] == 'x' || name[0] == 'w') && name[1]) {
        v = strtol(name + 1, &e, 10);
        if (*e == '\0' && v >= 0 && v <= 30) {
            *fp = 0;
            *phys = (int)v;
            return 1;
        }
        return 0;
    }
    if ((name[0] == 'v' || name[0] == 'q' || name[0] == 'd' ||
         name[0] == 's' || name[0] == 'h' || name[0] == 'b') &&
        name[1]) {
        v = strtol(name + 1, &e, 10);
        if (*e == '\0' && v >= 0 && v <= 31) {
            *fp = 1;
            *phys = (int)v;
            return 1;
        }
        return 0;
    }
    return 0;
}

/* ----- C symbols ----- */

/* Resolve the C symbol behind a name for operand purposes.
   Returns the Sym when the name denotes a C variable (local,
   parameter or global), a function, or an enum constant; sets
   *kind to 'l' (frame slot), 'g' (global variable), 'f'
   (function) or 'c' (enum constant).  Returns NULL otherwise. */
static Sym *ms_c_sym(const char *name, int *kind)
{
    int v = tok_alloc_const(name);
    Sym *s = sym_find(v);
    if (!s || (s->type.t & VT_TYPEDEF))
        return NULL;
    if ((s->r & VT_VALMASK) == VT_LOCAL) {
        *kind = 'l';
        return s;
    }
    if ((s->type.t & VT_BTYPE) == VT_FUNC) {
        *kind = 'f';
        return s;
    }
    if (IS_ENUM_VAL(s->type.t)) {
        /* an enum constant: its ->c is the value's low half, not
           an ELF symbol index, so this must precede the elfsym
           test */
        *kind = 'c';
        return s;
    }
    if (elfsym(s)) {
        *kind = 'g';
        return s;
    }
    if ((s->r & VT_VALMASK) == VT_CONST) {
        *kind = 'c';
        return s;
    }
    if ((s->r & VT_VALMASK) < VT_CONST)
        tcc_error("'%s' is held in a register and has no memory "
                  "home to snapshot (MSVC-style asm for target %s)",
                  name, MS_TNAME);
    return NULL;
}

/* ----- block state ----- */

typedef struct MSVar {
    Sym *sym;
    int kind;     /* 'l' frame slot, 'g' global */
    int addr;     /* address snapshot: register holds &var, no store-back */
    int fp;       /* FP register file */
    int phys;     /* allocated hardware register number */
    int tccreg;   /* register index for load()/store() */
    char regname[12];
    char name[64];
} MSVar;

typedef struct MSBlock {
    MSVar *vars;
    int nb_vars, cap_vars;
    uint32_t used_gp;   /* general registers the block text names */
    uint32_t used_fp;   /* FP/SIMD registers the block text names */
    int has_call;
    int *labels;        /* token ids of the block's labels */
    int nb_labels, cap_labels;
} MSBlock;

typedef struct MSAtom {
    char text[80];  /* emission text ("" while a variable is pending) */
    char low[80];   /* lowercased spelling, for word atoms */
    int kind;       /* 'w' word, 'n' number, 'l' literal, 'p' punct */
    int group;      /* operand group index; -1 for the mnemonic */
    int var;        /* MSVar index, or -1 */
} MSAtom;

typedef struct MSLine {
    MSAtom *atoms;
    int nb_atoms;
    int label;          /* token id of a label defined here, or 0 */
    char label_text[80];
    int mnem;           /* atom index of the mnemonic, or -1 */
    char mnem_low[80];  /* lowercased mnemonic */
    int last_group;
} MSLine;

static void ms_block_add_label(MSBlock *b, int v)
{
    int i;
    for (i = 0; i < b->nb_labels; i++)
        if (b->labels[i] == v)
            return;
    if (b->nb_labels >= b->cap_labels) {
        b->cap_labels = b->cap_labels ? b->cap_labels * 2 : 16;
        b->labels = tcc_realloc(b->labels,
                                sizeof(int) * b->cap_labels);
    }
    b->labels[b->nb_labels++] = v;
}

static int ms_label_known(MSBlock *b, int v)
{
    int i;
    for (i = 0; i < b->nb_labels; i++)
        if (b->labels[i] == v)
            return 1;
    return asm_ms_label_defined(v);
}

/* Find or register the snapshot variable for Sym S (kind 'l' or
   'g'); returns its index in the block's table.  The class rules
   of the snapshot model are enforced here, by name. */
static int ms_block_var(MSBlock *b, Sym *s, int kind,
                        const char *name)
{
    MSVar *v;
    CType *t = &s->type;
    int i, bt, addr = 0, fp = 0;

    for (i = 0; i < b->nb_vars; i++)
        if (b->vars[i].sym == s)
            return i;
    if (t->t & VT_VOLATILE)
        tcc_error("volatile variable '%s' cannot be used in "
                  "MSVC-style asm for target %s: its accesses are "
                  "the operation itself, and a register snapshot "
                  "would add and drop accesses", name, MS_TNAME);
    if (t->t & VT_TLS)
        tcc_error("thread-local variable '%s' cannot be used in "
                  "MSVC-style asm for target %s", name, MS_TNAME);
    if (t->t & VT_ARRAY) {
        addr = 1;
    } else {
        bt = t->t & VT_BTYPE;
        if (bt == VT_STRUCT)
            addr = 1;
        else if (bt == VT_FLOAT || bt == VT_DOUBLE)
            fp = 1;
        else if (bt != VT_BOOL && bt != VT_BYTE && bt != VT_SHORT &&
                 bt != VT_INT && bt != VT_LONG && bt != VT_LLONG &&
                 bt != VT_PTR && bt != VT_ENUM)
            tcc_error("variable '%s' has no register snapshot form "
                      "in MSVC-style asm for target %s (only integer, "
                      "pointer, float and double variables have one; "
                      "an array or struct name stands for its "
                      "address)", name, MS_TNAME);
    }
    if (b->nb_vars >= b->cap_vars) {
        b->cap_vars = b->cap_vars ? b->cap_vars * 2 : 16;
        b->vars = tcc_realloc(b->vars, sizeof(MSVar) * b->cap_vars);
    }
    v = &b->vars[b->nb_vars];
    memset(v, 0, sizeof(*v));
    v->sym = s;
    v->kind = kind;
    v->addr = addr;
    v->fp = fp;
    v->phys = -1;
    snprintf(v->name, sizeof(v->name), "%s", name);
    return b->nb_vars++;
}

/* Extract a leading "name:" label definition from a block line.
   Returns the label token id (0 when the line has none) and sets
   *rest to the remainder of the line after the colon. */
static int ms_split_label(const char *line, const char **rest)
{
    const char *p = line, *q;
    char name[128];
    int n;
    *rest = line;
    while (*p == ' ' || *p == '\t')
        p++;
    if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')
          || *p == '_' || *p == '.' || *p == '$'))
        return 0;
    q = p;
    while ((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z')
           || (*q >= '0' && *q <= '9') || *q == '_' || *q == '.'
           || *q == '$')
        q++;
    n = (int)(q - p);
    while (*q == ' ' || *q == '\t')
        q++;
    if (*q != ':' || n <= 0 || n >= (int)sizeof(name))
        return 0;
    memcpy(name, p, n);
    name[n] = '\0';
    *rest = q + 1;
    return tok_alloc_const(name);
}

/* ----- mnemonic classes ----- */

static int ms_in_list(const char *w, const char *const *list)
{
    for (; *list; list++)
        if (!strcmp(w, *list))
            return 1;
    return 0;
}

static int ms_is_branch(const char *mn)
{
    static const char *const tab[] = {
        "b", "bl", "br", "blr", "ret", "cbz", "cbnz", "tbz",
        "tbnz", "beq", "bne", "bcs", "bhs", "bcc", "blo", "bmi",
        "bpl", "bvs", "bvc", "bhi", "bls", "bge", "blt", "bgt",
        "ble", NULL
    };
    return ms_in_list(mn, tab);
}

static int ms_is_call(const char *mn)
{
    static const char *const tab[] = {
        "bl", "blr", "svc", "hvc", "smc", NULL
    };
    return ms_in_list(mn, tab);
}

static int ms_is_ldst(const char *mn)
{
    static const char *const tab[] = {
        "ldr", "ldrb", "ldrh", "ldrsb", "ldrsh", "ldrsw", "str",
        "strb", "strh", "ldp", "stp", "ldpsw", "ldur", "ldurb",
        "ldurh", "ldursb", "ldursh", "ldursw", "stur", "sturb",
        "sturh", "ldxr", "stxr", "ldaxr", "stlxr", NULL
    };
    return ms_in_list(mn, tab);
}

static int ms_is_addr_mn(const char *mn)
{
    return !strcmp(mn, "adr") || !strcmp(mn, "adrp");
}

/* Instructions whose first operand is only read (a store's data
   operand, a compare's input, a branch's target register): the
   sp/x29 first-operand guard does not apply to them. */
static int ms_first_op_readonly(const char *mn)
{
    static const char *const tab[] = {
        "str", "strb", "strh", "stp", "cmp", "cmn", "tst", "msr",
        NULL
    };
    return ms_in_list(mn, tab) || ms_is_branch(mn);
}

/* ----- line processing ----- */

/* Classify one word atom.  CTX is 0 for a value position (a
   variable stands for its snapshot register) and 1 for an address
   position (a name keeps denoting the symbol itself).  Fills the
   atom's emission text, or its variable index. */
static void ms_classify_word(MSBlock *b, MSAtom *a, int ctx)
{
    int fp, phys, v, kind = 0;
    Sym *s;

    if (ms_reg_lookup(a->low, &fp, &phys)) {
        if (fp)
            b->used_fp |= 1u << phys;
        else
            b->used_gp |= 1u << phys;
        snprintf(a->text, sizeof(a->text), "%s", a->low);
        return;
    }
    v = tok_alloc_const(a->text);
    s = ms_c_sym(a->text, &kind);
    if (s) {
        if (kind == 'f') {
            /* a function name denotes its address: keep it */
            return;
        }
        if (kind == 'c') {
            snprintf(a->text, sizeof(a->text), "%lld",
                     (long long)s->enum_val);
            return;
        }
        /* a variable */
        if (ctx == 1)
            return; /* the name denotes the symbol's address */
        a->var = ms_block_var(b, s, kind, a->text);
        a->text[0] = '\0';
        return;
    }
    if (ms_label_known(b, v))
        return; /* a label name: the assembler resolves it */
    if (tok_alloc_const(a->low) < tok_predefined_end) {
        /* a word of this target's own assembler (a shift or
           condition name, a system register, a barrier option) */
        snprintf(a->text, sizeof(a->text), "%s", a->low);
        return;
    }
    ms_fail_name(a->low, "name");
}

/* Atomise one block line (after its label, if any, was split
   off), classify its words, and record everything the emission
   phase needs.  Nothing is emitted here: a parse error anywhere
   in the block aborts the compile before any code exists. */
static void ms_process_line(MSBlock *b, const char *text, MSLine *ln)
{
    const char *p = text;
    int cap = 0, depth = 0, group = -1, i;
    /* the caller has already split this line's label into the
       MSLine; the memset below must not lose it */
    int label = ln->label;
    char label_text[sizeof(ln->label_text)];

    snprintf(label_text, sizeof(label_text), "%s", ln->label_text);
    memset(ln, 0, sizeof(*ln));
    ln->label = label;
    snprintf(ln->label_text, sizeof(ln->label_text), "%s",
             label_text);
    ln->mnem = -1;
    ln->last_group = -1;
    for (;;) {
        MSAtom *a;
        char c;
        while (*p == ' ' || *p == '\t' || *p == '\r')
            p++;
        if (!*p)
            break;
        if (ln->nb_atoms >= cap) {
            cap = cap ? cap * 2 : 24;
            ln->atoms = tcc_realloc(ln->atoms,
                                    sizeof(MSAtom) * cap);
        }
        a = &ln->atoms[ln->nb_atoms];
        memset(a, 0, sizeof(*a));
        a->var = -1;
        a->group = group;
        c = *p;
        if (ms_id0((unsigned char)c)) {
            const char *q = p;
            int n = 0;
            while (ms_idc((unsigned char)*q)) {
                if (n < (int)sizeof(a->text) - 1)
                    a->text[n++] = *q;
                q++;
            }
            a->text[n] = '\0';
            snprintf(a->low, sizeof(a->low), "%s", a->text);
            ms_lower(a->low);
            a->kind = 'w';
            p = q;
        } else if (c >= '0' && c <= '9') {
            const char *q = p;
            int n = 0;
            while ((*q >= '0' && *q <= '9') ||
                   (*q >= 'a' && *q <= 'z') ||
                   (*q >= 'A' && *q <= 'Z') ||
                   *q == '.' || *q == '_') {
                if (n < (int)sizeof(a->text) - 1)
                    a->text[n++] = *q;
                q++;
            }
            a->text[n] = '\0';
            a->kind = 'n';
            p = q;
        } else if (c == '\'' || c == '"') {
            const char *q = p + 1;
            int n = 0;
            a->text[n++] = c;
            while (*q && *q != c) {
                if (*q == '\\' && q[1]) {
                    if (n < (int)sizeof(a->text) - 2) {
                        a->text[n++] = *q;
                        a->text[n++] = q[1];
                    }
                    q += 2;
                } else {
                    if (n < (int)sizeof(a->text) - 1)
                        a->text[n++] = *q;
                    q++;
                }
            }
            if (*q == c) {
                if (n < (int)sizeof(a->text) - 1)
                    a->text[n++] = c;
                q++;
            }
            a->text[n] = '\0';
            a->kind = 'l';
            p = q;
        } else {
            a->text[0] = c;
            a->text[1] = '\0';
            a->kind = 'p';
            p++;
            if (c == '[' || c == '(')
                depth++;
            else if (c == ']' || c == ')')
                depth--;
            else if (c == ',' && depth == 0 && ln->mnem >= 0)
                group++;
        }
        ln->nb_atoms++;
        if (ln->mnem < 0 && a->kind == 'w') {
            ln->mnem = ln->nb_atoms - 1;
            a->group = -1;
            group = 0;
            snprintf(ln->mnem_low, sizeof(ln->mnem_low), "%s",
                     a->low);
        }
        if (a->group > ln->last_group)
            ln->last_group = a->group;
    }

    if (ln->mnem < 0)
        return; /* a label-only or blank line */

    /* the mnemonic itself */
    {
        MSAtom *a = &ln->atoms[ln->mnem];
        int v = tok_alloc_const(a->low);
        if (v >= tok_predefined_end)
            ms_fail_name(a->low, "instruction");
        snprintf(a->text, sizeof(a->text), "%s", a->low);
        if (ms_is_call(ln->mnem_low))
            b->has_call = 1;
    }

    /* operand words */
    {
        int is_branch = ms_is_branch(ln->mnem_low);
        int is_ldst = ms_is_ldst(ln->mnem_low);
        int is_addr_mn = ms_is_addr_mn(ln->mnem_low);
        int readonly_first = ms_first_op_readonly(ln->mnem_low);
        int g, cnt[64];
        memset(cnt, 0, sizeof(cnt));
        for (i = 0; i < ln->nb_atoms; i++)
            if (ln->atoms[i].group >= 0 && ln->atoms[i].group < 64)
                cnt[ln->atoms[i].group]++;
        for (i = 0; i < ln->nb_atoms; i++) {
            MSAtom *a = &ln->atoms[i];
            int ctx = 0;
            if (a->kind != 'w' || i == ln->mnem)
                continue;
            g = a->group;
            /* a word right after ':' is a relocation modifier
               (:lo12:), and the word after that modifier is the
               symbol it applies to */
            if (i > 0 && ln->atoms[i - 1].kind == 'p' &&
                ln->atoms[i - 1].text[0] == ':') {
                if (i > 2 && ln->atoms[i - 2].kind == 'w' &&
                    ln->atoms[i - 3].kind == 'p' &&
                    ln->atoms[i - 3].text[0] == ':')
                    ctx = 1;
                else {
                    snprintf(a->text, sizeof(a->text), "%s",
                             a->low);
                    continue;
                }
            } else if (i > 0 && ln->atoms[i - 1].kind == 'p' &&
                       ln->atoms[i - 1].text[0] == '=') {
                ctx = 1; /* ldr x0, =sym */
            } else if (is_branch && g == ln->last_group &&
                       g >= 0 && cnt[g] == 1) {
                ctx = 1; /* the branch target */
            } else if (is_addr_mn && g == 1) {
                /* the symbol operand of adr/adrp: only its first
                   word is the symbol */
                int j, first = 1;
                for (j = ln->mnem + 1; j < i; j++)
                    if (ln->atoms[j].group == 1 &&
                        ln->atoms[j].kind == 'w')
                        first = 0;
                if (first)
                    ctx = 1;
            } else if (is_ldst && g >= 1 && cnt[g] == 1) {
                ctx = 1; /* a bare load/store symbol */
            }
            /* the frame-base guard: sp and x29 may not be an
               instruction's first operand (the snapshot machinery
               addresses locals through x29 and keeps its save
               area under sp) */
            if (ctx == 0 && g == 0 && !readonly_first) {
                int j, first = 1, fp2, phys2;
                for (j = ln->mnem + 1; j < i; j++)
                    if (ln->atoms[j].group == 0)
                        first = 0;
                if (first && ms_reg_lookup(a->low, &fp2, &phys2) &&
                    !fp2 && (phys2 == 29 ||
                             (phys2 == 31 &&
                              !strcmp(a->low, "sp"))))
                    tcc_error("register '%s' may not be the first "
                              "operand of an instruction in "
                              "MSVC-style asm for target %s: the "
                              "snapshot machinery works through it",
                              a->low, MS_TNAME);
            }
            ms_classify_word(b, a, ctx);
        }
    }
}

/* ----- emission ----- */

static void ms_var_svalue(MSVar *v, SValue *sv, int lval)
{
    memset(sv, 0, sizeof(*sv));
    sv->type = v->sym->type;
    sv->sym = v->sym;
    sv->r = v->kind == 'l' ? VT_LOCAL : (VT_CONST | VT_SYM);
    if (lval)
        sv->r |= VT_LVAL;
    if (v->kind == 'l')
        sv->c.i = v->sym->c;
}

/* Assemble one MSVC-style block: LINES are the instruction lines
   of one block (or the single line of a single-line form).  The
   block's labels are collected from the lines before parsing and
   defined, in order, by the assembler itself while the lines are
   fed to it.  Two passes: first parse every line (collecting the
   variables to snapshot and the registers the text names, so a
   parse error leaves no code behind), then emit -- save the
   callee-saved registers in play, load the snapshots, feed the
   lines, store the snapshots back, restore. */
ST_FUNC void asm_ms_block(TCCState *s1, char **lines, int nb_lines,
                          int *line_nos)
{
    MSBlock b;
    MSLine *bl;
    int i, j, n;
    uint32_t alloc_gp = 0, alloc_fp = 0;
    int saved[10], n_saved = 0;
    /* feeding lines to the assembler runs its lexer to EOF on a
       side buffer, which clobbers the C token the front end had
       already fetched past this block: save it and put it back
       before returning */
    int saved_tok = tok;
    CValue saved_tokc = tokc;
    /* snapshot pools: callee-saved first, then caller-saved;
       x16-x18 are never used (the code generator's address
       materialisation and the platform ABI reserve them), and
       load()/store() work through x30, which is in neither pool */
    static const int gp_cs[] = { 19, 20, 21, 22, 23 };
    static const int gp_cl[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
                                 10, 11, 12, 13, 14, 15 };

    memset(&b, 0, sizeof(b));
    bl = tcc_mallocz(sizeof(MSLine) * (nb_lines > 0 ? nb_lines : 1));

    /* first collect the block's labels, so forward jumps resolve */
    for (i = 0; i < nb_lines; i++) {
        const char *rest;
        bl[i].label = ms_split_label(lines[i], &rest);
        if (bl[i].label) {
            const char *nm = get_tok_str(bl[i].label, NULL);
            snprintf(bl[i].label_text, sizeof(bl[i].label_text),
                     "%s", nm);
            ms_block_add_label(&b, bl[i].label);
        }
    }
    /* then parse every line */
    for (i = 0; i < nb_lines; i++) {
        const char *rest;
        file->line_num = line_nos[i];
        ms_split_label(lines[i], &rest);
        ms_process_line(&b, rest, &bl[i]);
    }

    /* allocate the snapshot registers, around every register the
       block text names itself */
    for (i = 0; i < b.nb_vars; i++) {
        MSVar *v = &b.vars[i];
        if (v->fp) {
            if (b.has_call)
                tcc_error("floating-point variable '%s' cannot be "
                          "snapshotted in an __asm block that "
                          "contains a call, for target %s: this "
                          "compiler has no call-saved floating-point "
                          "register to hold it", v->name, MS_TNAME);
            for (j = 0; j < 8; j++)
                if (!(b.used_fp & (1u << j)) &&
                    !(alloc_fp & (1u << j)))
                    break;
            if (j == 8)
                tcc_error("too many distinct floating-point "
                          "variables in one __asm block for target "
                          "%s", MS_TNAME);
            alloc_fp |= 1u << j;
            v->phys = j;
            v->tccreg = ARM64_FREG_BASE + j;
            snprintf(v->regname, sizeof(v->regname), "%c%d",
                     (v->sym->type.t & VT_BTYPE) == VT_DOUBLE
                         ? 'd' : 's', j);
        } else {
            int align, sz = type_size(&v->sym->type, &align);
            v->phys = -1;
            for (j = 0; j < 5; j++)
                if (!(b.used_gp & (1u << gp_cs[j])) &&
                    !(alloc_gp & (1u << gp_cs[j]))) {
                    v->phys = gp_cs[j];
                    break;
                }
            if (v->phys < 0 && !b.has_call)
                for (j = 0; j < 16; j++)
                    if (!(b.used_gp & (1u << gp_cl[j])) &&
                        !(alloc_gp & (1u << gp_cl[j]))) {
                        v->phys = gp_cl[j];
                        break;
                    }
            if (v->phys < 0)
                tcc_error("too many distinct C variables in one "
                          "__asm block for target %s (the snapshot "
                          "register pool is exhausted)", MS_TNAME);
            alloc_gp |= 1u << v->phys;
            /* load()/store() take this compiler's register
               indices: x0-x18 are their own, x19-x23 are the
               regcache indices TREG_CS19.. (28..32) */
            v->tccreg = v->phys <= 18 ? v->phys
                                      : 28 + (v->phys - 19);
            snprintf(v->regname, sizeof(v->regname), "%c%d",
                     (v->addr || sz == 8) ? 'x' : 'w', v->phys);
        }
    }

    /* the callee-saved registers in play -- named by the block
       text or holding a snapshot -- are saved and restored by the
       compiler around the block */
    for (i = 19; i <= 29; i++)
        if ((b.used_gp & (1u << i)) || (alloc_gp & (1u << i)))
            saved[n_saved++] = i;

    /* emit: saves, snapshot loads, the lines themselves, snapshot
       stores, restores */
    if (n_saved > 0) {
        int stack_size = ((n_saved + 1) / 2) * 16;
        int off = 0;
        gen_sub_imm(TREG_SP, TREG_SP, stack_size, 1, 0);
        for (i = 0; i < n_saved; ) {
            if (i + 1 < n_saved) {
                gen_ldst_pair(ARM64_STP_X, saved[i], saved[i + 1],
                              TREG_SP, off, 3);
                off += 16;
                i += 2;
            } else {
                gen_ldst_imm(ARM64_STR_X, saved[i], TREG_SP, off, 3);
                i++;
            }
        }
    }
    for (i = 0; i < b.nb_vars; i++) {
        SValue sv;
        ms_var_svalue(&b.vars[i], &sv, !b.vars[i].addr);
        load(b.vars[i].tccreg, &sv);
    }
    for (i = 0; i < nb_lines; i++) {
        CString out;
        if (!bl[i].label && bl[i].nb_atoms == 0)
            continue;
        file->line_num = line_nos[i];
        cstr_new_s(&out);
        if (bl[i].label) {
            cstr_cat(&out, bl[i].label_text, -1);
            cstr_cat(&out, ":", 1);
        }
        for (j = 0; j < bl[i].nb_atoms; j++) {
            MSAtom *a = &bl[i].atoms[j];
            const char *t = a->var >= 0 ? b.vars[a->var].regname
                                        : a->text;
            if (j > 0 || bl[i].label)
                cstr_cat(&out, " ", 1);
            cstr_cat(&out, t, -1);
        }
        cstr_cat(&out, "\n", -1); /* the assembler wants the line
                                     terminated */
        cstr_cat(&out, "", 1); /* NUL-terminate */
        asm_ms_feed(s1, out.data, line_nos[i]);
        cstr_free_s(&out);
    }
    for (i = 0; i < b.nb_vars; i++) {
        SValue sv;
        if (b.vars[i].addr)
            continue;
        ms_var_svalue(&b.vars[i], &sv, 1);
        store(b.vars[i].tccreg, &sv);
    }
    if (n_saved > 0) {
        int stack_size = ((n_saved + 1) / 2) * 16;
        int off = 0;
        for (i = 0; i < n_saved; ) {
            if (i + 1 < n_saved) {
                gen_ldst_pair(ARM64_LDP_X, saved[i], saved[i + 1],
                              TREG_SP, off, 3);
                off += 16;
                i += 2;
            } else {
                gen_ldst_imm(ARM64_LDR_X, saved[i], TREG_SP, off, 3);
                i++;
            }
        }
        gen_add_imm(TREG_SP, TREG_SP, stack_size, 1, 0);
    }

    tok = saved_tok;
    tokc = saved_tokc;

    for (i = 0; i < nb_lines; i++)
        tcc_free(bl[i].atoms);
    tcc_free(bl);
    tcc_free(b.vars);
    tcc_free(b.labels);
    (void)n;
}

/*************************************************************/
#endif /* ndef TARGET_DEFS_ONLY */
