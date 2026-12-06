#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Parrot Cart contributors
#
# asm99.py -- a small TMS9900 assembler, enough for the tests' cartridge.
#   asm99.py SRC OUT.bin [NAME=VALUE ...]
# The image runs from its first AORG to its last byte, in whole 8K banks.
# Syntax: LABEL OP OPERANDS ; comment. Numbers: >hex or decimal. Directives:
# AORG, EQU, DATA, BYTE, TEXT 'x', EVEN, BSS n, PAD addr (zeros up to addr).
import re, sys

ONE = {'BLWP': 0x0400, 'B': 0x0440, 'X': 0x0480, 'CLR': 0x04C0, 'NEG': 0x0500, 'INV': 0x0540, 'INC': 0x0580,
       'INCT': 0x05C0, 'DEC': 0x0600, 'DECT': 0x0640, 'BL': 0x0680, 'SWPB': 0x06C0, 'SETO': 0x0700, 'ABS': 0x0740}
TWO = {'SZC': 0x4000, 'SZCB': 0x5000, 'S': 0x6000, 'SB': 0x7000, 'C': 0x8000, 'CB': 0x9000, 'A': 0xA000,
       'AB': 0xB000, 'MOV': 0xC000, 'MOVB': 0xD000, 'SOC': 0xE000, 'SOCB': 0xF000}
JMP = {'JMP': 0x1000, 'JLT': 0x1100, 'JLE': 0x1200, 'JEQ': 0x1300, 'JHE': 0x1400, 'JGT': 0x1500, 'JNE': 0x1600,
       'JNC': 0x1700, 'JOC': 0x1800, 'JNO': 0x1900, 'JL': 0x1A00, 'JH': 0x1B00, 'JOP': 0x1C00}
CRU = {'SBO': 0x1D00, 'SBZ': 0x1E00, 'TB': 0x1F00}
REGOP = {'COC': 0x2000, 'CZC': 0x2400, 'XOR': 0x2800, 'MPY': 0x3800, 'DIV': 0x3C00, 'LDCR': 0x3000, 'STCR': 0x3400}
SHIFT = {'SRA': 0x0800, 'SRL': 0x0900, 'SLA': 0x0A00, 'SRC': 0x0B00}
IMM = {'LI': 0x0200, 'AI': 0x0220, 'ANDI': 0x0240, 'ORI': 0x0260, 'CI': 0x0280}
WONLY = {'STWP': 0x02A0, 'STST': 0x02C0}
IMMONLY = {'LWPI': 0x02E0, 'LIMI': 0x0300}

def split_ops(s):
    out, cur, q = [], '', False
    for ch in s:
        if ch == "'": q = not q
        if ch == ',' and not q: out.append(cur.strip()); cur = ''
        else: cur += ch
    if cur.strip(): out.append(cur.strip())
    return out

class Asm:
    def __init__(self, defs):
        self.sym = dict(defs)
    def val(self, e):
        e = e.strip()
        def tok(m):
            t = m.group(0)
            if t.startswith('>'): return str(int(t[1:], 16))
            if t in self.sym: return str(self.sym[t])
            if re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', t):
                if self.final: raise SystemExit('unknown symbol ' + t)
                return '0'
            return t
        if self.final is None: self.final = False
        x = re.sub(r">[0-9A-Fa-f]+|[A-Za-z_][A-Za-z0-9_]*|\d+", tok, e)
        return int(eval(x)) & 0xFFFF
    def reg(self, e):
        e = e.strip().upper()
        if re.fullmatch(r'R\d+', e): return int(e[1:])
        return self.val(e) & 15
    def gen(self, e):  # -> (T, S, ext or None)
        e = e.strip()
        if e.startswith('*') and e.endswith('+'): return 3, self.reg(e[1:-1]), None
        if e.startswith('*'): return 1, self.reg(e[1:]), None
        if e.startswith('@'):
            m = re.fullmatch(r'@(.*)\((R?\d+)\)', e, re.I)
            if m: return 2, self.reg(m.group(2)), self.val(m.group(1))
            return 2, 0, self.val(e[1:])
        return 0, self.reg(e), None
    def run(self, lines, final):
        self.final = final
        self.pc = 0; self.out = {}
        def w(v): self.out[self.pc] = (v >> 8) & 255; self.out[self.pc + 1] = v & 255; self.pc += 2
        def b(v): self.out[self.pc] = v & 255; self.pc += 1
        for ln in lines:
            ln = ln.split(';')[0].rstrip()
            if not ln.strip(): continue
            m = re.match(r"^(\S+)?\s+(\S+)\s*(.*)$", ln) if ln[0].isspace() else re.match(r"^(\S+)\s+(\S+)\s*(.*)$", ln)
            if not m:
                m2 = re.match(r'^(\S+)\s*$', ln)
                self.sym[m2.group(1)] = self.pc; continue
            label, op, args = m.group(1), m.group(2).upper(), m.group(3).strip()
            if op == 'EQU': self.sym[label] = self.val(args); continue
            if label: self.sym[label] = self.pc
            ops = split_ops(args)
            if op == 'AORG': self.pc = self.val(args); self.base = getattr(self, 'base', self.pc); continue
            if op == 'EVEN': self.pc += self.pc & 1; continue
            if op == 'BSS': self.pc += self.val(args); continue
            if op == 'PAD':
                to = self.val(args)
                while self.pc < to: b(0)
                continue
            if op == 'DATA': [w(self.val(o)) for o in ops]; continue
            if op == 'BYTE': [b(self.val(o)) for o in ops]; continue
            if op == 'TEXT':
                for o in ops: [b(ord(c)) for c in o.strip()[1:-1]]
                continue
            if op in ONE:
                T, S, x = self.gen(ops[0]); w(ONE[op] | T << 4 | S)
                if x is not None: w(x)
            elif op in TWO:
                Ts, S, xs = self.gen(ops[0]); Td, D, xd = self.gen(ops[1])
                w(TWO[op] | Td << 10 | D << 6 | Ts << 4 | S)
                if xs is not None: w(xs)
                if xd is not None: w(xd)
            elif op in JMP:
                t = self.val(ops[0]); d = (t - (self.pc + 2)) // 2
                if final and not -128 <= d <= 127: raise SystemExit('jump too far: ' + ln)
                w(JMP[op] | (d & 255))
            elif op in CRU: w(CRU[op] | (self.val(ops[0]) & 255))
            elif op in REGOP:
                T, S, x = self.gen(ops[0]); D = self.reg(ops[1]) if op not in ('LDCR', 'STCR') else self.val(ops[1]) & 15
                w(REGOP[op] | D << 6 | T << 4 | S)
                if x is not None: w(x)
            elif op in SHIFT: w(SHIFT[op] | (self.val(ops[1]) & 15) << 4 | self.reg(ops[0]))
            elif op in IMM: w(IMM[op] | self.reg(ops[0])); w(self.val(ops[1]))
            elif op in WONLY: w(WONLY[op] | self.reg(ops[0]))
            elif op in IMMONLY: w(IMMONLY[op]); w(self.val(ops[0]))
            elif op == 'RTWP': w(0x0380)
            elif op == 'NOP': w(0x1000)
            else: raise SystemExit('unknown op ' + op + ' in ' + ln)

src, outp = sys.argv[1], sys.argv[2]
defs = {}
for a in sys.argv[3:]:
    k, v = a.split('='); defs[k] = int(v, 0)
lines = open(src).read().splitlines()
a = Asm(defs); a.final = None
a.run(lines, False); a.run(lines, True)
lo, hi = min(a.out), max(a.out) + 1
size = ((hi - lo) + 0x1FFF) // 0x2000 * 0x2000
img = bytearray(size)
for k, v in a.out.items(): img[k - lo] = v
open(outp, 'wb').write(img)
print(f'{outp}: {len(img)} bytes from >{lo:04X}')
