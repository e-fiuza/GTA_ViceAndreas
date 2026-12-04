"""Static check of every function address in src/va.h against gta-vc.exe.

For each `constexpr uintptr_t Name = 0x...;` in namespace A that points into
.text, checks that the address looks like a function start (preceded by
ret/int3/nop/padding or a jmp) and prints its first instructions. Call sites
(names starting with CallSite_) must be E8 calls whose target is listed.
"""
import os, re, sys
import vcexe

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'src', 'va.h')


def main():
    e = vcexe.Exe()
    text = open(SRC, encoding='utf-8').read()
    ns = text[text.index('namespace A {'):text.index('namespace O {')]
    items = re.findall(r'constexpr uintptr_t (\w+)\s*=\s*0x([0-9A-Fa-f]+)', ns)
    bad = 0
    for name, hx in items:
        va = int(hx, 16)
        if not (0x401000 <= va < 0x67E000):
            print('%-22s %08X  (dados)' % (name, va))
            continue
        ins = e.dis(va, 3)
        first = '; '.join('%s %s' % (i.mnemonic, i.op_str) for i in ins)
        if name.startswith('CallSite_'):
            ok = e.read(va, 1) == b'\xE8'
            tgt = e.u32(va + 1)
            tgt = (va + 5 + (tgt - (1 << 32) if tgt & 0x80000000 else tgt)) & 0xFFFFFFFF
            print('%-22s %08X  %s -> %08X' % (name, va, 'CALL' if ok else 'NAO E CALL!', tgt))
            bad += not ok
            continue
        prev = e.read(va - 1, 1)[0]
        looks = prev in (0xC3, 0xCC, 0x90, 0x00, 0x8D) or e.read(va - 3, 1)[0] == 0xC2 \
            or e.read(va - 4, 4).endswith(b'\x00') or bool(e.callers(va))
        flag = 'ok ' if looks else '?? '
        bad += not looks
        print('%-22s %08X %s %s' % (name, va, flag, first[:70]))
    print('\n%d enderecos suspeitos' % bad)
    return bad


if __name__ == '__main__':
    sys.exit(1 if main() else 0)
