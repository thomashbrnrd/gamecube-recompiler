#!/usr/bin/env python3
"""Quick PowerPC listing of a DOL range, for reading game code while debugging (common opcodes only; others are
printed raw as opN). Usage: tools/ppc_dis.py build/<ID>.dol START END   (hex addresses)
"""
import struct,sys
d=open(sys.argv[1],'rb').read()
offs=struct.unpack('>18I',d[0:72]); addrs=struct.unpack('>18I',d[72:144]); sizes=struct.unpack('>18I',d[144:216])
def rd(a,n):
    for o,ad,s in zip(offs,addrs,sizes):
        if ad<=a<ad+s: return d[o+a-ad:o+a-ad+n]
def w(a): return struct.unpack('>I',rd(a,4))[0]
def s16(x): return x-0x10000 if x&0x8000 else x
def dis(a,x):
    op=x>>26; rt=(x>>21)&31; ra=(x>>16)&31; rb=(x>>11)&31; imm=x&0xFFFF
    if op==14: return f"addi r{rt}, r{ra}, {s16(imm)}" if ra else f"li r{rt}, {s16(imm)}"
    if op==15: return f"addis r{rt}, r{ra}, 0x{imm:x}" if ra else f"lis r{rt}, 0x{imm:x}"
    if op==24: return f"ori r{ra}, r{rt}, 0x{imm:x}"
    if op==18:
        li=x&0x3FFFFFC; li = li-0x4000000 if li&0x2000000 else li
        t=(li if x&2 else a+li)&0xFFFFFFFF; return ("bl" if x&1 else "b")+f" {t:08X}"
    if op==16:
        bd=x&0xFFFC; bd=bd-0x10000 if bd&0x8000 else bd; return f"bc {rt},{ra}, {(a+bd)&0xFFFFFFFF:08X}"
    names={32:'lwz',34:'lbz',40:'lhz',36:'stw',38:'stb',44:'sth',48:'lfs',50:'lfd',52:'stfs'}
    if op in names: return f"{names[op]} r{rt}, {s16(imm)}(r{ra})"
    if op==11: return f"cmpwi cr{rt>>2}, r{ra}, {s16(imm)}"
    if op==10: return f"cmplwi cr{rt>>2}, r{ra}, {imm}"
    if op==21: return f"rlwinm r{ra}, r{rt}, {rb}, {(x>>6)&31}, {(x>>1)&31}"
    if op==31:
        xo=(x>>1)&0x3FF
        if xo==444: return f"or r{ra}, r{rt}, r{rb}"
        if xo==339: return f"mfspr r{rt}"
        if xo==467: return f"mtspr r{rt}"
        if xo==0: return f"cmpw cr{rt>>2}, r{ra}, r{rb}"
        return f"op31 xo={xo} r{rt} r{ra} r{rb}"
    if op==19 and x==0x4e800020: return "blr"
    return f"op{op} {x:08x}"
for a in range(int(sys.argv[2],16), int(sys.argv[3],16), 4):
    print(f"{a:08X} {dis(a,w(a))}")
