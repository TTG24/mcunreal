import zipfile, os, sys

JAR = r"G:\minecraftunreal\mc264-data\client-26.4.jar"
OUT = r"G:\minecraftunreal\mc264-data\client-assets"
PREFIX = "assets/minecraft/"
WANT = ("blockstates/", "models/", "textures/", "atlases/", "items/")

z = zipfile.ZipFile(JAR)
n = 0
for info in z.infolist():
    f = info.filename
    if info.is_dir():
        continue
    if not f.startswith(PREFIX):
        continue
    rel = f[len(PREFIX):]
    if not rel.startswith(WANT):
        continue
    dest = os.path.join(OUT, rel.replace("/", os.sep))
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    with z.open(info) as src, open(dest, "wb") as dst:
        dst.write(src.read())
    n += 1
print("extracted", n, "files to", OUT)