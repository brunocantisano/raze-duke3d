# osm2map: mapa do Duke 3D a partir do OpenStreetMap

Gera um `.map` (formato Build v7) com as ruas e os prédios de um trecho real da cidade.
Os dados vêm do OpenStreetMap, pela distribuição do Overture Maps (© colaboradores do OpenStreetMap, licença ODbL).

```
pip install pyarrow shapely pillow
python3 baixar_overture.py -43.262 -22.928 -43.238 -22.908
python3 osm2map.py roads.json bld.json rua-teodoro-da-silva.map \
    --lon -43.2501 --lat -22.9188 --w 600 --h 450 \
    --street "Rua Teodoro da Silva" --near -43.250115 -22.919405 --preview preview.png
python3 checkmap.py rua-teodoro-da-silva.map
```

Como o mapa é montado:
- Setor 0 é a rua (asfalto, céu "LA"). Cada quarteirão é um setor de calçada 1024 z acima da rua.
- Cada prédio (prédios encostados são fundidos) é um setor dentro do quarteirão, com o piso na altura do telhado.
  A altura vem do OSM (`height` ou `num_floors`); sem dado, é estimada pela área.
- Escala: 200 unidades por metro na horizontal, 12288 z por andar (um pouco exagerado, no estilo do Duke).
- Sprites: partida na rua escolhida (`--street`, perto de `--near`), armas perto da partida,
  árvores e hidrantes na calçada da rua principal e inimigos espalhados.
- Texturas (tiles do DUKE3D.GRP Atomic, constantes no início do `osm2map.py`): asfalto 773, calçada 1205,
  meio-fio 1204, telhado 4269, fachadas 763 e 3394 (janelas), 750 (tijolo) e 4097 (shopping).
  Cada linha de janelas da fachada corresponde a um andar.

Para jogar no Raze: `raze.exe -file rua-teodoro-da-silva.map -map rua-teodoro-da-silva.map`
