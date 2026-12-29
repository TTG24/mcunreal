# Builds Content/MCUnreal/Data/unifont.bin from the game's unifont files (port of UnihexProvider.java).
# Inputs: mc264-data/fontassets/include/unifont.json + unifont_pua.json (providers), unifont.zip, unifont_jp.zip, unifont_pua.zip (hex files).
# Output entries, per code point: the "main" glyph = first provider that is not filtered out (unifont.zip, then unifont_pua.zip,
# FontSet.selectProviders FontSet.java:91-116) and the "jp" glyph from the provider whose filter is {"jp": true} (only drawn with
# the japaneseGlyphVariants option, FontOption.java:34-42) — both stored, MCGuiDraw.cpp picks at run time.
import json, struct, zipfile

SRC = r"G:/minecraftunreal/mc264-data/fontassets"
OUT = r"G:/minecraftunreal/mcunreal/Content/MCUnreal/Data/unifont.bin"


def decode_hex(line, b):
    # UnihexProvider.decodeHex (UnihexProvider.java:126-146): only 0-9 and A-F, anything else throws
    if 48 <= b <= 57:
        return b - 48
    if 65 <= b <= 70:
        return b - 55
    raise ValueError("Invalid entry at line %d: expected hex digit, got %r" % (line, chr(b)))


def parse_contents(line, buf):
    # UnihexProvider.java:107-115 switch on the digit count; returns (16 aligned 32-bit lines, bit width)
    n = len(buf)
    pos = 0
    lines = []
    if n == 32:
        for i in range(16):
            n1 = decode_hex(line, buf[pos]); pos += 1
            n0 = decode_hex(line, buf[pos]); pos += 1
            v = (n1 << 4) | n0
            if v > 127:
                v -= 256  # Java byte is signed (UnihexProvider.java:176)
            lines.append((v << 24) & 0xFFFFFFFF)  # ByteContents.line: contents[i] << 24 (:166)
        return lines, 8
    if n == 64:
        for i in range(16):
            n3 = decode_hex(line, buf[pos]); pos += 1
            n2 = decode_hex(line, buf[pos]); pos += 1
            n1 = decode_hex(line, buf[pos]); pos += 1
            n0 = decode_hex(line, buf[pos]); pos += 1
            v = (n3 << 12) | (n2 << 8) | (n1 << 4) | n0
            if v > 32767:
                v -= 65536  # Java short is signed (UnihexProvider.java:462)
            lines.append((v << 16) & 0xFFFFFFFF)  # ShortContents.line: contents[i] << 16 (:450)
        return lines, 16
    if n == 96:
        for i in range(16):
            v = 0
            for _ in range(6):
                v = (v << 4) | decode_hex(line, buf[pos]); pos += 1
            lines.append((v << 8) & 0xFFFFFFFF)  # IntContents.read24: content[i] = v << 8 (:366)
        return lines, 24
    if n == 128:
        for i in range(16):
            v = 0
            for _ in range(8):
                v = (v << 4) | decode_hex(line, buf[pos]); pos += 1
            lines.append(v & 0xFFFFFFFF)  # IntContents.read32: content[i] = v (:388)
        return lines, 32
    raise ValueError("Invalid entry at line %d: expected hex number describing (8,16,24,32) x 16 bitmap, followed by a new line" % line)


def read_from_stream(data):
    # UnihexProvider.readFromStream (UnihexProvider.java:82-120): "HHHH:DATA\n" per line, 4-6 code point digits, 32/64/96/128 data digits
    line = 0
    out = {}
    pos = 0
    n = len(data)
    while True:
        buf = bytearray()
        found_colon = False
        while pos < n:  # copyUntil(input, buffer, 58) (:148-161)
            b = data[pos]; pos += 1
            if b == 58:
                found_colon = True
                break
            buf.append(b)
        digits = len(buf)
        if digits == 0 and not found_colon:
            return out  # end of stream (:89-91)
        if not found_colon or digits not in (4, 5, 6):
            raise ValueError("Invalid entry at line %d: expected 4, 5 or 6 hex digits followed by a colon" % line)
        cp = 0
        for i in range(digits):
            cp = (cp << 4) | decode_hex(line, buf[i])  # (:97-101)
        buf2 = bytearray()
        while pos < n:  # copyUntil(input, buffer, 10) (:104)
            b = data[pos]; pos += 1
            if b == 10:
                break
            buf2.append(b)
        lines, bw = parse_contents(line, buf2)
        out[cp] = (lines, bw)  # bits::put (:116, :223)
        line += 1


def calculate_width(lines, bit_width):
    # LineData.calculateWidth (UnihexProvider.java:411-425) -> Dimensions.pack (:272-274)
    mask = 0
    for l in lines:
        mask |= l
    if mask == 0:
        left, right = 0, bit_width
    else:
        left = 32 - mask.bit_length()  # Integer.numberOfLeadingZeros
        ntz = (mask & -mask).bit_length() - 1  # Integer.numberOfTrailingZeros
        right = 32 - ntz - 1
    return ((left & 0xFF) << 8) | (right & 0xFF)


def dim(packed):
    # Dimensions.left/right unpack with a signed byte cast (UnihexProvider.java:276-282)
    l = (packed >> 8) & 0xFF
    r = packed & 0xFF
    if l > 127:
        l -= 256
    if r > 127:
        r -= 256
    return l, r


def load_provider(zip_name, size_overrides):
    # UnihexProvider.Definition.loadData (UnihexProvider.java:221-258): every *.hex entry into bits, then the size
    # overrides replace the measured dimensions, then the rest are measured from the bits
    bits = {}
    with zipfile.ZipFile(SRC + "/" + zip_name) as z:
        for name in z.namelist():  # ZipInputStream order (UnihexProvider.java:225-233)
            if name.endswith(".hex"):  # (:229)
                bits.update(read_from_stream(z.read(name)))
    glyphs = {}
    for frm, to, l, r in size_overrides:
        for c in range(frm, to + 1):
            if c in bits:
                lines, bw = bits.pop(c)  # bits.remove(c) (:243)
                glyphs[c] = (lines, bw, l, r)  # the override dimensions win (:245)
    for cp, (lines, bw) in bits.items():
        l, r = dim(calculate_width(lines, bw))
        glyphs[cp] = (lines, bw, l, r)  # (:250-255)
    return glyphs


def codepoint(v):
    # ExtraCodecs.CODEPOINT fields ("from"/"to") are single-character strings in the json (unifont.json:15-16)
    if isinstance(v, str):
        return ord(v)
    return int(v)


def providers_of(json_name):
    with open(SRC + "/include/" + json_name, "r", encoding="utf-8") as f:
        data = json.load(f)
    result = []
    for p in data["providers"]:
        if p.get("type") != "unihex":
            continue
        hex_file = p["hex_file"]
        zip_name = hex_file.rsplit("/", 1)[-1]  # "minecraft:font/unifont_jp.zip" -> unifont_jp.zip
        overrides = []
        for o in p.get("size_overrides", []):
            overrides.append((codepoint(o["from"]), codepoint(o["to"]), o["left"], o["right"]))
        result.append((zip_name, overrides, p.get("filter", {})))
    return result


def main():
    # unifont.json first (providers [jp, unifont] in file order), then unifont_pua.json; the first provider that is not
    # filtered out wins for the main glyph, the {"jp": true} provider is stored alongside (both are kept, run time picks)
    main_glyphs = {}
    jp_glyphs = {}
    for zip_name, overrides, filt in providers_of("unifont.json") + providers_of("unifont_pua.json"):
        glyphs = load_provider(zip_name, overrides)
        if filt.get("jp", False):
            for cp, g in glyphs.items():
                jp_glyphs.setdefault(cp, g)  # first jp-filtered provider wins, like selectProviders
        else:
            for cp, g in glyphs.items():
                main_glyphs.setdefault(cp, g)  # first unfiltered provider wins
    entries = bytearray(b"UNIF")
    all_cps = sorted(set(main_glyphs) | set(jp_glyphs))
    entries += struct.pack("<I", len(all_cps))
    for cp in all_cps:
        m = main_glyphs.get(cp)
        j = jp_glyphs.get(cp)
        flags = (1 if m else 0) | (2 if j else 0)
        entries += struct.pack("<IB", cp, flags)
        for g in (m, j):
            if g:
                lines, bw, l, r = g
                entries += struct.pack("<BBB", l & 0xFF, r & 0xFF, bw)
                entries += struct.pack("<16I", *lines)
    with open(OUT, "wb") as f:
        f.write(entries)
    print("wrote %d glyphs to %s" % (len(all_cps), OUT))


main()