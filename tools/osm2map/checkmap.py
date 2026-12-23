import struct, sys
d = open(sys.argv[1], "rb").read(); o = 0
def rd(fmt):
    global o; v = struct.unpack_from(fmt, d, o); o += struct.calcsize(fmt); return v
ver, px, py, pz, ang, cs = rd("<iiiihh"); assert ver == 7
ns, = rd("<H"); S = [rd("<hhiihhhhbBBBhhbBBBBBhhh") for _ in range(ns)]
nw, = rd("<H"); W = [rd("<iihhhhhhbBBBBBhhh") for _ in range(nw)]
nsp, = rd("<H"); SP = [rd("<iiihhbBBBBBbbhhhhhhhhhh") for _ in range(nsp)]
assert o == len(d), (o, len(d))
assert struct.calcsize("<hhiihhhhbBBBhhbBBBBBhhh") == 40 and struct.calcsize("<iihhhhhhbBBBBBhhh") == 32 and struct.calcsize("<iiihhbBBBBBbbhhhhhhhhhh") == 44
err = 0
owner = {}
for si, s in enumerate(S):
    a, n = s[0], s[1]
    assert s[2] < s[3]
    seen = set(); loops = []
    for i in range(a, a+n):
        owner[i] = si
        if i in seen: continue
        loop = []; j = i
        while j not in seen:
            seen.add(j); loop.append(j); j = W[j][2]
            assert a <= j < a+n, ("point2 fora", si)
        assert j == i, ("loop nao fecha", si)
        loops.append(loop)
    assert len(seen) == n
    for k, lp in enumerate(loops):
        ar = sum(W[x][0]*W[W[x][2]][1] - W[W[x][2]][0]*W[x][1] for x in lp)
        if (ar > 0) != (k == 0): err += 1; print("orientacao errada", si, k)
for i, w in enumerate(W):
    if w[3] >= 0:
        v = W[w[3]]
        if v[3] != i or owner[w[3]] != w[4] or (v[0], v[1]) != (W[w[2]][0], W[w[2]][1]) or (W[v[2]][0], W[v[2]][1]) != (w[0], w[1]):
            err += 1
def inside(x, y, si):
    a, n = S[si][0], S[si][1]; c = 0
    for i in range(a, a+n):
        x1, y1 = W[i][0], W[i][1]; x2, y2 = W[W[i][2]][0], W[W[i][2]][1]
        if (y1 > y) != (y2 > y) and x < x1 + (y - y1) * (x2 - x1) / (y2 - y1): c ^= 1
    return c
assert inside(px, py, cs), "partida fora do setor"
bad = sum(1 for sp in SP if not inside(sp[0], sp[1], sp[13]) or [i for i in range(ns) if i != sp[13] and inside(sp[0], sp[1], i)])
print(f"ok: v{ver} setores={ns} paredes={nw} sprites={nsp} erros={err} sprites_fora={bad} xy_max={max(max(abs(w[0]),abs(w[1])) for w in W)}")
