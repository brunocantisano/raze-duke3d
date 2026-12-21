#!/usr/bin/env python3
"""Gera um mapa .map (Build v7, Duke Nukem 3D / Raze) a partir de ruas e prédios
do OpenStreetMap (via Overture Maps). Uso:
  python3 osm2map.py roads.json bld.json saida.map --lon -43.2501 --lat -22.9188 --w 600 --h 450 \
      --street "Rua Teodoro da Silva" --near -43.250115 -22.919405 --preview preview.png
"""
import json, math, struct, argparse, random
import shapely
from shapely.geometry import Polygon, MultiPolygon, LineString, box, Point
from shapely.ops import unary_union
from shapely.strtree import STRtree

# ---------- configuracao ----------
S = 200            # unidades Build por metro (horizontal)
STOREY = 12288     # unidades z por andar (z do Build e 16x mais fino)
CURB = 1024        # altura da calcada em z
MARGIN = 8.0       # faixa de rua em volta do mapa (m)
SIDEWALK = 2.5     # largura minima de calcada (m)
ROAD_W = {"motorway": 22, "trunk": 20, "primary": 16, "secondary": 13, "tertiary": 11,
          "residential": 9, "unclassified": 8, "living_street": 7, "pedestrian": 7}
# texturas (numeros de tile do DUKE3D.GRP Atomic) - troque a vontade no Mapster32
TEX_STREET = 773      # asfalto escuro
TEX_SIDEWALK = 1205   # calcada de placas quadradas
TEX_CURB = 1204       # meio-fio de concreto
TEX_ROOF = 4269       # laje de concreto
# fachadas: (tile, altura do tile em pixels); cada linha de janelas = 1 andar
FACADE_TALL = [(763, 128), (3394, 128)]          # predios residenciais com janelas
FACADE_LOW = [(763, 128), (3394, 128), (750, 64)]  # casas e sobrados (inclui tijolo)
FACADE_MALL = (4097, 64)                          # shopping e galpoes grandes (> 2500 m2)
SKY = 89           # "LA" (ceu de cidade)
APLAYER, LIZTROOP, PIGCOP = 1405, 1680, 2000
SHOTGUN, CHAINGUN, SHOTGUNAMMO, AMMO, FIRSTAID, TREE1, TREE2, HYDRENT = 28, 22, 49, 40, 53, 908, 910, 981

def ccw_area(c):
    return sum(c[i][0]*c[(i+1) % len(c)][1] - c[(i+1) % len(c)][0]*c[i][1] for i in range(len(c))) / 2

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("roads"); ap.add_argument("bld"); ap.add_argument("out")
    ap.add_argument("--lon", type=float, required=True); ap.add_argument("--lat", type=float, required=True)
    ap.add_argument("--w", type=float, default=600); ap.add_argument("--h", type=float, default=450)
    ap.add_argument("--street", default="Rua Teodoro da Silva")
    ap.add_argument("--near", type=float, nargs=2, help="lon lat do ponto de partida (perto de)")
    ap.add_argument("--preview")
    a = ap.parse_args()
    kx = 111320 * math.cos(math.radians(a.lat)); ky = 110574
    proj = lambda g: shapely.transform(g, lambda c: [[(x - a.lon) * kx, (y - a.lat) * ky] for x, y in c])
    rect = box(-a.w/2, -a.h/2, a.w/2, a.h/2)

    roads = []; teo = []
    for r in json.load(open(a.roads)):
        g = proj(shapely.from_wkt(r["geometry"]))
        name = (r.get("names") or {}).get("primary") or ""
        if name == a.street: teo.append(g)
        w = ROAD_W.get(r["class"])
        if w and g.intersects(rect.buffer(60)):
            roads.append(g.buffer(w/2))
    road_area = unary_union(roads)
    inner = rect.buffer(-MARGIN, join_style="mitre")
    blk = inner.difference(road_area)
    comps = list(blk.geoms) if hasattr(blk, "geoms") else [blk]
    blocks = []
    for p in comps:
        p = p.buffer(-0.75, join_style="mitre").simplify(0.5)
        for q in (p.geoms if hasattr(p, "geoms") else [p]):
            if q.area >= 40: blocks.append(Polygon(q.exterior))
    blocks.sort(key=lambda p: -p.area)
    kept = []
    for b in blocks:
        if not any(k.intersects(b) for k in kept): kept.append(b)
    blocks = kept

    # predios
    raw = []
    for x in json.load(open(a.bld)):
        g = proj(shapely.from_wkt(x["geometry"]))
        if not g.is_valid: g = g.buffer(0)
        if not g.intersects(inner): continue
        h = x.get("height")
        if not h and x.get("num_floors"): h = x["num_floors"] * 3.0
        raw.append((g, h))
    rtree = STRtree([g for g, _ in raw])
    merged = unary_union([g.buffer(0.6, join_style="mitre") for g, _ in raw]).buffer(-0.9, join_style="mitre")
    rnd = random.Random(42)
    blds = {i: [] for i in range(len(blocks))}
    for i, b in enumerate(blocks):
        core = b.buffer(-SIDEWALK, join_style="mitre")
        part = merged.intersection(core)
        for q in (part.geoms if hasattr(part, "geoms") else [part]):
            if q.geom_type != "Polygon": continue
            q = Polygon(q.exterior).simplify(0.5)
            if not q.is_valid or q.area < 20 or not core.contains(q): continue
            hs = [raw[j][1] for j in rtree.query(q) if raw[j][1] and raw[j][0].representative_point().within(q.buffer(0.5))]
            if hs: h = max(hs)
            else:
                ar = q.area
                fl = 2 if ar < 120 else 3 if ar < 400 else 5
                h = (fl + rnd.choice([0, 0, 1, 2])) * 3.0
            blds[i].append((q, h))

    # ---------- conversao para Build ----------
    def to_loop(poly, outer):
        c = [(int(round(x * S)), int(round(-y * S))) for x, y in list(poly.exterior.coords)[:-1]]
        d = []
        for p in c:
            if not d or (abs(p[0]-d[-1][0]) + abs(p[1]-d[-1][1])) > 4: d.append(p)
        while len(d) > 3 and abs(d[0][0]-d[-1][0]) + abs(d[0][1]-d[-1][1]) <= 4: d.pop()
        if len(d) < 3: return None
        if (ccw_area(d) > 0) != outer: d.reverse()
        return d

    # valida loops pos-arredondamento e monta a hierarquia
    B = []
    for i, b in enumerate(blocks):
        lb = to_loop(b, True)
        if not lb or not Polygon(lb).is_valid: continue
        pb = Polygon(lb)
        bl = []
        for q, h in blds[i]:
            lq = to_loop(q, True)
            if not lq: continue
            pq = Polygon(lq)
            if pq.is_valid and pb.buffer(-100).contains(pq) and not any(pq.distance(Polygon(o)) < 60 for o, _ in bl):
                bl.append((lq, h))
        B.append((lb, bl))

    sectors = []; walls = []
    maxh = max([h for _, bl in B for _, h in bl] + [10])
    ceil = -int(math.ceil(maxh / 3.0) * STOREY + 4 * STOREY)
    edge_owner = {}

    def wall_rep(L, tex):
        # tile de altura th pixels cobre exatamente um andar
        pic, th = tex
        texel_z = STOREY / th
        return pic, max(1, min(255, int(round(L / (texel_z / 16) / 8)))), max(1, min(255, int(round(1024 * th / STOREY))))

    def add_sector(loops, floorz, fpic, fshade, floorstat=8):
        """loops: lista de (pontos, (tile, altura_px) ou None p/ meio-fio, shade)"""
        si = len(sectors)
        start = len(walls)
        for li, (loop, tex, wshade) in enumerate(loops):
            base = len(walls)
            n = len(loop)
            for k in range(n):
                x1, y1 = loop[k]; x2, y2 = loop[(k+1) % n]
                L = math.hypot(x2-x1, y2-y1)
                if tex: pic, xr, yr = wall_rep(L, tex)
                else: pic, xr, yr = TEX_CURB, max(1, min(255, int(L/128))), 8
                walls.append(dict(x=x1, y=y1, point2=base + (k+1) % n, nextwall=-1, nextsector=-1,
                                  cstat=0, picnum=pic, shade=wshade, xrepeat=xr, yrepeat=yr))
                edge_owner[(x1, y1, x2, y2)] = (len(walls)-1, si)
        sectors.append(dict(wallptr=start, wallnum=len(walls)-start, ceilingz=ceil, floorz=floorz,
                            ceilingstat=1, floorstat=floorstat, ceilingpicnum=SKY, floorpicnum=fpic,
                            floorshade=fshade, ceilingshade=0))
        return si

    W2, H2 = int(a.w/2*S), int(a.h/2*S)
    outer = [(-W2, -H2), (W2, -H2), (W2, H2), (-W2, H2)]  # y para baixo: area positiva = horario na tela
    assert ccw_area(outer) > 0
    rev = lambda l: [l[0]] + l[:0:-1]
    def facade(lq, h):
        ar = Polygon(lq).area / (S * S)
        if ar > 2500: return FACADE_MALL
        return rnd.choice(FACADE_TALL if h >= 12 else FACADE_LOW)
    add_sector([(outer, None, 8)] + [(rev(lb), None, 8) for lb, _ in B], 0, TEX_STREET, 8)
    for lb, bl in B:
        looks = [(facade(lq, h), rnd.randint(0, 10)) for lq, h in bl]
        add_sector([(lb, None, 0)] + [(rev(lq), t, sh) for (lq, _), (t, sh) in zip(bl, looks)], -CURB, TEX_SIDEWALK, 0)
        for (lq, h), (t, sh) in zip(bl, looks):
            add_sector([(lq, t, sh)], -CURB - max(1, int(round(h / 3.0))) * STOREY, TEX_ROOF, 6)  # andares inteiros: janelas alinhadas
    # liga paredes vermelhas
    for (x1, y1, x2, y2), (wi, si) in edge_owner.items():
        o = edge_owner.get((x2, y2, x1, y1))
        if o: walls[wi]["nextwall"], walls[wi]["nextsector"] = o
    unlinked = sum(1 for s in range(1, len(sectors)) for w in walls[sectors[s]["wallptr"]:sectors[s]["wallptr"]+sectors[s]["wallnum"]] if w["nextsector"] < 0)
    assert unlinked == 0, unlinked

    # ---------- sprites ----------
    sec_polys = [Polygon(outer, [lb for lb, _ in B])] + []
    for lb, bl in B:
        sec_polys.append(Polygon(lb, [lq for lq, _ in bl]))
        for lq, _ in bl: sec_polys.append(Polygon(lq))
    stree = STRtree(sec_polys)
    def sect_of(x, y):
        p = Point(x, y)
        for j in stree.query(p):
            if sec_polys[j].contains(p): return int(j)
        return -1
    sprites = []
    def spr(x, y, pic, rep, ang=0, cstat=0, clip=32, lotag=0):
        s = sect_of(x, y)
        if s < 0: return False
        if any(math.hypot(x-o["x"], y-o["y"]) < 300 for o in sprites): return False
        sprites.append(dict(x=int(x), y=int(y), z=sectors[s]["floorz"], cstat=cstat, picnum=pic, xrepeat=rep, yrepeat=rep,
                            clipdist=clip, sectnum=s, ang=ang, lotag=lotag))
        return True

    teo_line = unary_union(teo).intersection(inner)
    near = Point(*(( (a.near[0]-a.lon)*kx, (a.near[1]-a.lat)*ky) if a.near else (0, 0)))
    from shapely.ops import nearest_points
    sp = nearest_points(teo_line, near)[0]
    px, py = sp.x * S, -sp.y * S
    # aponta para o shopping
    ang = int(round(math.atan2(-near.y*S - py, near.x*S - px) / (2*math.pi) * 2048)) & 2047
    assert sect_of(px, py) == 0, "partida fora da rua"
    spr(px, py, APLAYER, 42, ang, cstat=1, clip=0)
    # armas perto da partida
    for k, pic in enumerate([SHOTGUN, CHAINGUN, SHOTGUNAMMO, AMMO, FIRSTAID]):
        for tries in range(30):
            ox, oy = px + rnd.uniform(-2500, 2500), py + rnd.uniform(-2500, 2500)
            if math.hypot(ox-px, oy-py) > 700 and sect_of(ox, oy) == 0 and spr(ox, oy, pic, 32): break
    # arvores e hidrantes nas calcadas da rua principal
    tl = list(teo_line.geoms) if hasattr(teo_line, "geoms") else [teo_line]
    for L in tl:
        for side in (-1, 1):
            off = L.offset_curve(side * (ROAD_W["primary"]/2 + 1.5))
            if off.is_empty: continue
            for gg in (off.geoms if hasattr(off, "geoms") else [off]):
                dd = 4.0
                while dd < gg.length:
                    p = gg.interpolate(dd)
                    s = sect_of(p.x*S, -p.y*S)
                    if s > 0 and sectors[s]["floorz"] == -CURB:
                        spr(p.x*S, -p.y*S, rnd.choice([TREE1, TREE2]) if rnd.random() < 0.85 else HYDRENT, 32, cstat=1, clip=32)
                    dd += 18.0
    # inimigos espalhados pelas ruas
    n_en = 0
    for tries in range(4000):
        if n_en >= 14: break
        ox, oy = rnd.uniform(-W2, W2), rnd.uniform(-H2, H2)
        if math.hypot(ox-px, oy-py) < 8000 or sect_of(ox, oy) != 0: continue
        if spr(ox, oy, rnd.choice([LIZTROOP, LIZTROOP, PIGCOP]), 40, rnd.randint(0, 2047), cstat=257, clip=32):
            n_en += 1

    # ---------- grava v7 ----------
    with open(a.out, "wb") as f:
        f.write(struct.pack("<iiiihh", 7, int(px), int(py), sectors[0]["floorz"], ang, 0))
        f.write(struct.pack("<H", len(sectors)))
        for s in sectors:
            f.write(struct.pack("<hhiihhhhbBBBhhbBBBBBhhh", s["wallptr"], s["wallnum"], s["ceilingz"], s["floorz"],
                                s["ceilingstat"], s["floorstat"], s["ceilingpicnum"], 0, s["ceilingshade"], 0, 0, 0,
                                s["floorpicnum"], 0, s["floorshade"], 0, 0, 0, 0, 0, 0, 0, -1))
        f.write(struct.pack("<H", len(walls)))
        for w in walls:
            f.write(struct.pack("<iihhhhhhbBBBBBhhh", w["x"], w["y"], w["point2"], w["nextwall"], w["nextsector"],
                                w["cstat"], w["picnum"], 0, w["shade"], 0, w["xrepeat"], w["yrepeat"], 0, 0, 0, 0, -1))
        f.write(struct.pack("<H", len(sprites)))
        for s in sprites:
            f.write(struct.pack("<iiihhbBBBBBbbhhhhhhhhhh", s["x"], s["y"], s["z"], s["cstat"], s["picnum"], 0, 0,
                                s["clipdist"], 0, s["xrepeat"], s["yrepeat"], 0, 0, s["sectnum"], 0, s["ang"], -1,
                                0, 0, 0, s["lotag"], 0, -1))
    nb = sum(len(bl) for _, bl in B)
    print(f"setores={len(sectors)} paredes={len(walls)} sprites={len(sprites)} quarteiroes={len(B)} predios={nb} ceu_z={ceil}")

    if a.preview:
        from PIL import Image, ImageDraw
        sc = 1600 / (2*W2); img = Image.new("RGB", (1600, int(2*H2*sc)), (60, 60, 64)); dr = ImageDraw.Draw(img)
        T = lambda l: [((x+W2)*sc, (y+H2)*sc) for x, y in l]
        for lb, bl in B:
            dr.polygon(T(lb), fill=(150, 150, 140))
            for lq, h in bl:
                v = max(60, 230 - int(h*4)); dr.polygon(T(lq), fill=(v, v-20, v-40), outline=(40, 30, 20))
        for s in sprites:
            c = {APLAYER: (0, 255, 0), LIZTROOP: (255, 0, 0), PIGCOP: (255, 0, 0)}.get(s["picnum"], (40, 160, 40) if s["picnum"] in (TREE1, TREE2) else (255, 220, 0))
            x, y = (s["x"]+W2)*sc, (s["y"]+H2)*sc; r = 6 if s["picnum"] == APLAYER else 3
            dr.ellipse([x-r, y-r, x+r, y+r], fill=c)
        img.save(a.preview)

if __name__ == "__main__":
    main()
