"""Draws a stand-in for the Minecraft Launcher's window by the measured rules: side bar, rows, green button, version box. All pictures in it are our own shapes, nothing of Mojang's."""
import random
from PIL import Image, ImageDraw, ImageFont
P = 'G:/minecraftunreal/launcher'; BODY, LINE, CHOSEN, GREEN, HOVER = (49, 45, 44), (81, 77, 76), (38, 36, 35), (60, 133, 39), (70, 66, 66)
def draw(page='java', s=1.0, size=(1280, 720), order=('home', 'java', 'bedrock', 'other', 'other'), version='ours', note=True, chosen=None, button=True, dim=None, scroll=0, hover=False, row=None, winter=0):
    """page: java, home, bedrock, installs, signedout, login, blank. dim: None, 'notice', 'two', 'gray'.
    hover: mouse on Play. row: the row under the mouse. winter: seed for creatures on the side bar and snow over everything; 0 = none."""
    W, H = int(size[0] * s), int(size[1] * s); im = Image.new('RGB', (W, H), (30, 29, 28)); d = ImageDraw.Draw(im); q = lambda v: int(round(v * s)); font = lambda n: ImageFont.truetype('C:/Windows/Fonts/segoeuib.ttf', q(n)); rnd = random.Random(4)
    R = lambda x, y, w, h, c: d.rectangle((q(x), q(y), q(x + w) - 1, q(y + h) - 1), fill=c)
    def green(x, y, w, h, t, c=GREEN): R(x - 2, y - 2, w + 4, h + 4, (0, 0, 0)); R(x, y, w, h, c); R(x, y, w, 3, (108, 195, 73)); R(x, y, 4, h, (42, 100, 28)); R(x + w - 4, y, 4, h, (42, 100, 28)); R(x, y + h - 3, w, 3, (42, 100, 28)); d.text((q(x + w / 2), q(y + h / 2)), t, font=font(18), fill='white', anchor='mm')
    def art(y0, y1):
        for y in range(y0, y1): t = (y - y0) / (y1 - y0); R(180, y, size[0] - 180, 1, (int(60 + 150 * t), int(70 + 70 * t), int(130 - 10 * t)))
        for i in range(26): x = 180 + i * (size[0] - 180) / 26; h = rnd.randint(30, 190); c = rnd.choice([(52, 96, 74), (64, 112, 80), (44, 78, 88)]); R(x, y1 - h, (size[0] - 180) / 26 + 1, h, c); R(x, y1 - h, (size[0] - 180) / 26 + 1, 8, (120, 170, 96))
    if page == 'signedout': art(0, size[1]); R(size[0] / 2 - 220, 180, 440, 340, CHOSEN); d.text((q(size[0] / 2), q(250)), 'Welcome', font=font(26), fill='white', anchor='mm'); green(size[0] / 2 - 160, 360, 320, 48, 'MICROSOFT LOGIN'); R(size[0] / 2 - 160, 430, 320, 44, (85, 82, 80)); return im
    if page == 'blank': return im
    here = chosen or {'java': 'java', 'installs': 'java'}.get(page, page); R(0, 0, 180, size[1], BODY); y = 72
    for name in order:
        on = name == here and not (page == 'java' and name != 'java')
        if on: R(0, y, 180, 54, CHOSEN); R(0, y + 54, 178, 2, (107, 101, 98)); R(2, y + 18, 4, 20, (255, 255, 255))
        else: R(0, y, 180, 54, HOVER if name == row else BODY); R(0, y, 178, 2, LINE); R(0, y + 54, 178, 2, (0, 0, 0))
        k = Image.new('RGBA', (240, 240), (0, 0, 0, 0)); e = ImageDraw.Draw(k)
        if name == 'java': e.polygon([(120, 6), (232, 66), (120, 128), (8, 66)], fill=(150, 225, 108)); e.polygon([(8, 66), (120, 128), (120, 236), (8, 176)], fill=(126, 82, 58)); e.polygon([(232, 66), (120, 128), (120, 236), (232, 176)], fill=(48, 26, 14)); e.polygon([(8, 66), (120, 128), (120, 146), (8, 84)], fill=(92, 178, 62))
        elif name == 'bedrock': e.rectangle((0, 0, 240, 240), fill=(115, 74, 50)); e.rectangle((0, 0, 240, 80), fill=(108, 195, 73))
        elif name == 'home': e.line([(20, 120), (120, 20), (220, 120)], fill=(252, 245, 241, 255), width=18); e.rectangle((50, 120, 190, 220), outline=(252, 245, 241, 255), width=16)
        else: e.rectangle((20, 20, 220, 220), fill=(60, 110, 160))
        k = k.resize((q(24), q(26)), Image.LANCZOS); im.paste(k, (q(14), q(y + 15)), k); d.text((q(46), q(y + 28)), {'java': 'JAVA EDITION', 'bedrock': 'BEDROCK', 'home': 'HOME'}.get(name, 'OTHER GAME'), font=font(11), fill='white', anchor='lm'); y += 56
    R(178, 0, 2, size[1], (0, 0, 0)); R(0, 0, 178, 2, (61, 57, 56)); R(8, 8, 164, 53, (40, 38, 37)); R(180, 0, size[0] - 180, 78, CHOSEN); d.text((q(200), q(35)), page.upper() + ' PAGE', font=font(13), fill='white', anchor='lm')
    if page in ('java', 'bedrock'):
        art(78, 524 - scroll); b = 524 - scroll; R(180, b, size[0] - 180, 2, (107, 101, 98)); R(180, b + 2, size[0] - 180, 64, CHOSEN)
        R(184, b + 6, 280, 48, GREEN if version == 'ours' else (30, 28, 27)); d.rectangle((q(184) + 1, q(b + 6) + 1, q(464) - 2, q(b + 54) - 2), fill=BODY); mid = (180 + size[0]) / 2
        if version == 'ours': i = Image.open(P + '/bridge/icon.png').convert('RGBA').resize((q(32), q(32)), Image.LANCZOS); im.paste(i, (q(197), q(b + 14)), i); t = Image.new('RGBA', (q(17), q(17)), (0, 0, 0, 0)); ImageDraw.Draw(t).polygon([(0, q(17)), (q(8), 0), (q(17), q(17))], fill=(40, 40, 40), outline='white'); im.paste(t, (q(213), q(b + 11)), t)
        else: R(197, b + 14, 32, 32, (120, 90, 60))
        d.text((q(237), q(b + 30)), 'MCUnreal' if version == 'ours' else 'Latest release', font=font(12), fill='white', anchor='lm')
        if button: green(mid - 170 - 4, b - 6, 236, 50, 'PLAY', (82, 165, 53) if hover else GREEN)
        if note: R(892, b - 54, 267, 46, (0, 0, 0)); R(894, b - 52, 263, 42, (134, 213, 98)); d.text((q(1020), q(b - 32)), 'A note', font=font(12), fill='black', anchor='mm')
    elif page == 'install': art(78, 524); R(180, 526, size[0] - 180, 64, CHOSEN); mid = (180 + size[0]) / 2; R(mid - 122, 512, 240, 54, (0, 0, 0)); R(mid - 120, 514, 236, 50, (255, 163, 31)); d.text((q(mid), q(539)), 'INSTALL', font=font(18), fill=(130, 30, 10), anchor='mm'); R(894, 472, 263, 42, (255, 125, 26))
    else: art(78, 420); [R(220 + i * 300, 460, 260, 150, (70, 66, 64)) for i in range(3)]
    if winter:
        r2 = random.Random(winter); cx, cy = r2.choice([(60, 98), (110, 95), (24, 150), (100, 210), (20, 262)]); R(cx, cy, 30, 28, (120, 160, 230)); R(cx + 26, cy - 4, 38, 34, (92, 140, 134)); R(cx + 32, cy + 6, 8, 6, (20, 40, 44))
        for _ in range(260): x, y = r2.random() * size[0], r2.random() * size[1]; n = r2.choice([1.5, 2, 3, 5]); R(x, y, n, n, r2.choice([(190, 240, 250), (255, 190, 90), (240, 250, 255)]))
    if dim:
        im = Image.eval(im, lambda v: int(v * 0.4)); d = ImageDraw.Draw(im); x = (180 + size[0]) / 2 - 260; R(x, 240, 520, 240, BODY); d.text((q(x + 30), q(280)), 'This is a modified version', font=font(17), fill='white', anchor='lm')
        if dim != 'gray': green(x + 330, 410, 150, 42, 'PLAY')
        if dim == 'two': green(x + 150, 410, 150, 42, 'OTHER')
    return im
