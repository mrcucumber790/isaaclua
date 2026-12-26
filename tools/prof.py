#!/usr/bin/env python3
"""prof.py <prof_get() text> <isaaclua.elf> <game folder: Repentance.nro, exefs/> [name to break down by caller]
Names the samples of core.prof_start (src/prof.c): share of the time in each module, self time and time with callees
per function. The game folder's names are read from the modules themselves (dynsym)."""
import bisect, collections, os, struct, subprocess, sys


def lz4(b):
    o, i = bytearray(), 0
    while i < len(b):
        t = b[i]; i += 1; l = t >> 4
        while l >= 15 and b[i] == 255: l += 255; i += 1
        if l >= 15: l += b[i]; i += 1
        o += b[i:i + l]; i += l
        if i >= len(b): break
        off = b[i] | b[i + 1] << 8; i += 2; m = t & 15
        while m >= 15 and b[i] == 255: m += 255; i += 1
        if m >= 15: m += b[i]; i += 1
        m += 4
        s = len(o) - off
        if off >= m: o += o[s:s + m]
        else:
            for k in range(m): o.append(o[s + k])
    return bytes(o)


def nso(path):
    d = open(path, 'rb').read(); fl = struct.unpack_from('<I', d, 0xc)[0]; img = {}
    for k in range(3):
        fo, mo, sz = struct.unpack_from('<III', d, 0x10 + k * 0x10)
        b = d[fo:fo + struct.unpack_from('<I', d, 0x60 + 4 * k)[0]]
        img[mo] = lz4(b) if fl >> k & 1 else b
    m = bytearray(max(a + len(b) for a, b in img.items()))
    for a, b in img.items(): m[a:a + len(b)] = b
    return bytes(m), struct.unpack_from('<I', d, 0x18)[0]


def dynsym(m):
    mo = struct.unpack_from('<I', m, 4)[0]; a = mo + struct.unpack_from('<i', m, mo + 4)[0]; d = {}
    while a + 16 <= len(m):
        t, v = struct.unpack_from('<qQ', m, a); a += 16
        if not t: break
        d.setdefault(t, v)
    st, ss = d[6], d[5]; out = []
    for i in range((ss - st) // 24 if ss > st else struct.unpack_from('<I', m, d[4] + 4)[0]):
        nm, info, _, shn, val, sz = struct.unpack_from('<IBBHQQ', m, st + i * 24)
        if shn and val and info & 15 == 2: out.append((val, sz, m[ss + nm:m.index(b'\0', ss + nm)].decode('latin1')))
    return sorted(out)


def load(elf, game):
    r = {}
    t = subprocess.run(['llvm-nm', '-S', '--defined-only', elf], capture_output=True, text=True).stdout
    ours = sorted((int(f[0], 16), int(f[1], 16), f[3]) for f in map(str.split, t.splitlines()) if len(f) == 4 and f[2] in 'tT')
    sect = subprocess.run(['llvm-readelf', '-lW', elf], capture_output=True, text=True).stdout
    size = next(int(f.split()[5], 16) for f in sect.splitlines() if ' LOAD ' in f and ' E ' in f)
    r['isaaclua'] = (ours, (size + 0xfff) & ~0xfff)
    m = open(game + '/Repentance.nro', 'rb').read()
    r['game'] = (dynsym(m), struct.unpack_from('<I', m, 0x24)[0])
    for f in ('rtld', 'main', 'subsdk0', 'subsdk1', 'sdk'):
        m, text = nso(game + '/exefs/' + f)
        try: s = dynsym(m)
        except Exception: s = []
        r[f] = (s, (text + 0xfff) & ~0xfff)
    return r


def main():
    mods = load(sys.argv[2], sys.argv[3]); regions, samples = [], []
    for l in open(sys.argv[1]):
        f = l.split()
        if f[:1] == ['M'] or f[:2] == ['=', 'M']: f = f[-3:]; regions.append((int(f[1], 16), int(f[2], 16)))
        elif f[:1] == ['S']: samples.append([int(x, 16) for x in f[1:]])
    where = []
    for a, n in regions:
        name = next((k for k, v in mods.items() if v[1] == n), '?%x' % n)
        where.append((a, n, name))
    print('modules:', ', '.join('%s %x' % (w[2], w[0]) for w in where))
    keys = {k: [x[0] for x in v[0]] for k, v in mods.items()}; cache = {}

    def sym(a):
        if a in cache: return cache[a]
        r = ('?', '%x' % a)
        for b, n, k in where:
            if b <= a < b + n:
                r = (k, '%s+%x' % (k, a - b))
                if k in mods:
                    i = bisect.bisect_right(keys[k], a - b) - 1
                    if i >= 0:
                        v, sz, nm = mods[k][0][i]
                        if a - b < v + max(sz, 4): r = (k, nm)
                        else: r = (k, '%s~%s+%x' % (k, nm, a - b - v))
        cache[a] = r
        return r
    N = len(samples); selfm, selff, incl, callers = (collections.Counter() for _ in range(4)); want = sys.argv[4] if len(sys.argv) > 4 else None
    for s in samples:
        # lr is the caller only while a leaf runs or before the frame is set up: drop it when it lies in the same function as the pc
        st = [sym(s[0])] + ([sym(s[1] - 4)] if len(s) > 1 else []) + [sym(x - 4) for x in s[2:]]
        if len(st) > 2 and (st[1] == st[0] or st[1] == st[2]): del st[1]
        selfm[st[0][0]] += 1; selff[st[0]] += 1
        for f in set(st): incl[f] += 1
        if want:
            i = next((i for i, f in enumerate(st) if want in f[1]), None)
            if i is not None: callers[' < '.join(short(f[1]) for f in st[i:i + 5])] += 1
    names = [f[1] for f in list(selff) + list(incl)]
    dem = dict(zip(names, subprocess.run(['llvm-cxxfilt'] + [], input='\n'.join(names), capture_output=True, text=True).stdout.split('\n')))
    print(N, 'samples'); print('-- self, by module'); [print('%5.1f%% %s' % (100 * c / N, k)) for k, c in selfm.most_common()]
    for title, c, n in (('self', selff, 45), ('with what it calls', incl, 90)):
        print('--', title); [print('%5.1f%% %-8s %s' % (100 * v / N, k[0], dem.get(k[1], k[1])[:150])) for k, v in c.most_common(n)]
    if want: print('-- callers of', want); [print('%5.1f%% %s' % (100 * v / N, k)) for k, v in callers.most_common(40)]


def short(n): return n if len(n) < 70 else n[:67] + '...'


main()
