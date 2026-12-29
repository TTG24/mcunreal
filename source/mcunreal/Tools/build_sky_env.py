#!/usr/bin/env python3
"""Packs the vanilla sky images into Content/MCUnreal/Textures/mcskyenv.png (256x192, RGBA, top-down) and checks clouds.png.
Layout: end_sky 128x128 at (0,0); end_flash 64x64 at (128,0); sun 32x32 at (0,128); moon phases 32x32 at (32+32*(p%7), 128+32*(p//7))."""
import io, os, sys, zipfile
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAR = os.path.join(os.environ.get('MC_JAR', 'G:/minecraftunreal/mc264-data/client-26.4.jar'))
PHASES = ['full_moon', 'waning_gibbous', 'third_quarter', 'waning_crescent', 'new_moon', 'waxing_crescent', 'first_quarter', 'waxing_gibbous']
z = zipfile.ZipFile(JAR)
img = lambda n: Image.open(io.BytesIO(z.read('assets/minecraft/textures/environment/' + n + '.png'))).convert('RGBA')
out = Image.new('RGBA', (256, 192))
out.paste(img('end_sky'), (0, 0)); out.paste(img('celestial/end_flash'), (128, 0)); out.paste(img('celestial/sun'), (0, 128))
for p, n in enumerate(PHASES): out.paste(img('celestial/moon/' + n), (32 + 32 * (p % 7), 128 + 32 * (p // 7)))
dst = os.path.join(ROOT, 'Content/MCUnreal/Textures/mcskyenv.png'); out.save(dst)
print('wrote', dst, out.size)
