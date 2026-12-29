#!/usr/bin/env python3
"""Writes Content/MCUnreal/Data/mccolormaps.bin: grass, foliage, dry_foliage colour maps, 256x256 RGB each (index y<<8|x), from the client jar."""
import io, os, zipfile
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); z = zipfile.ZipFile(os.environ.get('MC_JAR', 'G:/minecraftunreal/mc264-data/client-26.4.jar'))
out = b''.join(Image.open(io.BytesIO(z.read(f'assets/minecraft/textures/colormap/{n}.png'))).convert('RGB').tobytes() for n in ('grass', 'foliage', 'dry_foliage'))
assert len(out) == 3 * 65536 * 3; open(os.path.join(ROOT, 'Content/MCUnreal/Data/mccolormaps.bin'), 'wb').write(out); print('ok', len(out))
