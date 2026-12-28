"""Look things up in a readable 32-bit game program (never run, never changed).

  python -I pe_lookup.py PROGRAM.exe head               sections, link date, flags (.text entropy near 8: not readable)
  python -I pe_lookup.py PROGRAM.exe imports REGEX      import slots by name
  python -I pe_lookup.py PROGRAM.exe calls REGEX        where matching imports are used
  python -I pe_lookup.py PROGRAM.exe text REGEX         strings, their addresses and users
  python -I pe_lookup.py PROGRAM.exe xref HEX [HEX..]   code that names an address
  python -I pe_lookup.py PROGRAM.exe code HEX[,N[,BACK]] show code with names and strings

Needs objdump (C:/msys64/mingw32/bin). The disassembly is cached in %TEMP%/pe-lookup, never commit it.
Works only on programs whose code section is readable; for packed ones only `head` and `text` make sense.
"""
import bisect, collections, hashlib, math, os, pickle, re, struct, subprocess, sys, tempfile, time

OBJDUMP = 'C:/msys64/mingw32/bin/objdump.exe'
D = open(sys.argv[1], 'rb').read()
PE = struct.unpack_from('<I', D, 0x3C)[0]
BASE = struct.unpack_from('<I', D, PE + 52)[0]
_t = PE + 24 + struct.unpack_from('<H', D, PE + 20)[0]
SEC = [(D[_t + 40 * i:_t + 40 * i + 8].rstrip(b'\0').decode('latin1'),) + struct.unpack_from('<4I', D, _t + 40 * i + 8)
       for i in range(struct.unpack_from('<H', D, PE + 6)[0])]


def off(va):
    for _, _, r, n, o in SEC:
        if BASE + r <= va < BASE + r + n:
            return va - BASE - r + o


def u32(va):
    o = off(va)
    return struct.unpack_from('<I', D, o)[0] if o is not None and o + 4 <= len(D) else 0


def cstr(va):
    o = off(va)
    if o is None:
        return None
    s = D[o:D.find(b'\0', o, o + 90)]
    return s.decode('latin1') if len(s) >= 3 and all(32 <= c < 127 or c in (9, 10, 13) for c in s) else None


def imports():
    out, rva = {}, struct.unpack_from('<I', D, PE + 24 + 104)[0]
    r = BASE + rva
    while rva and u32(r + 12):
        dll = cstr(BASE + u32(r + 12)) or '?'
        t, a = BASE + (u32(r) or u32(r + 16)), BASE + u32(r + 16)
        while u32(t):
            x = u32(t)
            out[a] = dll.split('.')[0] + '!' + ('#%d' % (x & 0xFFFF) if x >> 31 else cstr(BASE + x + 2) or '?')
            t += 4; a += 4
        r += 20
    return out


def code():
    d = os.path.join(tempfile.gettempdir(), 'pe-lookup'); os.makedirs(d, exist_ok=True)
    f = os.path.join(d, hashlib.sha256(D).hexdigest()[:16] + '.pkl')
    if os.path.exists(f):
        return pickle.load(open(f, 'rb'))
    p = subprocess.Popen([OBJDUMP, '-d', '-M', 'intel', '-j', '.text', sys.argv[1]], stdout=subprocess.PIPE, text=True, errors='replace')
    ad, tx = [], []
    for l in p.stdout:
        q = l.strip().split('\t')
        if len(q) > 2 and re.match(r'[0-9a-f]+:$', q[0]):
            ad.append(int(q[0][:-1], 16)); tx.append(re.sub(r'\s+', ' ', q[2]))
    pickle.dump((ad, tx), open(f, 'wb'))
    return ad, tx


def main():
    what, args = sys.argv[2], sys.argv[3:]
    if what == 'head':
        dc = struct.unpack_from('<H', D, PE + 94)[0]
        print('sha256', hashlib.sha256(D).hexdigest()[:16], 'linked', time.strftime('%Y-%m-%d %H:%M', time.gmtime(struct.unpack_from('<I', D, PE + 8)[0])),
              'base %x' % BASE, 'LAA', struct.unpack_from('<H', D, PE + 22)[0] >> 5 & 1, 'ASLR', dc >> 6 & 1)
        for n, vs, r, rs, o in SEC:
            c = collections.Counter(D[o:o + min(rs, 400000)]); t = sum(c.values()) or 1
            print('  %-9s %08x size %x entropy %.2f' % (n, BASE + r, vs, -sum(x / t * math.log2(x / t) for x in c.values())))
        return
    imp = imports()
    if what == 'imports':
        for a, n in sorted(imp.items()):
            if re.search(args[0], n): print(hex(a), n)
        return
    ad, tx = code()

    def users(va):
        p = re.compile(r'0x%x(?![0-9a-f])' % va)
        return [(a, t) for a, t in zip(ad, tx) if p.search(t)]

    def note(t):
        o = ''
        for h in re.findall(r'0x([0-9a-f]{6,8})\b', t):
            v = int(h, 16)
            o += ' <%s>' % imp[v] if v in imp else ' "%s"' % cstr(v)[:60] if BASE + SEC[0][3] < v and cstr(v) else ''
        return o
    if what == 'calls':
        for s, n in sorted(imp.items()):
            if re.search(args[0], n):
                print(hex(s), n, ' '.join(hex(a) for a, _ in users(s)[:40]))
    elif what == 'text':
        for m in re.finditer(rb'[\x20-\x7e]{4,}', D):
            s = m.group().decode()
            if not re.search(args[0], s, re.I): continue
            for _, _, r, n, o in SEC:
                if o <= m.start() < o + n:
                    va = BASE + r + m.start() - o; print(hex(va), repr(s[:80]), ' '.join(hex(a) for a, _ in users(va)[:8]))
    elif what == 'xref':
        for v in args:
            print('==', v); [print('  %x: %s%s' % (a, t, note(t))) for a, t in users(int(v, 16))[:40]]
    elif what == 'code':
        for v in args:
            q = v.split(','); a = int(q[0], 16); i = bisect.bisect_left(ad, a)
            print('==', q[0])
            for j in range(max(0, i - (int(q[2]) if len(q) > 2 else 0)), min(len(ad), i + (int(q[1]) if len(q) > 1 else 60))):
                print('%x: %s%s' % (ad[j], tx[j], note(tx[j])))


main()
