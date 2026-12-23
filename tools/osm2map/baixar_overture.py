#!/usr/bin/env python3
"""Baixa ruas e predios (dados do OpenStreetMap, distribuidos pelo Overture Maps no S3)
dentro de um retangulo. Uso:
  python3 baixar_overture.py LON_MIN LAT_MIN LON_MAX LAT_MAX [--release 2026-12-16.0]
Gera roads.json e bld.json na pasta atual. Requer: pip install pyarrow shapely
"""
import argparse, json
import pyarrow.dataset as ds, pyarrow.fs as pfs, pyarrow.compute as pc, shapely

ap = argparse.ArgumentParser()
for k in ("xmin", "ymin", "xmax", "ymax"): ap.add_argument(k, type=float)
ap.add_argument("--release", default="2026-12-16.0")
a = ap.parse_args()
fs = pfs.S3FileSystem(anonymous=True, region="us-west-2")
R = f"overturemaps-us-west-2/release/{a.release}"

def get(path, cols, out):
    d = ds.dataset(f"{R}/{path}", filesystem=fs, format="parquet")
    f = ((pc.field("bbox", "xmin") > a.xmin) & (pc.field("bbox", "xmax") < a.xmax) &
         (pc.field("bbox", "ymin") > a.ymin) & (pc.field("bbox", "ymax") < a.ymax))
    rows = d.to_table(filter=f, columns=cols).to_pylist()
    for r in rows: r["geometry"] = shapely.from_wkb(r["geometry"]).wkt
    json.dump(rows, open(out, "w"), default=str)
    print(out, len(rows))

get("theme=transportation/type=segment", ["id", "names", "class", "subtype", "geometry"], "roads.json")
get("theme=buildings/type=building", ["id", "names", "height", "num_floors", "class", "geometry"], "bld.json")
