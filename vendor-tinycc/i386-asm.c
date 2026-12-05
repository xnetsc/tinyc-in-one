/*
 *  i386 specific functions for TCC assembler
 *
 *  Copyright (c) 2001, 2002 Fabrice Bellard
 *  Copyright (c) 2009 Frédéric Feret (x86_64 support)
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#define USING_GLOBALS
#include "tcc.h"

#define MAX_OPERANDS 3

#define TOK_ASM_first TOK_ASM_clc
#define TOK_ASM_last TOK_ASM_emms
#define TOK_ASM_alllast TOK_ASM_subps

#define OPC_B          0x01  /* only used with OPC_WL */
#define OPC_WL         0x02  /* accepts w, l or no suffix */
#define OPC_BWL        (OPC_B | OPC_WL) /* accepts b, w, l or no suffix */
#define OPC_REG        0x04 /* register is added to opcode */
#define OPC_MODRM      0x08 /* modrm encoding */

#define OPCT_MASK      0x70
#define OPC_FWAIT      0x10 /* add fwait opcode */
#define OPC_SHIFT      0x20 /* shift opcodes */
#define OPC_ARITH      0x30 /* arithmetic opcodes */
#define OPC_FARITH     0x40 /* FPU arithmetic opcodes */
#define OPC_TEST       0x50 /* test opcodes */
#define OPC_0F01       0x60 /* 0x0f01XX (group 7, XX is 2nd opcode,
                               no operands and unstructured mod/rm) */
#define OPCT_IS(v,i) (((v) & OPCT_MASK) == (i))

#define OPC_0F        0x100 /* Is secondary map (0x0f prefix) */
#define OPC_48        0x200 /* Always has REX prefix */
#ifdef TCC_TARGET_X86_64
# define OPC_WLQ     0x1000  /* accepts w, l, q or no suffix */
# define OPC_BWLQ    (OPC_B | OPC_WLQ) /* accepts b, w, l, q or no suffix */
# define OPC_WLX     OPC_WLQ
# define OPC_BWLX    OPC_BWLQ
#else
# define OPC_WLX     OPC_WL
# define OPC_BWLX    OPC_BWL
#endif

#define OPC_GROUP_SHIFT 13

/* in order to compress the operand type, we use specific operands and
   we or only with EA  */
enum {
    OPT_REG8=0, /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_REG16,  /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_REG32,  /* warning: value is hardcoded from TOK_ASM_xxx */
#ifdef TCC_TARGET_X86_64
    OPT_REG64,  /* warning: value is hardcoded from TOK_ASM_xxx */
#endif
    OPT_MMX,    /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_SSE,    /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_CR,     /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_TR,     /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_DB,     /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_SEG,
    OPT_ST,
#ifdef TCC_TARGET_X86_64
    OPT_REG8_LOW, /* %spl,%bpl,%sil,%dil, encoded like ah,ch,dh,bh, but
		     with REX prefix, not used in insn templates */
#endif
    OPT_IM8,
    OPT_IM8S,
    OPT_IM16,
    OPT_IM32,
#ifdef TCC_TARGET_X86_64
    OPT_IM64,
#endif
    OPT_EAX,    /* %al, %ax, %eax or %rax register */
    OPT_ST0,    /* %st(0) register */
    OPT_CL,     /* %cl register */
    OPT_DX,     /* %dx register */
    OPT_ADDR,   /* OP_EA with only offset */
    OPT_INDIR,  /* *(expr) */
    /* composite types */
    OPT_COMPOSITE_FIRST,
    OPT_IM,     /* IM8 | IM16 | IM32 */
    OPT_REG,    /* REG8 | REG16 | REG32 | REG64 */
    OPT_REGW,   /* REG16 | REG32 | REG64 */
    OPT_IMW,    /* IM16 | IM32 */
    OPT_MMXSSE, /* MMX | SSE */
    OPT_DISP,   /* Like OPT_ADDR, but emitted as displacement (for jumps) */
    OPT_DISP8,  /* Like OPT_ADDR, but only 8bit (short jumps) */
    /* can be ored with any OPT_xxx */
    OPT_EA = 0x80
};

#define OP_REG8   (1 << OPT_REG8)
#define OP_REG16  (1 << OPT_REG16)
#define OP_REG32  (1 << OPT_REG32)
#define OP_MMX    (1 << OPT_MMX)
#define OP_SSE    (1 << OPT_SSE)
#define OP_CR     (1 << OPT_CR)
#define OP_TR     (1 << OPT_TR)
#define OP_DB     (1 << OPT_DB)
#define OP_SEG    (1 << OPT_SEG)
#define OP_ST     (1 << OPT_ST)
#define OP_IM8    (1 << OPT_IM8)
#define OP_IM8S   (1 << OPT_IM8S)
#define OP_IM16   (1 << OPT_IM16)
#define OP_IM32   (1 << OPT_IM32)
#define OP_EAX    (1 << OPT_EAX)
#define OP_ST0    (1 << OPT_ST0)
#define OP_CL     (1 << OPT_CL)
#define OP_DX     (1 << OPT_DX)
#define OP_ADDR   (1 << OPT_ADDR)
#define OP_INDIR  (1 << OPT_INDIR)
#ifdef TCC_TARGET_X86_64
# define OP_REG64 (1 << OPT_REG64)
# define OP_REG8_LOW (1 << OPT_REG8_LOW)
# define OP_IM64  (1 << OPT_IM64)
# define OP_EA32  (OP_EA << 1)
#else
# define OP_REG64 0
# define OP_REG8_LOW 0
# define OP_IM64  0
# define OP_EA32  0
#endif

#define OP_EA     0x40000000u
#define OP_REG    (OP_REG8 | OP_REG16 | OP_REG32 | OP_REG64)

#ifdef TCC_TARGET_X86_64
# define TREG_XAX   TREG_RAX
# define TREG_XCX   TREG_RCX
# define TREG_XDX   TREG_RDX
# define TOK_ASM_xax TOK_ASM_rax
#else
# define TREG_XAX   TREG_EAX
# define TREG_XCX   TREG_ECX
# define TREG_XDX   TREG_EDX
# define TOK_ASM_xax TOK_ASM_eax
#endif

typedef struct ASMInstr {
    uint16_t sym;
    uint16_t opcode;
    uint16_t instr_type;
    uint8_t nb_ops;
    uint8_t op_type[MAX_OPERANDS]; /* see OP_xxx */
} ASMInstr;

typedef struct Operand {
    uint32_t type;
    int8_t  reg; /* register, -1 if none */
    int8_t  reg2; /* second register, -1 if none */
    uint8_t shift;
    ExprValue e;
} Operand;

static const uint8_t reg_to_size[9] = {
/*
    [OP_REG8] = 0,
    [OP_REG16] = 1,
    [OP_REG32] = 2,
#ifdef TCC_TARGET_X86_64
    [OP_REG64] = 3,
#endif
*/
    0, 0, 1, 0, 2, 0, 0, 0, 3
};

#define NB_TEST_OPCODES 30

static const uint8_t test_bits[NB_TEST_OPCODES] = {
 0x00, /* o */
 0x01, /* no */
 0x02, /* b */
 0x02, /* c */
 0x02, /* nae */
 0x03, /* nb */
 0x03, /* nc */
 0x03, /* ae */
 0x04, /* e */
 0x04, /* z */
 0x05, /* ne */
 0x05, /* nz */
 0x06, /* be */
 0x06, /* na */
 0x07, /* nbe */
 0x07, /* a */
 0x08, /* s */
 0x09, /* ns */
 0x0a, /* p */
 0x0a, /* pe */
 0x0b, /* np */
 0x0b, /* po */
 0x0c, /* l */
 0x0c, /* nge */
 0x0d, /* nl */
 0x0d, /* ge */
 0x0e, /* le */
 0x0e, /* ng */
 0x0f, /* nle */
 0x0f, /* g */
};

static const uint8_t segment_prefixes[] = {
 0x26, /* es */
 0x2e, /* cs */
 0x36, /* ss */
 0x3e, /* ds */
 0x64, /* fs */
 0x65  /* gs */
};

static const ASMInstr asm_instrs[] = {
#define ALT(x) x
/* This removes a 0x0f in the second byte */
#define O(o) ((uint64_t) ((((o) & 0xff00) == 0x0f00) ? ((((o) >> 8) & ~0xff) | ((o) & 0xff)) : (o)))
/* This constructs instr_type from opcode, type and group.  */
#define T(o,i,g) ((i) | ((g) << OPC_GROUP_SHIFT) | ((((o) & 0xff00) == 0x0f00) ? OPC_0F : 0))
#define DEF_ASM_OP0(name, opcode)
#define DEF_ASM_OP0L(name, opcode, group, instr_type) { TOK_ASM_ ## name, O(opcode), T(opcode, instr_type, group), 0, { 0 } },
#define DEF_ASM_OP1(name, opcode, group, instr_type, op0) { TOK_ASM_ ## name, O(opcode), T(opcode, instr_type, group), 1, { op0 }},
#define DEF_ASM_OP2(name, opcode, group, instr_type, op0, op1) { TOK_ASM_ ## name, O(opcode), T(opcode, instr_type, group), 2, { op0, op1 }},
#define DEF_ASM_OP3(name, opcode, group, instr_type, op0, op1, op2) { TOK_ASM_ ## name, O(opcode), T(opcode, instr_type, group), 3, { op0, op1, op2 }},
#ifdef TCC_TARGET_X86_64
# include "x86_64-asm.h"
#else
# include "i386-asm.h"
#endif
    /* last operation */
    { 0, },
};

static const uint16_t op0_codes[] = {
#define ALT(x)
#define DEF_ASM_OP0(x, opcode) opcode,
#define DEF_ASM_OP0L(name, opcode, group, instr_type)
#define DEF_ASM_OP1(name, opcode, group, instr_type, op0)
#define DEF_ASM_OP2(name, opcode, group, instr_type, op0, op1)
#define DEF_ASM_OP3(name, opcode, group, instr_type, op0, op1, op2)
#ifdef TCC_TARGET_X86_64
# include "x86_64-asm.h"
#else
# include "i386-asm.h"
#endif
};

static inline int get_reg_shift(TCCState *s1)
{
    int shift, v;
    v = asm_int_expr(s1);
    switch(v) {
    case 1:
        shift = 0;
        break;
    case 2:
        shift = 1;
        break;
    case 4:
        shift = 2;
        break;
    case 8:
        shift = 3;
        break;
    default:
        expect("1, 2, 4 or 8 constant");
        shift = 0;
        break;
    }
    return shift;
}

#ifdef TCC_TARGET_X86_64
static int asm_parse_numeric_reg(int t, unsigned int *type)
{
    int reg = -1;
    if (t >= TOK_IDENT && t < tok_ident) {
	const char *s = table_ident[t - TOK_IDENT]->str;
	char c;
	*type = OP_REG64;
	if (*s == 'c') {
	    s++;
	    *type = OP_CR;
	}
	if (*s++ != 'r')
	  return -1;
	/* Don't allow leading '0'.  */
	if ((c = *s++) >= '1' && c <= '9')
	  reg = c - '0';
	else
	  return -1;
	if ((c = *s) >= '0' && c <= '5')
	  s++, reg = reg * 10 + c - '0';
	if (reg > 15)
	  return -1;
	if ((c = *s) == 0)
	  ;
	else if (*type != OP_REG64)
	  return -1;
	else if (c == 'b' && !s[1])
	  *type = OP_REG8;
	else if (c == 'w' && !s[1])
	  *type = OP_REG16;
	else if (c == 'd' && !s[1])
	  *type = OP_REG32;
	else
	  return -1;
    }
    return reg;
}
#endif

static int asm_parse_reg(unsigned int *type)
{
    int reg = 0;
    *type = 0;
    if (tok != '%')
        goto error_32;
    next();
    if (tok >= TOK_ASM_eax && tok <= TOK_ASM_edi) {
        reg = tok - TOK_ASM_eax;
	*type = OP_REG32;
#ifdef TCC_TARGET_X86_64
    } else if (tok >= TOK_ASM_rax && tok <= TOK_ASM_rdi) {
        reg = tok - TOK_ASM_rax;
	*type = OP_REG64;
    } else if (tok == TOK_ASM_rip) {
        reg = -2; /* Probably should use different escape code. */
	*type = OP_REG64;
    } else if ((reg = asm_parse_numeric_reg(tok, type)) >= 0
	       && (*type == OP_REG32 || *type == OP_REG64)) {
	;
#endif
    } else {
    error_32:
        expect("register");
    }
    next();
    return reg;
}

static void parse_operand(TCCState *s1, Operand *op)
{
    ExprValue e;
    int reg, indir;
    const char *p;

    indir = 0;
    if (tok == '*') {
        next();
        indir = OP_INDIR;
    }

    if (tok == '%') {
        next();
        if (tok >= TOK_ASM_al && tok <= TOK_ASM_db7) {
            reg = tok - TOK_ASM_al;
            op->type = 1 << (reg >> 3); /* WARNING: do not change constant order */
            op->reg = reg & 7;
            if ((op->type & OP_REG) && op->reg == TREG_XAX)
                op->type |= OP_EAX;
            else if (op->type == OP_REG8 && op->reg == TREG_XCX)
                op->type |= OP_CL;
            else if (op->type == OP_REG16 && op->reg == TREG_XDX)
                op->type |= OP_DX;
        } else if (tok >= TOK_ASM_dr0 && tok <= TOK_ASM_dr7) {
            op->type = OP_DB;
            op->reg = tok - TOK_ASM_dr0;
        } else if (tok >= TOK_ASM_es && tok <= TOK_ASM_gs) {
            op->type = OP_SEG;
            op->reg = tok - TOK_ASM_es;
        } else if (tok == TOK_ASM_st) {
            op->type = OP_ST;
            op->reg = 0;
            next();
            if (tok == '(') {
                next();
                if (tok != TOK_PPNUM)
                    goto reg_error;
                p = tokc.str.data;
                reg = p[0] - '0';
                if ((unsigned)reg >= 8 || p[1] != '\0')
                    goto reg_error;
                op->reg = reg;
                next();
                skip(')');
            }
            if (op->reg == 0)
                op->type |= OP_ST0;
            goto no_skip;
#ifdef TCC_TARGET_X86_64
	} else if (tok >= TOK_ASM_spl && tok <= TOK_ASM_dil) {
	    op->type = OP_REG8 | OP_REG8_LOW;
	    op->reg = 4 + tok - TOK_ASM_spl;
        } else if ((op->reg = asm_parse_numeric_reg(tok, &op->type)) >= 0) {
	    ;
#endif
        } else {
        reg_error:
            tcc_error("unknown register %%%s", get_tok_str(tok, &tokc));
        }
        next();
    no_skip: ;
    } else if (tok == '$') {
        /* constant value */
        next();
        asm_expr(s1, &e);
        op->type = OP_IM32;
        op->e = e;
        if (!op->e.sym) {
            if (op->e.v == (uint8_t)op->e.v)
                op->type |= OP_IM8;
            if (op->e.v == (int8_t)op->e.v)
                op->type |= OP_IM8S;
            if (op->e.v == (uint16_t)op->e.v)
                op->type |= OP_IM16;
#ifdef TCC_TARGET_X86_64
            if (op->e.v != (int32_t)op->e.v && op->e.v != (uint32_t)op->e.v)
                op->type = OP_IM64;
#endif
        }
    } else {
        /* address(reg,reg2,shift) with all variants */
        op->type = OP_EA;
        op->reg = -1;
        op->reg2 = -1;
        op->shift = 0;
        if (tok != '(') {
            asm_expr(s1, &e);
            op->e = e;
        } else {
            next();
            if (tok == '%') {
                unget_tok('(');
                op->e.v = 0;
                op->e.sym = NULL;
            } else {
                /* bracketed offset expression */
                asm_expr(s1, &e);
                if (tok != ')')
                    expect(")");
                next();
                op->e.v = e.v;
                op->e.sym = e.sym;
            }
	    op->e.pcrel = 0;
        }
        if (tok == '(') {
	    unsigned int type = 0;
            next();
            if (tok != ',') {
                op->reg = asm_parse_reg(&type);
            }
            if (tok == ',') {
                next();
                if (tok != ',') {
                    op->reg2 = asm_parse_reg(&type);
                }
                if (tok == ',') {
                    next();
                    op->shift = get_reg_shift(s1);
                }
            }
	    if (type & OP_REG32)
	        op->type |= OP_EA32;
            skip(')');
        }
        if (op->reg == -1 && op->reg2 == -1)
            op->type |= OP_ADDR;
    }
    op->type |= indir;
}

/* XXX: unify with C code output ? */
ST_FUNC void gen_expr32(ExprValue *pe)
{
    if (pe->pcrel)
        /* If PC-relative, always set VT_SYM, even without symbol,
	   so as to force a relocation to be emitted.  */
	gen_addrpc32(VT_SYM, pe->sym, pe->v + (ind + 4));
    else
	gen_addr32(pe->sym ? VT_SYM : 0, pe->sym, pe->v);
}

/* XXX: unify with C code output ? */
static void gen_disp32(ExprValue *pe)
{
    Sym *sym = pe->sym;
    ElfSym *esym = elfsym(sym);
    if (esym && esym->st_shndx == cur_text_section->sh_num) {
        /* same section: we can output an absolute value. Note
           that the TCC compiler behaves differently here because
           it always outputs a relocation to ease (future) code
           elimination in the linker */
        gen_le32(pe->v + esym->st_value - ind - 4);
    } else {
        if (sym && sym->type.t == VT_VOID) {
            sym->type.t = VT_FUNC;
            sym->type.ref = NULL;
        }
#ifdef TCC_TARGET_X86_64
        greloca(cur_text_section, sym, ind, R_X86_64_PLT32, pe->v - 4);
        gen_le32(0);
#else
        gen_addrpc32(VT_SYM, sym, pe->v);
#endif

    }
}

/* generate the modrm operand */
static inline int asm_modrm(int reg, Operand *op)
{
    int mod, reg1, reg2, sib_reg1;

    if (op->type & (OP_REG | OP_MMX | OP_SSE)) {
        g(0xc0 + (reg << 3) + op->reg);
    } else if (op->reg == -1 && op->reg2 == -1) {
        /* displacement only */
#ifdef TCC_TARGET_X86_64
	g(0x04 + (reg << 3));
	g(0x25);
#else
	g(0x05 + (reg << 3));
#endif
	gen_expr32(&op->e);
#ifdef TCC_TARGET_X86_64
    } else if (op->reg == -2) {
        ExprValue *pe = &op->e;
        g(0x05 + (reg << 3));
        gen_addrpc32(pe->sym ? VT_SYM : 0, pe->sym, pe->v);
        return ind;
#endif
    } else {
        sib_reg1 = op->reg;
        /* fist compute displacement encoding */
        if (sib_reg1 == -1) {
            sib_reg1 = 5;
            mod = 0x00;
        } else if (op->e.v == 0 && !op->e.sym && op->reg != 5) {
            mod = 0x00;
        } else if (op->e.v == (int8_t)op->e.v && !op->e.sym) {
            mod = 0x40;
        } else {
            mod = 0x80;
        }
        /* compute if sib byte needed */
        reg1 = op->reg;
        if (op->reg2 != -1)
            reg1 = 4;
        g(mod + (reg << 3) + reg1);
        if (reg1 == 4) {
            /* add sib byte */
            reg2 = op->reg2;
            if (reg2 == -1)
                reg2 = 4; /* indicate no index */
            g((op->shift << 6) + (reg2 << 3) + sib_reg1);
        }
        /* add offset */
        if (mod == 0x40) {
            g(op->e.v);
        } else if (mod == 0x80 || op->reg == -1) {
	    gen_expr32(&op->e);
        }
    }
    return 0;
}

#ifdef TCC_TARGET_X86_64
#define REX_W 0x48
#define REX_R 0x44
#define REX_X 0x42
#define REX_B 0x41

static void asm_rex(int width64, Operand *ops, int nb_ops, int *op_type,
		    int regi, int rmi)
{
  unsigned char rex = width64 ? 0x48 : 0;
  int saw_high_8bit = 0;
  int i;
  if (rmi == -1) {
      /* No mod/rm byte, but we might have a register op nevertheless
         (we will add it to the opcode later).  */
      for(i = 0; i < nb_ops; i++) {
	  if (op_type[i] & (OP_REG | OP_ST)) {
	      if (ops[i].reg >= 8) {
		  rex |= REX_B;
		  ops[i].reg -= 8;
	      } else if (ops[i].type & OP_REG8_LOW)
		  rex |= 0x40;
	      else if (ops[i].type & OP_REG8 && ops[i].reg >= 4)
		  /* An 8 bit reg >= 4 without REG8 is ah/ch/dh/bh */
		  saw_high_8bit = ops[i].reg;
	      break;
	  }
      }
  } else {
      if (regi != -1) {
	  if (ops[regi].reg >= 8) {
	      rex |= REX_R;
	      ops[regi].reg -= 8;
	  } else if (ops[regi].type & OP_REG8_LOW)
	      rex |= 0x40;
	  else if (ops[regi].type & OP_REG8 && ops[regi].reg >= 4)
	      /* An 8 bit reg >= 4 without REG8 is ah/ch/dh/bh */
	      saw_high_8bit = ops[regi].reg;
      }
      if (ops[rmi].type & (OP_REG | OP_MMX | OP_SSE | OP_CR | OP_EA)) {
	  if (ops[rmi].reg >= 8) {
	      rex |= REX_B;
	      ops[rmi].reg -= 8;
	  } else if (ops[rmi].type & OP_REG8_LOW)
	      rex |= 0x40;
	  else if (ops[rmi].type & OP_REG8 && ops[rmi].reg >= 4)
	      /* An 8 bit reg >= 4 without REG8 is ah/ch/dh/bh */
	      saw_high_8bit = ops[rmi].reg;
      }
      if (ops[rmi].type & OP_EA && ops[rmi].reg2 >= 8) {
	  rex |= REX_X;
	  ops[rmi].reg2 -= 8;
      }
  }
  if (rex) {
      if (saw_high_8bit)
	  tcc_error("can't encode register %%%ch when REX prefix is required",
		    "acdb"[saw_high_8bit-4]);
      g(rex);
  }
}
#endif


static void maybe_print_stats (void)
{
    static int already;

    if (0 && !already)
    /* print stats about opcodes */
    {
        const struct ASMInstr *pa;
        int freq[4];
        int op_vals[500];
        int nb_op_vals, i, j;

	already = 1;
        nb_op_vals = 0;
        memset(freq, 0, sizeof(freq));
        for(pa = asm_instrs; pa->sym != 0; pa++) {
            freq[pa->nb_ops]++;
            //for(i=0;i<pa->nb_ops;i++) {
                for(j=0;j<nb_op_vals;j++) {
                    //if (pa->op_type[i] == op_vals[j])
                    if (pa->instr_type == op_vals[j])
                        goto found;
                }
                //op_vals[nb_op_vals++] = pa->op_type[i];
                op_vals[nb_op_vals++] = pa->instr_type;
            found: ;
            //}
        }
        for(i=0;i<nb_op_vals;i++) {
            int v = op_vals[i];
            //if ((v & (v - 1)) != 0)
                printf("%3d: %08x\n", i, v);
        }
        printf("size=%d nb=%d f0=%d f1=%d f2=%d f3=%d\n",
               (int)sizeof(asm_instrs),
	       (int)sizeof(asm_instrs) / (int)sizeof(ASMInstr),
               freq[0], freq[1], freq[2], freq[3]);
    }
}

/* Match OPS (already parsed, in AT&T written order) against the
   opcode table for OPCODE and emit the instruction.  This is the
   back half of asm_opcode(), shared with the MSVC-style Intel
   syntax parser further down: that parser fills OPS itself and
   reverses them into AT&T order before calling here, so both
   syntaxes encode through exactly one path. */
static void asm_opcode_emit(TCCState *s1, int opcode, Operand *ops,
                            int nb_ops, int seg_prefix)
{
    const ASMInstr *pa;
    int i, modrm_index, modreg_index, reg, v, op1, pc, p;
    int s;
    int op_type[3]; /* decoded op type */
    int alltypes;   /* OR of all operand types */
    int autosize;
    int p66;
#ifdef TCC_TARGET_X86_64
    int rex64;
#endif

    s = 0; /* avoid warning */

again:
    /* optimize matching by using a lookup table (no hashing is needed
       !) */
    for(pa = asm_instrs; pa->sym != 0; pa++) {
	int it = pa->instr_type & OPCT_MASK;
        s = 0;
        if (it == OPC_FARITH) {
            v = opcode - pa->sym;
            if (!((unsigned)v < 8 * 6 && (v % 6) == 0))
                continue;
        } else if (it == OPC_ARITH) {
            if (!(opcode >= pa->sym && opcode < pa->sym + 8*NBWLX))
                continue;
            s = (opcode - pa->sym) % NBWLX;
	    if ((pa->instr_type & OPC_BWLX) == OPC_WLX)
	      {
		/* We need to reject the xxxb opcodes that we accepted above.
		   Note that pa->sym for WLX opcodes is the 'w' token,
		   to get the 'b' token subtract one.  */
		if (((opcode - pa->sym + 1) % NBWLX) == 0)
		    continue;
	        s++;
	      }
        } else if (it == OPC_SHIFT) {
            if (!(opcode >= pa->sym && opcode < pa->sym + 7*NBWLX))
                continue;
            s = (opcode - pa->sym) % NBWLX;
        } else if (it == OPC_TEST) {
            if (!(opcode >= pa->sym && opcode < pa->sym + NB_TEST_OPCODES))
                continue;
	    /* cmovxx is a test opcode but accepts multiple sizes.
	       The suffixes aren't encoded in the table, instead we
	       simply force size autodetection always and deal with suffixed
	       variants below when we don't find e.g. "cmovzl".  */
	    if (pa->instr_type & OPC_WLX)
	        s = NBWLX - 1;
        } else if (pa->instr_type & OPC_B) {
#ifdef TCC_TARGET_X86_64
	    /* Some instructions don't have the full size but only
	       bwl form.  insb e.g. */
	    if ((pa->instr_type & OPC_WLQ) != OPC_WLQ
		&& !(opcode >= pa->sym && opcode < pa->sym + NBWLX-1))
	        continue;
#endif
            if (!(opcode >= pa->sym && opcode < pa->sym + NBWLX))
                continue;
            s = opcode - pa->sym;
        } else if (pa->instr_type & OPC_WLX) {
            if (!(opcode >= pa->sym && opcode < pa->sym + NBWLX-1))
                continue;
            s = opcode - pa->sym + 1;
        } else {
            if (pa->sym != opcode)
                continue;
        }
        if (pa->nb_ops != nb_ops)
            continue;
#ifdef TCC_TARGET_X86_64
	/* Special case for moves.  Selecting the IM64->REG64 form
	   should only be done if we really have an >32bit imm64, and that
	   is hardcoded.  Ignore it here.  */
	if (pa->opcode == 0xb0 && ops[0].type != OP_IM64
	    && (ops[1].type & OP_REG) == OP_REG64
	    && !(pa->instr_type & OPC_0F))
	    continue;
#endif
        /* now decode and check each operand */
	alltypes = 0;
        for(i = 0; i < nb_ops; i++) {
            int op1, op2;
            op1 = pa->op_type[i];
            op2 = op1 & 0x1f;
            switch(op2) {
            case OPT_IM:
                v = OP_IM8 | OP_IM16 | OP_IM32;
                break;
            case OPT_REG:
                v = OP_REG8 | OP_REG16 | OP_REG32 | OP_REG64;
                break;
            case OPT_REGW:
                v = OP_REG16 | OP_REG32 | OP_REG64;
                break;
            case OPT_IMW:
                v = OP_IM16 | OP_IM32;
                break;
	    case OPT_MMXSSE:
		v = OP_MMX | OP_SSE;
		break;
	    case OPT_DISP:
	    case OPT_DISP8:
		v = OP_ADDR;
		break;
            default:
                v = 1 << op2;
                break;
            }
            if (op1 & OPT_EA)
                v |= OP_EA;
	    op_type[i] = v;
            if ((ops[i].type & v) == 0)
                goto next;
	    alltypes |= ops[i].type;
        }
        (void)alltypes; /* maybe unused */
        /* all is matching ! */
        break;
    next: ;
    }
    if (pa->sym == 0) {
        if (opcode >= TOK_ASM_first && opcode <= TOK_ASM_last) {
            int b;
            b = op0_codes[opcode - TOK_ASM_first];
            if (b & 0xff00)
                g(b >> 8);
            g(b);
            return;
        } else if (opcode <= TOK_ASM_alllast) {
            tcc_error("bad operand with opcode '%s'",
                  get_tok_str(opcode, NULL));
        } else {
	    /* Special case for cmovcc, we accept size suffixes but ignore
	       them, but we don't want them to blow up our tables.  */
	    TokenSym *ts = table_ident[opcode - TOK_IDENT];
	    if (ts->len >= 6
		&& strchr("wlq", ts->str[ts->len-1])
		&& !memcmp(ts->str, "cmov", 4)) {
		opcode = tok_alloc(ts->str, ts->len-1)->tok;
		goto again;
	    }
            tcc_error("unknown opcode '%s'", ts->str);
        }
    }
    /* if the size is unknown, then evaluate it (OPC_B or OPC_WL case) */
    autosize = NBWLX-1;
#ifdef TCC_TARGET_X86_64
    /* XXX the autosize should rather be zero, to not have to adjust this
       all the time.  */
    if ((pa->instr_type & OPC_BWLQ) == OPC_B)
        autosize = NBWLX-2;
#endif
    if (s == autosize) {
	/* Check for register operands providing hints about the size.
	   Start from the end, i.e. destination operands.  This matters
	   only for opcodes accepting different sized registers, lar and lsl
	   are such opcodes.  */
        for(i = nb_ops - 1; s == autosize && i >= 0; i--) {
            if ((ops[i].type & OP_REG) && !(op_type[i] & (OP_CL | OP_DX)))
                s = reg_to_size[ops[i].type & OP_REG];
        }
        if (s == autosize) {
            if ((opcode == TOK_ASM_push || opcode == TOK_ASM_pop) &&
                (ops[0].type & (OP_SEG | OP_IM8S | OP_IM32)))
                s = 2;
	    else if ((opcode == TOK_ASM_push || opcode == TOK_ASM_pop) &&
		     (ops[0].type & OP_EA))
	        s = NBWLX - 2;
            else
                tcc_error("cannot infer opcode suffix");
        }
    }

#ifdef TCC_TARGET_X86_64
    rex64 = 0;
    if (pa->instr_type & OPC_48)
        rex64 = 1;
    else if (s == 3 || (alltypes & OP_REG64)) {
        /* generate REX prefix */
	int default64 = 0;
	for(i = 0; i < nb_ops; i++) {
	    if (op_type[i] == OP_REG64 && pa->opcode != 0xb8) {
		/* If only 64bit regs are accepted in one operand
		   this is a default64 instruction without need for
		   REX prefixes, except for movabs(0xb8).  */
		default64 = 1;
		break;
	    }
	}
	/* XXX find better encoding for the default64 instructions.  */
        if (((opcode != TOK_ASM_push && opcode != TOK_ASM_pop
	      && opcode != TOK_ASM_pushw && opcode != TOK_ASM_pushl
	      && opcode != TOK_ASM_pushq && opcode != TOK_ASM_popw
	      && opcode != TOK_ASM_popl && opcode != TOK_ASM_popq
	      && opcode != TOK_ASM_call && opcode != TOK_ASM_jmp))
	    && !default64)
            rex64 = 1;
    }
#endif

    /* now generates the operation */
    if (OPCT_IS(pa->instr_type, OPC_FWAIT))
        g(0x9b);
    if (seg_prefix)
        g(seg_prefix);
#ifdef TCC_TARGET_X86_64
    /* Generate addr32 prefix if needed */
    for(i = 0; i < nb_ops; i++) {
        if (ops[i].type & OP_EA32) {
	    g(0x67);
	    break;
        }
    }
#endif
    /* generate data16 prefix if needed */
    p66 = 0;
    if (s == 1)
        p66 = 1;
    else {
	/* accepting mmx+sse in all operands --> needs 0x66 to
	   switch to sse mode.  Accepting only sse in an operand --> is
	   already SSE insn and needs 0x66/f2/f3 handling.  */
        for (i = 0; i < nb_ops; i++)
            if ((op_type[i] & (OP_MMX | OP_SSE)) == (OP_MMX | OP_SSE)
	        && ops[i].type & OP_SSE)
	        p66 = 1;
    }
    if (p66)
        g(0x66);

    v = pa->opcode;
    p = v >> 8;  /* possibly prefix byte(s) */
    switch (p) {
        case 0: break;  /* no prefix */
        case 0x48: break; /* REX, handled elsewhere */
        case 0x66:
        case 0x67:
        case 0xf2:
        case 0xf3: v = v & 0xff; g(p); break;
        case 0xd4: case 0xd5: break; /* aam and aad, not prefix, but hardcoded immediate argument "10" */
        case 0xd8: case 0xd9: case 0xda: case 0xdb: /* x87, no normal prefix */
        case 0xdc: case 0xdd: case 0xde: case 0xdf: break;
        default: tcc_error("bad prefix 0x%2x in opcode table", p); break;
    }
    if (pa->instr_type & OPC_0F)
        v = ((v & ~0xff) << 8) | 0x0f00 | (v & 0xff);
    if ((v == 0x69 || v == 0x6b) && nb_ops == 2) {
        /* kludge for imul $im, %reg */
        nb_ops = 3;
        ops[2] = ops[1];
        op_type[2] = op_type[1];
    } else if (v == 0xcd && ops[0].e.v == 3 && !ops[0].e.sym) {
        v--; /* int $3 case */
        nb_ops = 0;
    } else if ((v == 0x06 || v == 0x07)) {
        if (ops[0].reg >= 4) {
            /* push/pop %fs or %gs */
            v = 0x0fa0 + (v - 0x06) + ((ops[0].reg - 4) << 3);
        } else {
            v += ops[0].reg << 3;
        }
        nb_ops = 0;
    } else if (v <= 0x05) {
        /* arith case */
        v += ((opcode - TOK_ASM_addb) / NBWLX) << 3;
    } else if ((pa->instr_type & (OPCT_MASK | OPC_MODRM)) == OPC_FARITH) {
        /* fpu arith case */
        v += ((opcode - pa->sym) / 6) << 3;
    }

    /* search which operand will be used for modrm */
    modrm_index = -1;
    modreg_index = -1;
    if (pa->instr_type & OPC_MODRM) {
	if (!nb_ops) {
	    /* A modrm opcode without operands is a special case (e.g. mfence).
	       It has a group and acts as if there's an register operand 0 */
	    i = 0;
	    ops[i].type = OP_REG;
#ifdef TCC_TARGET_X86_64
	    if (pa->sym == TOK_ASM_endbr64)
	      ops[i].reg = 2; // dx
	    else if (pa->sym >= TOK_ASM_lfence && pa->sym <= TOK_ASM_sfence)
  	      ops[i].reg = 0; // ax
#else
	    if (pa->sym == TOK_ASM_endbr32)
	      ops[i].reg = 3; // bx
#endif
	    else
	      tcc_error("bad MODR/M opcode without operands");
	    goto modrm_found;
	}
        /* first look for an ea operand */
        for(i = 0;i < nb_ops; i++) {
            if (op_type[i] & OP_EA)
                goto modrm_found;
        }
        /* then if not found, a register or indirection (shift instructions) */
        for(i = 0;i < nb_ops; i++) {
            if (op_type[i] & (OP_REG | OP_MMX | OP_SSE | OP_INDIR))
                goto modrm_found;
        }
#ifdef ASM_DEBUG
        tcc_error("bad op table");
#endif
    modrm_found:
        modrm_index = i;
        /* if a register is used in another operand then it is
           used instead of group */
        for(i = 0;i < nb_ops; i++) {
            int t = op_type[i];
            if (i != modrm_index &&
                (t & (OP_REG | OP_MMX | OP_SSE | OP_CR | OP_TR | OP_DB | OP_SEG))) {
                modreg_index = i;
                break;
            }
        }
    }
#ifdef TCC_TARGET_X86_64
    asm_rex (rex64, ops, nb_ops, op_type, modreg_index, modrm_index);
#endif

    if (pa->instr_type & OPC_REG) {
        /* mov $im, %reg case */
        if (v == 0xb0 && s >= 1)
            v += 7;
        for(i = 0; i < nb_ops; i++) {
            if (op_type[i] & (OP_REG | OP_ST)) {
                v += ops[i].reg;
                break;
            }
        }
    }
    if (pa->instr_type & OPC_B)
        v += s >= 1;
    if (nb_ops == 1 && pa->op_type[0] == OPT_DISP8) {
	ElfSym *esym;
        int jmp_disp;

        /* see if we can really generate the jump with a byte offset */
	esym = elfsym(ops[0].e.sym);
        if (!esym || esym->st_shndx != cur_text_section->sh_num)
            goto no_short_jump;
        jmp_disp = ops[0].e.v + esym->st_value - ind - 2 - (v >= 0xff);
        if (jmp_disp == (int8_t)jmp_disp) {
            /* OK to generate jump */
	    ops[0].e.sym = 0;
            ops[0].e.v = jmp_disp;
	    op_type[0] = OP_IM8S;
        } else {
        no_short_jump:
	    /* long jump will be allowed. need to modify the
	       opcode slightly */
	    if (v == 0xeb) /* jmp */
	        v = 0xe9;
	    else if (v == 0x70) /* jcc */
	        v += 0x0f10;
	    else
	        tcc_error("invalid displacement");
        }
    }
    if (OPCT_IS(pa->instr_type, OPC_TEST))
        v += test_bits[opcode - pa->sym];
    else if (OPCT_IS(pa->instr_type, OPC_0F01))
        v |= 0x0f0100;
    op1 = v >> 16;
    if (op1)
        g(op1);
    op1 = (v >> 8) & 0xff;
    if (op1)
        g(op1);
    g(v);

    if (OPCT_IS(pa->instr_type, OPC_SHIFT)) {
        reg = (opcode - pa->sym) / NBWLX;
        if (reg == 6)
            reg = 7;
    } else if (OPCT_IS(pa->instr_type, OPC_ARITH)) {
        reg = (opcode - pa->sym) / NBWLX;
    } else if (OPCT_IS(pa->instr_type, OPC_FARITH)) {
        reg = (opcode - pa->sym) / 6;
    } else {
        reg = (pa->instr_type >> OPC_GROUP_SHIFT) & 7;
    }

    pc = 0;
    if (pa->instr_type & OPC_MODRM) {
        /* if a register is used in another operand then it is
           used instead of group */
	if (modreg_index >= 0)
	    reg = ops[modreg_index].reg;
        pc = asm_modrm(reg, &ops[modrm_index]);
    }

    /* emit constants */
#ifndef TCC_TARGET_X86_64
    if (!(pa->instr_type & OPC_0F)
	&& (pa->opcode == 0x9a || pa->opcode == 0xea)) {
        /* ljmp or lcall kludge */
	gen_expr32(&ops[1].e);
        if (ops[0].e.sym)
            tcc_error("cannot relocate");
        gen_le16(ops[0].e.v);
        return;
    }
#endif
    for(i = 0;i < nb_ops; i++) {
        v = op_type[i];
        if (v & (OP_IM8 | OP_IM16 | OP_IM32 | OP_IM64 | OP_IM8S | OP_ADDR)) {
            /* if multiple sizes are given it means we must look
               at the op size */
            if ((v | OP_IM8 | OP_IM64) == (OP_IM8 | OP_IM16 | OP_IM32 | OP_IM64)) {
                if (s == 0)
                    v = OP_IM8;
                else if (s == 1)
                    v = OP_IM16;
                else if (s == 2 || (v & OP_IM64) == 0)
                    v = OP_IM32;
                else
                    v = OP_IM64;
            }

            if ((v & (OP_IM8 | OP_IM8S | OP_IM16)) && ops[i].e.sym)
                tcc_error("cannot relocate");

            if (v & (OP_IM8 | OP_IM8S)) {
                g(ops[i].e.v);
            } else if (v & OP_IM16) {
                gen_le16(ops[i].e.v);
#ifdef TCC_TARGET_X86_64
            } else if (v & OP_IM64) {
                gen_expr64(&ops[i].e);
#endif
	    } else if (pa->op_type[i] == OPT_DISP || pa->op_type[i] == OPT_DISP8) {
                gen_disp32(&ops[i].e);
            } else {
                gen_expr32(&ops[i].e);
            }
        }
    }

    /* after immediate operands, adjust pc-relative address */
    if (pc)
        add32le(cur_text_section->data + pc - 4, pc - ind);
}

ST_FUNC void asm_opcode(TCCState *s1, int opcode)
{
    Operand ops[MAX_OPERANDS], *pop;
    int nb_ops, seg_prefix;

    maybe_print_stats();
    /* force synthetic ';' after prefix instruction, so we can handle */
    /* one-line things like "rep stosb" instead of only "rep\nstosb" */
    if (opcode >= TOK_ASM_wait && opcode <= TOK_ASM_repnz)
        unget_tok(';');

    /* get operands */
    pop = ops;
    nb_ops = 0;
    seg_prefix = 0;
    for(;;) {
        if (tok == ';' || tok == TOK_LINEFEED)
            break;
        if (nb_ops >= MAX_OPERANDS) {
            tcc_error("incorrect number of operands");
        }
        parse_operand(s1, pop);
        if (tok == ':') {
           if (!(pop->type & OP_SEG) || seg_prefix)
               tcc_error("incorrect prefix");
           seg_prefix = segment_prefixes[pop->reg];
           next();
           parse_operand(s1, pop);
           if (!(pop->type & OP_EA)) {
               tcc_error("segment prefix must be followed by memory reference");
           }
        }
        pop++;
        nb_ops++;
        if (tok != ',')
            break;
        next();
    }

    asm_opcode_emit(s1, opcode, ops, nb_ops, seg_prefix);
}




/* ------------------------------------------------------------------ */
/* MSVC-style inline asm: the Intel syntax path (x86-64 only).
 *
 * The shared front end (msvc_asm_instr in tccasm.c) captures the
 * raw text of a __asm block or of a single __asm instruction and
 * hands the instruction lines here, one per line.  Block labels
 * are collected from the lines before parsing and defined, in
 * order, through asm_ms_define_label while the block is emitted.
 * This parser is the one and only path
 * from Intel syntax to the encoder: it fills the same Operand
 * records the AT&T parser produces, reverses them into AT&T
 * written order, and encodes through asm_opcode_emit().  There is
 * no retry with another syntax and no silent fallback: a line
 * that does not parse stops the compilation with an error that
 * names the offending name and the target.
 *
 * Operand model (the memory-direct model of this face): a bare C
 * variable name is that variable's memory operand -- a local or
 * parameter is its frame slot, a global is its symbol; the
 * default operand size is the variable's C type size, and an
 * explicit BYTE/WORD/DWORD/QWORD PTR qualifier overrides it.
 * Taking an address is done with lea, as in MASM.  A bare
 * function or asm label name is an address operand.
 *
 * Register convention of this face: rax/rcx/rdx/r8-r11 are
 * volatile; rbx/rbp/rdi/rsi/r12-r15 written by a block are saved
 * before it and restored after it by the compiler (see
 * asm_ms_block), never by hand in the block.
 */

#ifdef TCC_TARGET_X86_64

#define MS_TNAME "x86_64"

/* ----- text helpers ----- */

static const char *ms_skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r')
        p++;
    return p;
}

static int ms_id0(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           c == '_' || c == '.' || c == '$';
}

static int ms_idc(int c)
{
    return ms_id0(c) || (c >= '0' && c <= '9');
}

/* Read an identifier-ish word into buf (truncated to bufsize-1);
   return the position after it. */
static const char *ms_read_word(const char *p, char *buf, int bufsize)
{
    int n = 0;
    while (ms_idc((unsigned char)*p)) {
        if (n < bufsize - 1)
            buf[n++] = *p;
        p++;
    }
    buf[n] = '\0';
    return p;
}

static void ms_lower(char *buf)
{
    for (; *buf; buf++)
        if (*buf >= 'A' && *buf <= 'Z')
            *buf += 'a' - 'A';
}

/* Length of the keyword kw at p (case-insensitive, not followed
   by an identifier character), or 0. */
static int ms_kw(const char *p, const char *kw)
{
    int n = 0;
    while (kw[n]) {
        char c = p[n];
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        if (c != kw[n])
            return 0;
        n++;
    }
    if (ms_idc((unsigned char)p[n]))
        return 0;
    return n;
}

/* ----- other-architecture hints for diagnostics ----- */

/* If NAME is a register or instruction name of another target,
   return that target's name ("AArch64" / "RISC-V"), else NULL.
   Used only to make wrong-architecture errors explicit; the name
   is an error either way. */
static const char *ms_other_arch(const char *name)
{
    static const char *const a64_ops[] = {
        "ldr", "str", "ldp", "stp", "adrp", "cbz", "cbnz", "tbz", "tbnz",
        "blr", "madd", "msub", "sdiv", "udiv", "ldrb", "ldrh", "strb",
        "strh", "ldrsb", "ldrsh", "ldrsw", "movi", "fmov", "svc", "hvc",
        "smc", "brk", "bl", NULL
    };
    static const char *const rv_ops[] = {
        "addi", "addiw", "slti", "sltiu", "xori", "ori", "andi", "slli",
        "srli", "srai", "slliw", "srliw", "sraiw", "lui", "auipc", "jal",
        "jalr", "beq", "bne", "blt", "bge", "bltu", "bgeu", "lb", "lh",
        "lw", "ld", "sb", "sh", "sw", "sd", "lbu", "lhu", "lwu", "mv",
        "li", "la", "ecall", "ebreak", "fence", "csrrw", "csrrs",
        "csrrc", "rem", "remu", "mulh", "mulhsu", "mulhu", NULL
    };
    const char *const *tab;
    int n, i;

    /* AArch64: w0-w30 / x0-x30, xzr, wzr, wsp, pc, and the SIMD
       register files q/v/d/h/b (s is shared with RISC-V below) */
    if ((name[0] == 'w' || name[0] == 'x') && name[1]) {
        char *e;
        long v = strtol(name + 1, &e, 10);
        if (*e == '\0') {
            if (v <= 30)
                return "AArch64";
            if (name[0] == 'x' && v == 31)
                return "RISC-V";
        }
    }
    if (!strcmp(name, "xzr") || !strcmp(name, "wzr") ||
        !strcmp(name, "wsp") || !strcmp(name, "pc"))
        return "AArch64";
    if ((name[0] == 'q' || name[0] == 'v' || name[0] == 'd' ||
         name[0] == 'h' || name[0] == 'b') && name[1]) {
        char *e;
        long v = strtol(name + 1, &e, 10);
        if (*e == '\0' && v <= 31)
            return "AArch64";
    }
    /* RISC-V: a0-a7, t0-t6, s0-s11, f0-f31, and the ABI names */
    if ((name[0] == 'a' || name[0] == 't' || name[0] == 's' ||
         name[0] == 'f') && name[1]) {
        char *e;
        long v = strtol(name + 1, &e, 10);
        if (*e == '\0') {
            if (name[0] == 'a' && v <= 7) return "RISC-V";
            if (name[0] == 't' && v <= 6) return "RISC-V";
            if (name[0] == 's' && v <= 11) return "RISC-V";
            if (name[0] == 'f' && v <= 31) return "RISC-V";
        }
    }
    if (!strcmp(name, "zero") || !strcmp(name, "ra") ||
        !strcmp(name, "gp") || !strcmp(name, "tp"))
        return "RISC-V";
    if (name[0] == 's' && name[1]) {
        char *e;
        long v = strtol(name + 1, &e, 10);
        if (*e == '\0' && v >= 12 && v <= 31)
            return "AArch64";
    }
    if (strchr(name, '.') && name[0] == 'b')
        return "AArch64"; /* b.eq and friends */
    for (tab = a64_ops; *tab; tab++)
        if (!strcmp(name, *tab))
            return "AArch64";
    for (tab = rv_ops; *tab; tab++)
        if (!strcmp(name, *tab))
            return "RISC-V";
    (void)n; (void)i;
    return NULL;
}

/* Fail for a name that is not valid on this target, saying so. */
static void ms_fail_name(const char *name, const char *what)
{
    const char *arch = ms_other_arch(name);
    if (arch)
        tcc_error("'%s' is an %s %s, but the target here is %s: "
                  "MSVC-style asm is assembled with the target's own "
                  "instruction set only", name, arch, what, MS_TNAME);
    tcc_error("unknown %s '%s' in MSVC-style asm for target %s",
              what, name, MS_TNAME);
}

/* ----- registers ----- */

/* If NAME (already lowercased) is an x86 register, return 1 and
   fill the operand type and register number with the same values
   the AT&T parser produces for it (including the OP_EAX/OP_CL/
   OP_DX decorations). */
static int ms_reg_lookup(const char *name, uint32_t *type, int *reg)
{
    static const struct { const char *name; uint32_t type; int8_t reg; } tab[] = {
        { "rax", OP_REG64, 0 }, { "rcx", OP_REG64, 1 },
        { "rdx", OP_REG64, 2 }, { "rbx", OP_REG64, 3 },
        { "rsp", OP_REG64, 4 }, { "rbp", OP_REG64, 5 },
        { "rsi", OP_REG64, 6 }, { "rdi", OP_REG64, 7 },
        { "eax", OP_REG32, 0 }, { "ecx", OP_REG32, 1 },
        { "edx", OP_REG32, 2 }, { "ebx", OP_REG32, 3 },
        { "esp", OP_REG32, 4 }, { "ebp", OP_REG32, 5 },
        { "esi", OP_REG32, 6 }, { "edi", OP_REG32, 7 },
        { "ax", OP_REG16, 0 }, { "cx", OP_REG16, 1 },
        { "dx", OP_REG16, 2 }, { "bx", OP_REG16, 3 },
        { "sp", OP_REG16, 4 }, { "bp", OP_REG16, 5 },
        { "si", OP_REG16, 6 }, { "di", OP_REG16, 7 },
        { "al", OP_REG8, 0 }, { "cl", OP_REG8, 1 },
        { "dl", OP_REG8, 2 }, { "bl", OP_REG8, 3 },
        { "ah", OP_REG8, 4 }, { "ch", OP_REG8, 5 },
        { "dh", OP_REG8, 6 }, { "bh", OP_REG8, 7 },
        { "spl", OP_REG8 | OP_REG8_LOW, 4 }, { "bpl", OP_REG8 | OP_REG8_LOW, 5 },
        { "sil", OP_REG8 | OP_REG8_LOW, 6 }, { "dil", OP_REG8 | OP_REG8_LOW, 7 },
        { "rip", OP_REG64, -2 },
    };
    int i, n;
    for (i = 0; i < (int)(sizeof(tab) / sizeof(tab[0])); i++) {
        if (!strcmp(name, tab[i].name)) {
            *type = tab[i].type;
            *reg = tab[i].reg;
            goto decorate;
        }
    }
    /* r8-r15 with optional b/w/d suffix */
    if (name[0] == 'r' && name[1] >= '0' && name[1] <= '9') {
        char *e;
        long v = strtol(name + 1, &e, 10);
        if (v >= 8 && v <= 15) {
            if (*e == '\0') { *type = OP_REG64; *reg = (int)v; goto decorate; }
            if (e[1] == '\0' && *e == 'd') { *type = OP_REG32; *reg = (int)v; goto decorate; }
            if (e[1] == '\0' && *e == 'w') { *type = OP_REG16; *reg = (int)v; goto decorate; }
            if (e[1] == '\0' && *e == 'b') { *type = OP_REG8; *reg = (int)v; goto decorate; }
        }
    }
    /* xmm0-xmm15, mm0-mm7 */
    if (!strncmp(name, "xmm", 3) && name[3]) {
        char *e;
        long v = strtol(name + 3, &e, 10);
        if (*e == '\0' && v <= 15) { *type = OP_SSE; *reg = (int)v; return 1; }
    }
    if (!strncmp(name, "mm", 2) && name[2]) {
        char *e;
        long v = strtol(name + 2, &e, 10);
        if (*e == '\0' && v <= 7) { *type = OP_MMX; *reg = (int)v; return 1; }
    }
    (void)n;
    return 0;
decorate:
    if ((*type & OP_REG) && *reg == TREG_XAX)
        *type |= OP_EAX;
    else if (*type == OP_REG8 && *reg == TREG_XCX)
        *type |= OP_CL;
    else if (*type == OP_REG16 && *reg == TREG_XDX)
        *type |= OP_DX;
    return 1;
}

/* The 64-bit register a register operand writes (ah writes rax). */
static int ms_arch_reg(uint32_t type, int reg)
{
    if ((type & OP_REG8) && !(type & OP_REG8_LOW) && reg >= 4 && reg <= 7)
        return reg - 4; /* ah/ch/dh/bh */
    return reg;
}

/* Size index (0=byte .. 3=qword) of a register type, or -1. */
static int ms_reg_size(uint32_t type)
{
    if (type & OP_REG8) return 0;
    if (type & OP_REG16) return 1;
    if (type & OP_REG32) return 2;
    if (type & OP_REG64) return 3;
    return -1;
}

/* ----- operand construction helpers ----- */

typedef struct MSOperand {
    Operand op;
    int size;    /* operand size index 0..3, or -1 when unknown */
    int is_reg;
    int is_mem;
    int is_addr; /* bare function/label address */
    int archreg; /* when is_reg: the 64-bit register written */
} MSOperand;

static void ms_op_init(MSOperand *o)
{
    memset(o, 0, sizeof(*o));
    o->op.reg = -1;
    o->op.reg2 = -1;
    o->size = -1;
    o->archreg = -1;
}

/* Fill an immediate operand exactly like the '$' case of
   parse_operand() does. */
static void ms_make_immediate(MSOperand *o, uint64_t v, Sym *sym)
{
    o->op.type = OP_IM32;
    o->op.e.v = v;
    o->op.e.sym = sym;
    o->op.e.pcrel = 0;
    if (!sym) {
        if (v == (uint8_t)v)
            o->op.type |= OP_IM8;
        if (v == (int8_t)v)
            o->op.type |= OP_IM8S;
        if (v == (uint16_t)v)
            o->op.type |= OP_IM16;
        if (v != (int32_t)v && v != (uint32_t)v)
            o->op.type = OP_IM64;
    }
}

/* Operand size index implied by a C type, or -1 when the type has
   no scalar operand size.  An array name stands for its first
   element, as in MASM. */
static int ms_type_opsize(CType *type)
{
    int align, sz;
    if ((type->t & VT_ARRAY) && type->ref)
        type = &type->ref->type;
    sz = type_size(type, &align);
    switch (sz) {
    case 1: return 0;
    case 2: return 1;
    case 4: return 2;
    case 8: return 3;
    default: return -1;
    }
}

/* Parse an integer constant at p: decimal, 0x hex, a MASM radix
   suffix (h/b/o/d, the token must start with a digit), or a
   character literal.  On success return 1 and set *out / *end. */
static int ms_parse_number(const char *p, uint64_t *out, const char **end)
{
    char buf[40];
    int n = 0, base = 10;
    const char *q = p;
    if (*p == '\'') {
        int c;
        p++;
        if (*p == '\\') {
            p++;
            switch (*p) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case '0': c = '\0'; break;
            default: c = (unsigned char)*p; break;
            }
            if (*p) p++;
        } else {
            c = (unsigned char)*p;
            if (*p) p++;
        }
        if (*p != '\'')
            return 0;
        *out = (uint64_t)c;
        *end = p + 1;
        return 1;
    }
    while ((*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'z') ||
           (*q >= 'A' && *q <= 'Z'))
        q++;
    if (q == p || q - p >= (long)sizeof(buf))
        return 0;
    memcpy(buf, p, q - p);
    buf[q - p] = '\0';
    n = (int)(q - p);
    if (n > 2 && buf[0] == '0' && (buf[1] == 'x' || buf[1] == 'X')) {
        base = 16;
    } else if (buf[n - 1] == 'h' || buf[n - 1] == 'H') {
        buf[--n] = '\0';
        base = 16;
    } else if (buf[n - 1] == 'b' || buf[n - 1] == 'B') {
        int i;
        for (i = 0; i < n - 1; i++)
            if (buf[i] != '0' && buf[i] != '1')
                return 0;
        buf[--n] = '\0';
        base = 2;
    } else if (buf[n - 1] == 'o' || buf[n - 1] == 'O' ||
               buf[n - 1] == 'q' || buf[n - 1] == 'Q') {
        buf[--n] = '\0';
        base = 8;
    } else if (buf[n - 1] == 'd' || buf[n - 1] == 'D') {
        buf[--n] = '\0';
        base = 10;
    }
    {
        char *e;
        unsigned long long v = strtoull(buf, &e, base);
        if (*e != '\0')
            return 0;
        *out = (uint64_t)v;
        *end = q;
        return 1;
    }
}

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
                  "operand (MSVC-style asm for target %s)",
                  name, MS_TNAME);
    return NULL;
}

/* Labels defined by the block currently being assembled (token
   ids), collected from its lines before parsing so that forward
   jumps resolve; asm_ms_label_defined additionally covers labels
   defined by earlier blocks. */
static int *ms_block_labels;
static int ms_nb_block_labels;

static int ms_label_known(int v)
{
    int i;
    for (i = 0; i < ms_nb_block_labels; i++)
        if (ms_block_labels[i] == v)
            return 1;
    return asm_ms_label_defined(v);
}

/* A bare identifier in operand position, resolved with the
   memory-direct model.  FOR_BRANCH selects label priority (a
   jump/call target that names a block label means the label). */
static void ms_resolve_ident(TCCState *s1, const char *name,
                             MSOperand *out, int for_branch)
{
    int v = tok_alloc_const(name);
    int kind = 0;
    Sym *s;
    (void)s1;
    if (for_branch && ms_label_known(v)) {
        out->op.type = OP_EA | OP_ADDR;
        out->op.reg = -2;
        out->op.e.sym = get_asm_sym(v, NULL);
        out->is_addr = 1;
        return;
    }
    s = ms_c_sym(name, &kind);
    if (s) {
        switch (kind) {
        case 'l':
            out->op.type = OP_EA;
            out->op.reg = 5; /* rbp: the frame base of this compiler */
            out->op.reg2 = -1;
            out->op.e.v = s->c;
            out->is_mem = 1;
            out->size = ms_type_opsize(&s->type);
            return;
        case 'g':
            out->op.type = OP_EA | OP_ADDR;
            out->op.reg = -2; /* rip-relative, as MSVC emits for x64 */
            out->op.e.sym = get_asm_sym(v, NULL);
            out->is_mem = 1;
            out->size = ms_type_opsize(&s->type);
            return;
        case 'f':
            out->op.type = OP_EA | OP_ADDR;
            out->op.reg = -2;
            out->op.e.sym = get_asm_sym(v, NULL);
            out->is_addr = 1;
            return;
        case 'c':
            ms_make_immediate(out, (uint64_t)s->c, NULL);
            return;
        }
    }
    if (ms_label_known(v)) {
        out->op.type = OP_EA | OP_ADDR;
        out->op.reg = -2;
        out->op.e.sym = get_asm_sym(v, NULL);
        out->is_addr = 1;
        return;
    }
    ms_fail_name(name, "name");
}

/* Parse the inside of a [...] address expression into OUT (an EA
   operand under construction).  PP points just after '[' and is
   advanced past the ']'. */
static void ms_parse_address(TCCState *s1, const char **pp, MSOperand *out)
{
    const char *p = *pp;
    int base = -1, index = -1, shift = 0, have_sym = 0;
    int64_t disp = 0;
    int sign = 1;
    for (;;) {
        char word[64], low[64];
        uint64_t val;
        const char *e;
        p = ms_skip_ws(p);
        if (*p == ']') {
            p++;
            break;
        }
        if (*p == '+' || *p == '-') {
            sign = (*p == '+') ? 1 : -1;
            p++;
            p = ms_skip_ws(p);
        }
        if ((*p >= '0' && *p <= '9') || *p == '\'') {
            /* number, possibly a scale factor: N * reg */
            if (!ms_parse_number(p, &val, &e))
                tcc_error("bad constant in address in MSVC-style asm "
                          "for target %s", MS_TNAME);
            p = ms_skip_ws(e);
            if (*p == '*') {
                uint32_t rt;
                int r;
                p = ms_skip_ws(p + 1);
                p = ms_read_word(p, word, sizeof(word));
                strcpy(low, word);
                ms_lower(low);
                if (!ms_reg_lookup(low, &rt, &r) || r < 0)
                    ms_fail_name(low, "register");
                if (index != -1)
                    tcc_error("more than one index register in address "
                              "in MSVC-style asm for target %s", MS_TNAME);
                if (sign < 0)
                    tcc_error("cannot subtract a register in an address "
                              "in MSVC-style asm for target %s", MS_TNAME);
                switch (val) {
                case 1: shift = 0; break;
                case 2: shift = 1; break;
                case 4: shift = 2; break;
                case 8: shift = 3; break;
                default:
                    tcc_error("address scale must be 1, 2, 4 or 8 in "
                              "MSVC-style asm for target %s", MS_TNAME);
                }
                index = r;
            } else {
                disp += sign * (int64_t)val;
            }
        } else if (ms_id0((unsigned char)*p)) {
            uint32_t rt;
            int r;
            p = ms_read_word(p, word, sizeof(word));
            strcpy(low, word);
            ms_lower(low);
            if (ms_reg_lookup(low, &rt, &r)) {
                const char *q = ms_skip_ws(p);
                if (*q == '*') {
                    /* reg * scale */
                    if (!ms_parse_number(ms_skip_ws(q + 1), &val, &e))
                        tcc_error("bad scale in address in MSVC-style asm "
                                  "for target %s", MS_TNAME);
                    p = e;
                    if (index != -1)
                        tcc_error("more than one index register in address "
                                  "in MSVC-style asm for target %s", MS_TNAME);
                    if (sign < 0)
                        tcc_error("cannot subtract a register in an address "
                                  "in MSVC-style asm for target %s", MS_TNAME);
                    switch (val) {
                    case 1: shift = 0; break;
                    case 2: shift = 1; break;
                    case 4: shift = 2; break;
                    case 8: shift = 3; break;
                    default:
                        tcc_error("address scale must be 1, 2, 4 or 8 in "
                                  "MSVC-style asm for target %s", MS_TNAME);
                    }
                    index = r;
                } else if (r == -2) {
                    /* rip: only as the sole base */
                    if (base != -1 || index != -1)
                        tcc_error("rip cannot be combined in an address "
                                  "in MSVC-style asm for target %s", MS_TNAME);
                    base = -2;
                } else if (sign < 0) {
                    tcc_error("cannot subtract a register in an address "
                              "in MSVC-style asm for target %s", MS_TNAME);
                } else if (base == -1) {
                    base = r;
                } else if (index == -1) {
                    index = r;
                    shift = 0;
                } else {
                    tcc_error("more than two registers in an address in "
                              "MSVC-style asm for target %s", MS_TNAME);
                }
            } else {
                /* a C name or label inside the brackets */
                int kind = 0;
                Sym *s = ms_c_sym(word, &kind);
                if (s && kind == 'l') {
                    if (base != -1 && base != 5)
                        tcc_error("address has more than one base in "
                                  "MSVC-style asm for target %s", MS_TNAME);
                    if (sign < 0)
                        tcc_error("cannot subtract a variable in an "
                                  "address in MSVC-style asm for target %s",
                                  MS_TNAME);
                    base = 5; /* rbp */
                    disp += s->c;
                    if (out->size < 0)
                        out->size = ms_type_opsize(&s->type);
                } else if (s && kind == 'c') {
                    disp += sign * (int64_t)s->c;
                } else if (s || ms_label_known(tok_alloc_const(word))) {
                    if (have_sym)
                        tcc_error("more than one symbol in an address in "
                                  "MSVC-style asm for target %s", MS_TNAME);
                    if (sign < 0)
                        tcc_error("cannot subtract a symbol in an address "
                                  "in MSVC-style asm for target %s", MS_TNAME);
                    have_sym = 1;
                    out->op.e.sym = get_asm_sym(tok_alloc_const(word), NULL);
                } else {
                    ms_fail_name(word, "name");
                }
            }
        } else {
            tcc_error("bad term in address in MSVC-style asm for "
                      "target %s", MS_TNAME);
        }
        sign = 1;
        p = ms_skip_ws(p);
        if (*p == ']') {
            p++;
            break;
        }
        if (*p != '+' && *p != '-')
            tcc_error("expected '+', '-' or ']' in address in "
                      "MSVC-style asm for target %s", MS_TNAME);
    }
    out->op.type = OP_EA;
    /* a lone symbol in brackets is rip-relative on x86-64 */
    out->op.reg = (base == -1 && index == -1 && out->op.e.sym) ? -2 : base;
    out->op.reg2 = index;
    out->op.shift = shift;
    out->op.e.v = (uint64_t)disp;
    if (base == -1 && index == -1)
        out->op.type |= OP_ADDR;
    out->is_mem = 1;
    *pp = p;
}

/* Parse one operand's text (a NUL-terminated fragment with no
   top-level comma).  FOR_BRANCH is set for jmp/call-style
   instructions. */
static void ms_parse_operand(TCCState *s1, const char *text,
                             MSOperand *out, int *seg_prefix, int for_branch)
{
    const char *p = ms_skip_ws(text);
    int qsize = -1, n;
    ms_op_init(out);
    /* size qualifier: BYTE/WORD/DWORD/QWORD PTR */
    if ((n = ms_kw(p, "byte")) || (n = ms_kw(p, "word")) ||
        (n = ms_kw(p, "dword")) || (n = ms_kw(p, "qword"))) {
        const char *q = ms_skip_ws(p + n);
        qsize = (p[0] == 'b' || p[0] == 'B') ? 0 :
                (p[0] == 'w' || p[0] == 'W') ? 1 :
                (p[0] == 'd' || p[0] == 'D') ? 2 : 3;
        if (!ms_kw(q, "ptr"))
            tcc_error("expected PTR after the size word in MSVC-style "
                      "asm for target %s", MS_TNAME);
        p = ms_skip_ws(q + 3);
    }
    /* segment override: fs:[...] and friends */
    {
        char word[64], low[64];
        const char *q = ms_read_word(p, word, sizeof(word));
        strcpy(low, word);
        ms_lower(low);
        if (*ms_skip_ws(q) == ':' &&
            (!strcmp(low, "es") || !strcmp(low, "cs") ||
             !strcmp(low, "ss") || !strcmp(low, "ds") ||
             !strcmp(low, "fs") || !strcmp(low, "gs"))) {
            static const char *const segs[] = { "es", "cs", "ss", "ds", "fs", "gs" };
            int i;
            if (*seg_prefix)
                tcc_error("more than one segment override in MSVC-style "
                          "asm for target %s", MS_TNAME);
            for (i = 0; i < 6; i++)
                if (!strcmp(low, segs[i]))
                    *seg_prefix = segment_prefixes[i];
            p = ms_skip_ws(q) + 1;
        }
    }
    if (*p == '[') {
        p++;
        ms_parse_address(s1, &p, out);
        p = ms_skip_ws(p);
        if (*p)
            tcc_error("unexpected text after ']' in MSVC-style asm "
                      "for target %s", MS_TNAME);
        if (qsize >= 0)
            out->size = qsize;
        return;
    }
    {
        char word[64], low[64];
        const char *q = ms_read_word(p, word, sizeof(word));
        uint32_t rt;
        int r;
        strcpy(low, word);
        ms_lower(low);
        if (word[0] && ms_reg_lookup(low, &rt, &r)) {
            if (qsize >= 0)
                tcc_error("size qualifier on a register operand in "
                          "MSVC-style asm for target %s", MS_TNAME);
            if (r == -2)
                tcc_error("rip can only be used inside a memory operand "
                          "in MSVC-style asm for target %s", MS_TNAME);
            if (*ms_skip_ws(q))
                tcc_error("unexpected text after register in MSVC-style "
                          "asm for target %s", MS_TNAME);
            out->op.type = rt;
            out->op.reg = r;
            out->is_reg = 1;
            out->archreg = ms_arch_reg(rt, r);
            out->size = ms_reg_size(rt);
            return;
        }
        if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '\'') {
            uint64_t val;
            const char *e;
            int neg = 0;
            if (*p == '-' || *p == '+') {
                neg = (*p == '-');
                p = ms_skip_ws(p + 1);
            }
            if (!ms_parse_number(p, &val, &e))
                tcc_error("bad constant in MSVC-style asm for target %s",
                          MS_TNAME);
            if (*ms_skip_ws(e))
                tcc_error("unexpected text after constant in MSVC-style "
                          "asm for target %s", MS_TNAME);
            if (qsize >= 0)
                tcc_error("size qualifier on a constant in MSVC-style "
                          "asm for target %s", MS_TNAME);
            ms_make_immediate(out, neg ? (uint64_t)(-(int64_t)val) : val, NULL);
            return;
        }
        if (word[0]) {
            /* identifier: a C name, a label, or var[...] */
            const char *after = ms_skip_ws(q);
            if (*after == '[') {
                /* variable[reg...]: resolve the variable first */
                MSOperand base;
                ms_op_init(&base);
                ms_resolve_ident(s1, word, &base, 0);
                if (!base.is_mem || base.is_addr)
                    tcc_error("'%s' cannot be indexed in MSVC-style asm "
                              "for target %s", word, MS_TNAME);
                *out = base;
                p = after + 1;
                /* merge: parse the bracket expression into a scratch
                   operand, then fold it into the base operand */
                {
                    MSOperand idx;
                    ms_op_init(&idx);
                    ms_parse_address(s1, &p, &idx);
                    if (idx.op.e.sym)
                        tcc_error("more than one symbol in an address in "
                                  "MSVC-style asm for target %s", MS_TNAME);
                    if (out->op.reg == 5 && idx.op.reg != -1) {
                        /* local base [rbp+c]: the bracket may add an
                           index (and a displacement) */
                        if (idx.op.reg2 != -1)
                            tcc_error("more than two registers in an "
                                      "address in MSVC-style asm for "
                                      "target %s", MS_TNAME);
                        out->op.reg2 = idx.op.reg;
                        out->op.shift = idx.op.shift;
                        out->op.e.v += idx.op.e.v;
                    } else if (out->op.reg == -1 && out->op.e.sym) {
                        /* global base: the bracket adds base/index */
                        out->op.reg = idx.op.reg;
                        out->op.reg2 = idx.op.reg2;
                        out->op.shift = idx.op.shift;
                        out->op.e.v += idx.op.e.v;
                        out->op.type &= ~OP_ADDR;
                    } else {
                        tcc_error("cannot index '%s' this way in "
                                  "MSVC-style asm for target %s",
                                  word, MS_TNAME);
                    }
                }
                p = ms_skip_ws(p);
                if (*p)
                    tcc_error("unexpected text after ']' in MSVC-style "
                              "asm for target %s", MS_TNAME);
                if (qsize >= 0)
                    out->size = qsize;
                return;
            }
            if (*after)
                tcc_error("unexpected text after '%s' in MSVC-style asm "
                          "for target %s", word, MS_TNAME);
            ms_resolve_ident(s1, word, out, for_branch);
            if (qsize >= 0) {
                if (out->is_mem)
                    out->size = qsize;
                else if (!out->is_addr)
                    tcc_error("size qualifier on a non-memory operand in "
                              "MSVC-style asm for target %s", MS_TNAME);
            }
            return;
        }
    }
    tcc_error("bad operand in MSVC-style asm for target %s", MS_TNAME);
}

/* ----- instruction lines ----- */

typedef struct MSLine {
    int opcode;        /* token for asm_opcode_emit */
    int prefix_opcode; /* 0, or a prefix token (rep/lock/...) */
    Operand ops[MAX_OPERANDS];
    int nb_ops;
    int seg_prefix;
    uint32_t written;  /* mask of written 64-bit registers */
} MSLine;

static int ms_is_prefix(const char *mn)
{
    return !strcmp(mn, "rep") || !strcmp(mn, "repe") ||
           !strcmp(mn, "repz") || !strcmp(mn, "repne") ||
           !strcmp(mn, "repnz") || !strcmp(mn, "lock");
}

/* Does this mnemonic keep address operands in EA (displacement)
   form instead of turning them into immediate addresses? */
static int ms_keeps_addr(const char *mn)
{
    if (mn[0] == 'j') /* jmp and all jcc */
        return 1;
    return !strcmp(mn, "call") || !strcmp(mn, "lea") ||
           !strcmp(mn, "loop") || !strcmp(mn, "loope") ||
           !strcmp(mn, "loopne") || !strcmp(mn, "loopz") ||
           !strcmp(mn, "loopnz");
}

/* Registers written by MN with NB_OPS operands in Intel order,
   beyond the plain "first operand is the destination" rule. */
static uint32_t ms_implicit_written(const char *mn, int nb_ops)
{
    if (!strcmp(mn, "mul") || !strcmp(mn, "div") || !strcmp(mn, "idiv") ||
        (!strcmp(mn, "imul") && nb_ops == 1))
        return (1u << 0) | (1u << 2); /* rax, rdx */
    if (!strcmp(mn, "cpuid"))
        return (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3);
    if (!strcmp(mn, "rdtsc") || !strcmp(mn, "xgetbv"))
        return (1u << 0) | (1u << 2);
    if (!strcmp(mn, "rdtscp"))
        return (1u << 0) | (1u << 1) | (1u << 2);
    /* string instructions (any size spelling) */
    if (!strncmp(mn, "movs", 4) || !strncmp(mn, "cmps", 4))
        return (1u << 6) | (1u << 7) | (1u << 1); /* rsi, rdi, rcx */
    if (!strncmp(mn, "stos", 4) || !strncmp(mn, "scas", 4) ||
        !strncmp(mn, "ins", 3))
        return (1u << 7) | (1u << 1); /* rdi, rcx */
    if (!strncmp(mn, "lods", 4) || !strncmp(mn, "outs", 4))
        return (1u << 6) | (1u << 1); /* rsi, rcx */
    return 0;
}

/* Parse one instruction line.  Returns 1 when the line held an
   instruction, 0 when it was blank. */
/* Whether TOK is an opcode token the x86 assembler actually
   knows: the zero-operand range, or a token inside the family
   span of some asm_instrs entry (the same table the encoder
   matches against).  A name that was freshly allocated as a
   plain identifier by the lookup above is not known, which is
   what keeps a foreign architecture's mnemonics from ever being
   accepted here. */
static int ms_opcode_known(int opcode)
{
    const ASMInstr *pa;
    if (opcode >= TOK_ASM_first && opcode <= TOK_ASM_last)
        return 1;
    for (pa = asm_instrs; pa->sym != 0; pa++) {
        int it = pa->instr_type & OPCT_MASK;
        int span;
        if (it == OPC_FARITH) {
            int d = opcode - pa->sym;
            if (d >= 0 && d < 8 * 6 && (d % 6) == 0)
                return 1;
            continue;
        }
        switch (it) {
        case OPC_ARITH: span = 8 * NBWLX; break;
        case OPC_SHIFT: span = 7 * NBWLX; break;
        case OPC_TEST:  span = NB_TEST_OPCODES; break;
        default:        span = NBWLX; break;
        }
        if (opcode >= pa->sym && opcode < pa->sym + span)
            return 1;
    }
    return 0;
}

static int ms_parse_instruction(TCCState *s1, char *line, MSLine *out)
{
    char mn[64], mn_low[64];
    const char *p = ms_skip_ws(line);
    MSOperand infos[MAX_OPERANDS];
    int nb = 0, i, s;
    memset(out, 0, sizeof(*out));
    out->prefix_opcode = 0;
    out->seg_prefix = 0;
    if (!*p)
        return 0;
    p = ms_read_word(p, mn, sizeof(mn));
    strcpy(mn_low, mn);
    ms_lower(mn_low);
    if (ms_is_prefix(mn_low)) {
        const char *q = ms_skip_ws(p);
        if (*q) {
            out->prefix_opcode = tok_alloc_const(mn_low);
            p = ms_read_word(q, mn, sizeof(mn));
            strcpy(mn_low, mn);
            ms_lower(mn_low);
        } else {
            /* a lone prefix: emit it as a zero-operand opcode */
            out->opcode = tok_alloc_const(mn_low);
            out->nb_ops = 0;
            return 1;
        }
    }
    /* split the operand text at top-level commas */
    {
        char obuf[1024];
        char *r = (char *)ms_skip_ws(p);
        int depth = 0, inq = 0;
        char *start = r;
        if ((int)strlen(r) >= (int)sizeof(obuf))
            tcc_error("operand text too long in MSVC-style asm for "
                      "target %s", MS_TNAME);
        strcpy(obuf, r);
        r = obuf;
        start = r;
        for (;;) {
            char c = *r;
            if (c == '\'') inq = !inq;
            if (!inq) {
                if (c == '[') depth++;
                else if (c == ']') depth--;
            }
            if ((c == ',' && depth == 0) || c == '\0') {
                int last = (c == '\0');
                char save = *r;
                char frag[1024];
                if (nb >= MAX_OPERANDS)
                    tcc_error("too many operands in MSVC-style asm for "
                              "target %s", MS_TNAME);
                *r = '\0';
                strcpy(frag, start);
                if (*ms_skip_ws(frag)) {
                    ms_parse_operand(s1, frag, &infos[nb],
                                     &out->seg_prefix,
                                     ms_keeps_addr(mn_low));
                    nb++;
                } else if (!last) {
                    tcc_error("empty operand in MSVC-style asm for "
                              "target %s", MS_TNAME);
                }
                *r = save;
                if (last)
                    break;
                start = r + 1;
            }
            r++;
        }
    }
    out->nb_ops = nb;
    /* written registers, from the Intel-order operands */
    out->written = ms_implicit_written(mn_low, nb);
    if (nb >= 1 && infos[0].is_reg) {
        /* the first operand is the destination, except for the
           instructions that only read it */
        if (strcmp(mn_low, "cmp") && strcmp(mn_low, "test") &&
            strcmp(mn_low, "push") && strcmp(mn_low, "jmp") &&
            strcmp(mn_low, "call") && strcmp(mn_low, "bt") &&
            strcmp(mn_low, "mul") && strcmp(mn_low, "div") &&
            strcmp(mn_low, "idiv") &&
            !(nb == 1 && !strcmp(mn_low, "imul")))
            out->written |= 1u << infos[0].archreg;
        if (!strcmp(mn_low, "xchg") && nb >= 2 && infos[1].is_reg)
            out->written |= 1u << infos[1].archreg;
    }
    /* consistency: two plain register operands of a size-family
       instruction must agree in size (MASM rejects this too; the
       encoder would otherwise silently use one size) */
    {
        int rsize = -1;
        for (i = 0; i < nb; i++) {
            uint32_t t;
            if (!infos[i].is_reg)
                continue;
            t = infos[i].op.type;
            if (t & (OP_SSE | OP_MMX | OP_CL | OP_DX))
                continue;
            if (rsize < 0)
                rsize = infos[i].size;
            else if (infos[i].size != rsize &&
                     strcmp(mn_low, "movzx") && strcmp(mn_low, "movsx") &&
                     strcmp(mn_low, "movsxd"))
                tcc_error("register size mismatch in '%s' in MSVC-style "
                          "asm for target %s", mn_low, MS_TNAME);
        }
    }
    /* address operands become immediate addresses, except on the
       instructions whose operand is an address by nature */
    if (!ms_keeps_addr(mn_low)) {
        for (i = 0; i < nb; i++) {
            if (infos[i].is_addr) {
                Sym *sym = infos[i].op.e.sym;
                uint64_t v = infos[i].op.e.v;
                ms_op_init(&infos[i]);
                ms_make_immediate(&infos[i], v, sym);
            }
        }
    }
    /* jmp/call through a register or memory operand are indirect */
    if (!strcmp(mn_low, "jmp") || !strcmp(mn_low, "call")) {
        for (i = 0; i < nb; i++)
            if (!infos[i].is_addr && (infos[i].is_reg || infos[i].is_mem))
                infos[i].op.type |= OP_INDIR;
    }
    /* operand size: a register speaks first, then an explicit PTR
       qualifier, then a variable's type size */
    s = -1;
    for (i = 0; i < nb; i++)
        if (infos[i].is_reg && infos[i].size >= 0) {
            s = infos[i].size;
            break;
        }
    if (s < 0)
        for (i = 0; i < nb; i++)
            if (infos[i].size >= 0) {
                s = infos[i].size;
                break;
            }
    /* opcode token: the suffixed variant when a size is known,
       else the bare mnemonic; both must be real asm tokens */
    out->opcode = -1;
    if (!strcmp(mn_low, "movzx") || !strcmp(mn_low, "movsx") ||
        !strcmp(mn_low, "movsxd")) {
        int sd, ss;
        char name[16];
        if (nb != 2 || !infos[0].is_reg)
            tcc_error("'%s' needs a register destination and a source "
                      "in MSVC-style asm for target %s", mn_low, MS_TNAME);
        sd = infos[0].size;
        ss = infos[1].size;
        if (!strcmp(mn_low, "movsxd")) {
            ss = 2;
            sd = 3;
        }
        if (sd < 0 || ss < 0 || sd == ss)
            tcc_error("'%s' needs two different known operand sizes in "
                      "MSVC-style asm for target %s", mn_low, MS_TNAME);
        snprintf(name, sizeof(name), "%s%c%c",
                 mn_low[3] == 'z' ? "movz" : "movs",
                 "bwlq"[ss], "bwlq"[sd]);
        out->opcode = tok_alloc_const(name);
        if (!ms_opcode_known(out->opcode))
            tcc_error("unsupported '%s' size combination in MSVC-style "
                      "asm for target %s", mn_low, MS_TNAME);
    } else {
        if (s >= 0) {
            char buf[80];
            int st;
            snprintf(buf, sizeof(buf), "%s%c", mn_low, "bwlq"[s]);
            st = tok_alloc_const(buf);
            if (ms_opcode_known(st))
                out->opcode = st;
        }
        if (out->opcode < 0) {
            int bt = tok_alloc_const(mn_low);
            if (ms_opcode_known(bt))
                out->opcode = bt;
        }
        if (out->opcode < 0)
            ms_fail_name(mn_low, "instruction");
    }
    /* a memory operand whose variable size is known must agree
       with the instruction size (a PTR qualifier, already folded
       into .size, is the sanctioned override) */
    for (i = 0; i < nb; i++) {
        if (infos[i].is_mem && infos[i].size >= 0 && s >= 0 &&
            infos[i].size != s &&
            strcmp(mn_low, "movzx") && strcmp(mn_low, "movsx") &&
            strcmp(mn_low, "movsxd") && strcmp(mn_low, "lea"))
            tcc_error("operand size mismatch in '%s' in MSVC-style asm "
                      "for target %s (use a PTR qualifier to override)",
                      mn_low, MS_TNAME);
    }
    /* reverse into AT&T written order for the shared encoder */
    for (i = 0; i < nb; i++)
        out->ops[i] = infos[nb - 1 - i].op;
    return 1;
}

static void ms_emit_push(int reg)
{
    if (reg >= 8)
        g(0x41);
    g(0x50 + (reg & 7));
}

static void ms_emit_pop(int reg)
{
    if (reg >= 8)
        g(0x41);
    g(0x58 + (reg & 7));
}

/* Assemble one MSVC-style block: LINES are the instruction lines
   of one block (or the single line of a single-line form).  The
   block's labels are collected from the lines before parsing and
   defined, in order, through asm_ms_define_label while emitting.
   Two passes over the parsed lines: first parse everything
   (collecting the registers the block writes, so a parse error
   leaves no code behind), then emit, saving and restoring the
   written nonvolatile registers around the block. */
typedef struct MSBlockLine {
    MSLine ins;
    int label;      /* token id of a label defined at this line, or 0 */
    int has_ins;
} MSBlockLine;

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

ST_FUNC void asm_ms_block(TCCState *s1, char **lines, int nb_lines,
                          int *line_nos)
{
    MSBlockLine *bl;
    int i, n, first;
    uint32_t written = 0;
    static const int nonvol[] = { 3, 5, 6, 7, 12, 13, 14, 15 };
    int saved[8], n_saved = 0;

    bl = tcc_mallocz(sizeof(MSBlockLine) * (nb_lines > 0 ? nb_lines : 1));
    ms_block_labels =
        tcc_mallocz(sizeof(int) * (nb_lines > 0 ? nb_lines : 1));
    ms_nb_block_labels = 0;

    /* first collect the block's labels, so forward jumps resolve */
    for (i = 0; i < nb_lines; i++) {
        const char *rest;
        bl[i].label = ms_split_label(lines[i], &rest);
        if (bl[i].label)
            ms_block_labels[ms_nb_block_labels++] = bl[i].label;
    }
    /* then parse every line: an error anywhere aborts the compile
       before a single byte of the block has been emitted */
    for (i = 0; i < nb_lines; i++) {
        const char *rest;
        file->line_num = line_nos[i];
        ms_split_label(lines[i], &rest);
        if (ms_parse_instruction(s1, rest, &bl[i].ins)) {
            bl[i].has_ins = 1;
            written |= bl[i].ins.written;
        }
    }
    tcc_free(ms_block_labels);
    ms_block_labels = NULL;
    ms_nb_block_labels = 0;

    for (i = 0; i < 8; i++)
        if (written & (1u << nonvol[i]))
            saved[n_saved++] = nonvol[i];

    /* emit: labels in order, with the non-volatile registers the
       block writes saved before it and restored after it */
    first = 1;
    for (i = 0; i < nb_lines; i++) {
        file->line_num = line_nos[i];
        if (bl[i].label)
            asm_ms_define_label(bl[i].label);
        if (!bl[i].has_ins)
            continue;
        if (first) {
            for (n = 0; n < n_saved; n++)
                ms_emit_push(saved[n]);
            first = 0;
        }
        asm_opcode_emit(s1, bl[i].ins.opcode, bl[i].ins.ops,
                        bl[i].ins.nb_ops, bl[i].ins.seg_prefix);
    }
    for (n = n_saved - 1; n >= 0; n--)
        ms_emit_pop(saved[n]);
    tcc_free(bl);
}
#endif /* TCC_TARGET_X86_64 */


/* return the constraint priority (we allocate first the lowest
   numbered constraints) */
static inline int constraint_priority(const char *str)
{
    int priority, c, pr;

    /* we take the lowest priority */
    priority = 0;
    for(;;) {
        c = *str;
        if (c == '\0')
            break;
        str++;
        switch(c) {
        case 'A':
            pr = 0;
            break;
        case 'a':
        case 'b':
        case 'c':
        case 'd':
        case 'S':
        case 'D':
            pr = 1;
            break;
        case 'q':
            pr = 2;
            break;
        case 'r':
	case 'R':
	case 'p':
            pr = 3;
            break;
        case 'N':
        case 'M':
        case 'I':
	case 'e':
        case 'i':
        case 'm':
        case 'g':
            pr = 4;
            break;
        default:
            tcc_error("unknown constraint '%c'", c);
            pr = 0;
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

/* If t (a token) is of the form "%reg" or "reg" return the register number and
   type, otherwise return -1. With GCC the % is optional, too. */
ST_FUNC int asm_parse_regvar (int t)
{
    const char *s;
    Operand op;
    if (t < TOK_IDENT || (t & SYM_FIELD))
        return -1;
    s = table_ident[t - TOK_IDENT]->str;
    if (s[0] == '%')
        ++s;
    t = tok_alloc_const(s);
    unget_tok(t);
    /* Internally the % prefix is required. */
    unget_tok('%');
    parse_operand(tcc_state, &op);
    /* Accept only integer regs for now. */
    if (op.type & OP_REG)
        return op.reg;
    else
        return -1;
}

#define REG_OUT_MASK 0x01
#define REG_IN_MASK  0x02

#define is_reg_allocated(reg) (regs_allocated[reg] & reg_mask)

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

    /* init fields */
    for(i=0;i<nb_operands;i++) {
        op = &operands[i];
        op->input_index = -1;
        op->ref_index = -1;
        op->reg = -1;
        op->is_memory = 0;
        op->is_rw = 0;
    }
    /* compute constraint priority and evaluate references to output
       constraints if input constraints */
    for(i=0;i<nb_operands;i++) {
        op = &operands[i];
        str = op->constraint;
        str = skip_constraint_modifiers(str);
        if (isnum(*str) || *str == '[') {
            /* this is a reference to another constraint */
            k = find_constraint(operands, nb_operands, str, NULL);
            if ((unsigned)k >= i || i < nb_outputs)
                tcc_error("invalid reference in constraint %d ('%s')",
                      i, str);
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

    /* sort operands according to their priority */
    for(i=0;i<nb_operands;i++)
        sorted_op[i] = i;
    for(i=0;i<nb_operands - 1;i++) {
        for(j=i+1;j<nb_operands;j++) {
            p1 = operands[sorted_op[i]].priority;
            p2 = operands[sorted_op[j]].priority;
            if (p2 < p1) {
                tmp = sorted_op[i];
                sorted_op[i] = sorted_op[j];
                sorted_op[j] = tmp;
            }
        }
    }

    for(i = 0;i < NB_ASM_REGS; i++) {
        if (clobber_regs[i])
            regs_allocated[i] = REG_IN_MASK | REG_OUT_MASK;
        else
            regs_allocated[i] = 0;
    }
    /* esp cannot be used */
    regs_allocated[4] = REG_IN_MASK | REG_OUT_MASK;
    /* ebp cannot be used yet */
    regs_allocated[5] = REG_IN_MASK | REG_OUT_MASK;

    /* allocate registers and generate corresponding asm moves */
    for(i=0;i<nb_operands;i++) {
        j = sorted_op[i];
        op = &operands[j];
        str = op->constraint;
        /* no need to allocate references */
        if (op->ref_index >= 0)
            continue;
        /* select if register is used for output, input or both */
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
	}
    try_next:
        c = *str++;
        switch(c) {
        case '=':
            goto try_next;
        case '+':
            op->is_rw = 1;
            /* FALL THRU */
        case '&':
            if (j >= nb_outputs)
                tcc_error("'%c' modifier can only be applied to outputs", c);
            reg_mask = REG_IN_MASK | REG_OUT_MASK;
            goto try_next;
        case 'A':
            /* allocate both eax and edx */
            if (is_reg_allocated(TREG_XAX) ||
                is_reg_allocated(TREG_XDX))
                goto try_next;
            op->is_llong = 1;
            op->reg = TREG_XAX;
            regs_allocated[TREG_XAX] |= reg_mask;
            regs_allocated[TREG_XDX] |= reg_mask;
            break;
        case 'a':
            reg = TREG_XAX;
            goto alloc_reg;
        case 'b':
            reg = 3;
            goto alloc_reg;
        case 'c':
            reg = TREG_XCX;
            goto alloc_reg;
        case 'd':
            reg = TREG_XDX;
            goto alloc_reg;
        case 'S':
            reg = 6;
            goto alloc_reg;
        case 'D':
            reg = 7;
        alloc_reg:
            if (op->reg >= 0 && reg != op->reg)
                goto try_next;
            if (is_reg_allocated(reg))
                goto try_next;
            goto reg_found;
        case 'q':
            /* eax, ebx, ecx or edx */
            if (op->reg >= 0) {
                if ((reg = op->reg) < 4)
                    goto reg_found;
            } else for(reg = 0; reg < 4; reg++) {
                if (!is_reg_allocated(reg))
                    goto reg_found;
            }
            goto try_next;
        case 'r':
	case 'R':
	case 'p': /* A general address, for x86(64) any register is acceptable*/
            /* any general register */
            if ((reg = op->reg) >= 0)
                goto reg_found;
            else for(reg = 0; reg < NB_ASM_REGS; reg++) {
                if (!is_reg_allocated(reg))
                    goto reg_found;
            }
            goto try_next;
        reg_found:
            /* now we can reload in the register */
            op->is_llong = 0;
            op->reg = reg;
            regs_allocated[reg] |= reg_mask;
            break;
	case 'e':
        case 'i':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL)) == VT_CONST))
                goto try_next;
            break;
        case 'I':
        case 'N':
        case 'M':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
                goto try_next;
            break;
        case 'm':
        case 'g':
            /* nothing special to do because the operand is already in
               memory, except if the pointer itself is stored in a
               memory variable (VT_LLOCAL case) */
            /* XXX: fix constant case */
            /* if it is a reference to a memory zone, it must lie
               in a register, so we reserve the register in the
               input registers and a load will be generated
               later */
            if (j < nb_outputs || c == 'm') {
                if ((op->vt->r & VT_VALMASK) == VT_LLOCAL) {
                    /* any general register */
                    for(reg = 0; reg < NB_ASM_REGS; reg++) {
                        if (!(regs_allocated[reg] & REG_IN_MASK))
                            goto reg_found1;
                    }
                    goto try_next;
                reg_found1:
                    /* now we can reload in the register */
                    regs_allocated[reg] |= REG_IN_MASK;
                    op->reg = reg;
                    op->is_memory = 1;
                }
            }
            break;
        default:
            tcc_error("asm constraint %d ('%s') could not be satisfied",
                  j, op->constraint);
            break;
        }
        /* if a reference is present for that operand, we assign it too */
        if (op->input_index >= 0) {
            operands[op->input_index].reg = op->reg;
            operands[op->input_index].is_llong = op->is_llong;
        }
    }

    /* compute out_reg. It is used to store outputs registers to memory
       locations references by pointers (VT_LLOCAL case) */
    *pout_reg = -1;
    for(i=0;i<nb_operands;i++) {
        op = &operands[i];
        if (op->reg >= 0 &&
            (op->vt->r & VT_VALMASK) == VT_LLOCAL  &&
            !op->is_memory) {
            for(reg = 0; reg < NB_ASM_REGS; reg++) {
                if (!(regs_allocated[reg] & REG_OUT_MASK))
                    goto reg_found2;
            }
            tcc_error("could not find free output register for reloading");
        reg_found2:
            *pout_reg = reg;
            break;
        }
    }

    /* print sorted constraints */
#ifdef ASM_DEBUG
    for(i=0;i<nb_operands;i++) {
        j = sorted_op[i];
        op = &operands[j];
        printf("%%%d [%s]: \"%s\" r=0x%04x reg=%d\n",
               j,
               op->id ? get_tok_str(op->id, NULL) : "",
               op->constraint,
               op->vt->r,
               op->reg);
    }
    if (*pout_reg >= 0)
        printf("out_reg=%d\n", *pout_reg);
#endif
}

ST_FUNC void subst_asm_operand(CString *add_str,
                              SValue *sv, int modifier)
{
    int r, reg, size, val;

    r = sv->r;
    if ((r & VT_VALMASK) == VT_CONST) {
        if (!(r & VT_LVAL) && modifier != 'c' && modifier != 'n' &&
	    modifier != 'P')
            cstr_ccat(add_str, '$');
        if (r & VT_SYM) {
	    const char *name = get_tok_str(sv->sym->v, NULL);
	    if (sv->sym->v >= SYM_FIRST_ANOM) {
		/* In case of anonymous symbols ("L.42", used
		   for static data labels) we can't find them
		   in the C symbol table when later looking up
		   this name.  So enter them now into the asm label
		   list when we still know the symbol.  */
		get_asm_sym(tok_alloc_const(name), sv->sym);
	    }
            if (tcc_state->leading_underscore)
              cstr_ccat(add_str, '_');
            cstr_cat(add_str, name, -1);
            if ((uint32_t)sv->c.i == 0)
                goto no_offset;
	    cstr_ccat(add_str, '+');
        }
        val = sv->c.i;
        if (modifier == 'n')
            val = -val;
        cstr_printf(add_str, "%d", val);
    no_offset:;
#ifdef TCC_TARGET_X86_64
        if (r & VT_LVAL)
            cstr_cat(add_str, "(%rip)", -1);
#endif
    } else if ((r & VT_VALMASK) == VT_LOCAL) {
        cstr_printf(add_str, "%d(%%%s)", (int)sv->c.i, get_tok_str(TOK_ASM_xax + 5, NULL));
    } else if (r & VT_LVAL) {
        reg = r & VT_VALMASK;
        if (reg >= VT_CONST)
            tcc_internal_error("");
        cstr_printf(add_str, "(%%%s)", get_tok_str(TOK_ASM_xax + reg, NULL));
    } else {
        /* register case */
        reg = r & VT_VALMASK;
        if (reg >= VT_CONST)
            tcc_internal_error("");

        /* choose register operand size */
        if ((sv->type.t & VT_BTYPE) == VT_BYTE ||
	    (sv->type.t & VT_BTYPE) == VT_BOOL)
            size = 1;
        else if ((sv->type.t & VT_BTYPE) == VT_SHORT)
            size = 2;
#ifdef TCC_TARGET_X86_64
        else if ((sv->type.t & VT_BTYPE) == VT_LLONG ||
		 (sv->type.t & VT_BTYPE) == VT_PTR)
            size = 8;
#endif
        else
            size = 4;
        if (size == 1 && reg >= 4)
            size = 4;

        if (modifier == 'b') {
            if (reg >= 4)
                tcc_error("cannot use byte register");
            size = 1;
        } else if (modifier == 'h') {
            if (reg >= 4)
                tcc_error("cannot use byte register");
            size = -1;
        } else if (modifier == 'w') {
            size = 2;
        } else if (modifier == 'k') {
            size = 4;
#ifdef TCC_TARGET_X86_64
        } else if (modifier == 'q') {
            size = 8;
#endif
        }

        if (reg >= 8) {
            cstr_printf(add_str, "%%r%d%c", reg, (size == 1) ? 'b' : ((size == 2) ? 'w' : ((size == 4) ? 'd' : ' ')));
            return;
        }
        switch(size) {
        case -1:
            reg = TOK_ASM_ah + reg;
            break;
        case 1:
            reg = TOK_ASM_al + reg;
            break;
        case 2:
            reg = TOK_ASM_ax + reg;
            break;
        default:
            reg = TOK_ASM_eax + reg;
            break;
#ifdef TCC_TARGET_X86_64
        case 8:
            reg = TOK_ASM_rax + reg;
            break;
#endif
        }
        cstr_printf(add_str, "%%%s", get_tok_str(reg, NULL));
    }
}

/* generate prolog and epilog code for asm statement */
ST_FUNC void asm_gen_code(ASMOperand *operands, int nb_operands,
                         int nb_outputs, int is_output,
                         uint8_t *clobber_regs,
                         int out_reg)
{
    uint8_t regs_allocated[NB_ASM_REGS];
    ASMOperand *op;
    int i, reg;

    /* Strictly speaking %Xbp and %Xsp should be included in the
       call-preserved registers, but currently it doesn't matter.  */
#ifdef TCC_TARGET_X86_64
#ifdef TCC_TARGET_PE
    static const uint8_t reg_saved[] = { 3, 6, 7, 12, 13, 14, 15 };
#else
    static const uint8_t reg_saved[] = { 3, 12, 13, 14, 15 };
#endif
#else
    static const uint8_t reg_saved[] = { 3, 6, 7 };
#endif

    /* mark all used registers */
    memcpy(regs_allocated, clobber_regs, sizeof(regs_allocated));
    for(i = 0; i < nb_operands;i++) {
        op = &operands[i];
        if (op->reg >= 0)
            regs_allocated[op->reg] = 1;
    }
    if (!is_output) {
        /* generate reg save code */
        for(i = 0; i < sizeof(reg_saved)/sizeof(reg_saved[0]); i++) {
            reg = reg_saved[i];
            if (regs_allocated[reg]) {
		if (reg >= 8)
		  g(0x41), reg-=8;
                g(0x50 + reg);
            }
        }

        /* generate load code */
        for(i = 0; i < nb_operands; i++) {
            op = &operands[i];
            if (op->reg >= 0) {
                if ((op->vt->r & VT_VALMASK) == VT_LLOCAL &&
                    op->is_memory) {
                    /* memory reference case (for both input and
                       output cases) */
                    SValue sv;
                    sv = *op->vt;
                    sv.r = (sv.r & ~VT_VALMASK) | VT_LOCAL | VT_LVAL;
                    sv.type.t = VT_PTR;
                    load(op->reg, &sv);
                } else if (i >= nb_outputs || op->is_rw) {
                    /* load value in register */
                    load(op->reg, op->vt);
                    if (op->is_llong) {
                        SValue sv;
                        sv = *op->vt;
                        sv.c.i += 4;
                        load(TREG_XDX, &sv);
                    }
                }
            }
        }
    } else {
        /* generate save code */
        for(i = 0 ; i < nb_outputs; i++) {
            op = &operands[i];
            if (op->reg >= 0) {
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
                    if (op->is_llong) {
                        SValue sv;
                        sv = *op->vt;
                        sv.c.i += 4;
                        store(TREG_XDX, &sv);
                    }
                }
            }
        }
        /* generate reg restore code */
        for(i = sizeof(reg_saved)/sizeof(reg_saved[0]) - 1; i >= 0; i--) {
            reg = reg_saved[i];
            if (regs_allocated[reg]) {
		if (reg >= 8)
		  g(0x41), reg-=8;
                g(0x58 + reg);
            }
        }
    }
}

ST_FUNC void asm_clobber(uint8_t *clobber_regs, const char *str)
{
    int reg;
#ifdef TCC_TARGET_X86_64
    unsigned int type;
#endif

    if (!strcmp(str, "memory") ||
        !strcmp(str, "cc") ||
	!strcmp(str, "flags"))
        return;
    reg = tok_alloc_const(str);
    if (reg >= TOK_ASM_eax && reg <= TOK_ASM_edi) {
        reg -= TOK_ASM_eax;
    } else if (reg >= TOK_ASM_ax && reg <= TOK_ASM_di) {
        reg -= TOK_ASM_ax;
#ifdef TCC_TARGET_X86_64
    } else if (reg >= TOK_ASM_rax && reg <= TOK_ASM_rdi) {
        reg -= TOK_ASM_rax;
    } else if ((reg = asm_parse_numeric_reg(reg, &type)) >= 0) {
	;
#endif
    } else {
        tcc_error("invalid clobber register '%s'", str);
    }
    clobber_regs[reg] = 1;
}
