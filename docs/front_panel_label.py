"""Štítek s tlačítky pro tisk 1:1 (300 dpi).

Kreslí se v SS-násobném rozlišení a zmenšuje se LANCZOS -> vyhlazené hrany.
Všechny rozměry jsou v mm.

Použití:  py tlacitka.py VÝSTUP.png [--dpi 600] [--bw]
          --bw = čistě černobílý 1-bit PNG bez šedých pixelů (pro tisk)
"""
import argparse
import math

import PIL.Image
import PIL.ImageChops
import PIL.ImageDraw
import PIL.ImageFont

DPI = 300
SS = 8  # supersampling

# --- rozvržení v mm ---
W_MM, H_MM = 107.0, 82.0        # obdélník (10,5 cm + 1 mm vlevo a vpravo) x 8,2 cm
FRAME = 0.5                     # rámeček, vnější hrana = okraj obrázku
DOT_D = 12.0                    # průměr puntíku
DOT_Y = 18.0                    # střed puntíků od horního okraje
SPACING = 25.0                  # rozestup středů puntíků
# (text, text pro svislé vycentrování bez diakritiky, velikost písma (em) v mm)
LABELS = [
    ("VÝBĚR", "VYBER", 4.0),
    ("+", "+", 7.0),
    ("\u2212", "\u2212", 7.0),  # typografické mínus
]
FONT_FILE = "C:/Windows/Fonts/arialbd.ttf"
PAD_X = 3.0                     # vodorovné místo mezi textem a rámečkem
BOX_H = 6.0                     # výška rámečku popisku
BOX_R = 1.5                     # poloměr rohů (osa čáry)
BOX_STROKE = 0.3                # tloušťka čáry rámečku popisku
BOX_CY = (FRAME + (DOT_Y - DOT_D / 2)) / 2  # mezi rámečkem a horní hranou puntíků
FONT_REG = "C:/Windows/Fonts/arial.ttf"

# --- nákres výšky slunce ---
EYE = (14.0, 30.5)              # střed oka = výška horizontu
HOR_END = 101.0                 # konec čáry horizontu
DRAW_ANGLE = 9.0                # nakreslený úhel (zveličený, skutečně 2,5°)
SUN_DIST = 69.0                 # vzdálenost oko -> střed slunce
ARC_R = 33.0                    # poloměr oblouku úhlu
EM_SMALL = 3.5                  # pozorovatel, horizont, (výchozí)
EM_ANGLE = 4.4                  # −2,5°
EM_PM = 4.4                     # +/− u šipky
ARROW_HALF = 4.6                # polovina délky svislé šipky +/−

# --- texty dole ---
INFO_Y = 52.0                   # účaří prvního info řádku
INFO_STEP = 4.7                 # řádkování info řádků
INFO_EM = 3.5                   # velikost písma info řádků
# info řádky: (levá část, pravá část) – zarovnané pod sebou podle "="; v pravé části
# položka ("box", "SLOVO") = slovo v malém rámečku jako na tlačítku
INFO_LINES = [
    ("SLUNCE", ["úhel slunce nad horizontem pro sepnutí"]),
    ("ZPOŽDĚNÍ", ["zpoždění sepnutí od ideálního momentu"]),
    ("RESET", ["drž tlačítko", ("box", "VÝBĚR"), "3 sec"]),
]
# kontakt – jen ve spodním středu mezi zakázanými rohy
CONTACT_LINES = ["Štěpán Škrob, tel.: 725 717 821", "email: solamyl@seznam.cz"]
CONTACT_Y = 71.0                # účaří prvního řádku kontaktu
CONTACT_STEP = 4.7
CONTACT_EM = 3.5
# zakázané obdélníky ve spodních rozích (nic tam nesmí být kromě rámečku)
FORBID_W, FORBID_H = 20.0, 18.0   # od boční / spodní hrany
FORBID_R = 10.0                 # poloměr zakulaceného vnitřního rohu
FORBID_LINE = 0.3               # tloušťka obrysu (osa čáry leží na hranici oblasti)
FORBID_CLEAR = 1.0              # kontrolovaná rezerva kolem oblasti


def mm2px(mm):
    return mm / 25.4 * DPI


def s(mm):
    """mm -> pixely v supersamplovaném plátně"""
    return mm2px(mm) * SS


def ink_bbox(text, font):
    """Hranice skutečně vykreslených pixelů textu vůči počátku (anchor 'ls')."""
    l, t, r, b = font.getbbox(text, anchor="ls")
    m = 4
    tmp = PIL.Image.new("L", (r - l + 2 * m, b - t + 2 * m), 0)
    PIL.ImageDraw.Draw(tmp).text((m - l, m - t), text, font=font, fill=255, anchor="ls")
    il, it, ir, ib = tmp.getbbox()
    return il - (m - l), it - (m - t), ir - (m - l), ib - (m - t)


def font(em, bold=False):
    return PIL.ImageFont.truetype(FONT_FILE if bold else FONT_REG, round(s(em)))


def text(draw, xy, txt, em, anchor, bold=False):
    draw.text((s(xy[0]), s(xy[1])), txt, font=font(em, bold), fill=0, anchor=anchor)


def line(draw, p, q, w):
    draw.line((s(p[0]), s(p[1]), s(q[0]), s(q[1])), fill=0, width=round(s(w)))
    for c in (p, q):  # kulaté konce
        draw.ellipse((s(c[0] - w / 2), s(c[1] - w / 2), s(c[0] + w / 2), s(c[1] + w / 2)), fill=0)


def dashed(draw, p, q, w, dash=1.4, gap=0.9):
    dx, dy = q[0] - p[0], q[1] - p[1]
    n = math.hypot(dx, dy)
    ux, uy = dx / n, dy / n
    t = 0.0
    while t < n:
        e = min(t + dash, n)
        line(draw, (p[0] + ux * t, p[1] + uy * t), (p[0] + ux * e, p[1] + uy * e), w)
        t = e + gap


def arrowhead(draw, tip, direction_deg, size=1.6):
    """Plný trojúhelník s hrotem v `tip`, směr ve stupních (0 = doprava, kladně dolů)."""
    a = math.radians(direction_deg)
    bx, by = tip[0] - size * math.cos(a), tip[1] - size * math.sin(a)
    px, py = -math.sin(a) * size * 0.45, math.cos(a) * size * 0.45
    draw.polygon([(s(tip[0]), s(tip[1])), (s(bx + px), s(by + py)), (s(bx - px), s(by - py))], fill=0)


def draw_diagram(draw):
    """Oko pozorovatele, horizont, slunce pod horizontem a úhel (zveličený)."""
    ex, ey = EYE
    # horizont (0°)
    line(draw, (ex + 5.5, ey), (HOR_END, ey), 0.35)
    text(draw, (HOR_END, ey - 1.2), "horizont 0°", EM_SMALL, "rs")

    # oko: dva oblouky + duhovka a zornička
    ew, eh = 9.0, 6.0
    r = (ew ** 2 / 4 + eh ** 2 / 4) / eh  # poloměr oblouku víčka
    half = math.degrees(math.asin((ew / 2) / r))
    for cy, start in ((ey + r - eh / 2, 270), (ey - r + eh / 2, 90)):
        draw.arc((s(ex - r), s(cy - r), s(ex + r), s(cy + r)),
                 start - half, start + half, fill=0, width=round(s(0.35)))
    ir = 1.9
    draw.ellipse((s(ex - ir), s(ey - ir), s(ex + ir), s(ey + ir)), outline=0, width=round(s(0.35)))
    pr = 0.9
    draw.ellipse((s(ex - pr), s(ey - pr), s(ex + pr), s(ey + pr)), fill=0)
    text(draw, (ex, ey + 4.2), "pozorovatel", EM_SMALL, "mt")

    # slunce pod horizontem
    a = math.radians(DRAW_ANGLE)
    sx, sy = ex + SUN_DIST * math.cos(a), ey + SUN_DIST * math.sin(a)
    sr = 3.8
    draw.ellipse((s(sx - sr), s(sy - sr), s(sx + sr), s(sy + sr)), outline=0, width=round(s(0.4)))
    for k in range(12):
        b = math.radians(k * 30 + 15)
        line(draw, (sx + (sr + 1.1) * math.cos(b), sy + (sr + 1.1) * math.sin(b)),
             (sx + (sr + 2.6) * math.cos(b), sy + (sr + 2.6) * math.sin(b)), 0.35)

    # spojnice oko -> střed slunce
    dashed(draw, (ex + 5.5 * math.cos(a), ey + 5.5 * math.sin(a)),
           (sx - (sr + 3.4) * math.cos(a), sy - (sr + 3.4) * math.sin(a)), 0.25)

    # oblouk úhlu se šipkou
    R = ARC_R
    draw.arc((s(ex - R), s(ey - R), s(ex + R), s(ey + R)), 0, DRAW_ANGLE - 2.5,
             fill=0, width=round(s(0.3)))
    arrowhead(draw, (ex + R * math.cos(a), ey + R * math.sin(a)), DRAW_ANGLE + 90)
    m = math.radians(DRAW_ANGLE / 2)
    text(draw, (ex + (R + 1.5) * math.cos(m), ey + (R + 1.5) * math.sin(m)), "\u22122,5°", EM_ANGLE, "lm", bold=True)
    lw = font(EM_ANGLE, bold=True).getlength("\u22122,5°") / SS / DPI * 25.4
    text(draw, (ex + (R + 1.5) * math.cos(m) + lw + 1.0, ey + (R + 1.5) * math.sin(m)),
         "(výchozí)", EM_SMALL, "lm")

    # +/− : posun úrovně sepnutí nahoru / dolů
    ax = sx + 13
    hl = ARROW_HALF
    line(draw, (ax, sy - hl), (ax, sy + hl), 0.35)
    arrowhead(draw, (ax, sy - hl - 1.2), -90)
    arrowhead(draw, (ax, sy + hl + 1.2), 90)
    text(draw, (ax + 1.6, sy - hl + 0.6), "+", EM_PM, "lm", bold=True)
    text(draw, (ax + 1.6, sy + hl - 0.6), "\u2212", EM_PM, "lm", bold=True)


def tw(txt, em, bold=False):
    """šířka textu (posun pera) v mm"""
    return font(em, bold).getlength(txt) / SS / DPI * 25.4


# malý rámeček slova v info řádku
_k = INFO_EM / 2.8
SB_EM, SB_GAP, SB_PAD, SB_H, SB_R, SB_STROKE = 2.5 * _k, 1.3 * _k, 1.5 * _k, 3.7 * _k, 0.9 * _k, 0.25


def boxed_word_w(word):
    f_b = font(SB_EM, bold=True)
    l, _, r, _ = ink_bbox(word, f_b)
    return (r - l) / SS / DPI * 25.4 + 2 * SB_PAD


def right_part_w(parts):
    w = 0.0
    for i, part in enumerate(parts):
        if isinstance(part, tuple):
            w += (SB_GAP if i else 0) + boxed_word_w(part[1]) + SB_GAP
        else:
            w += (tw(" ", INFO_EM) if i and not isinstance(parts[i - 1], tuple) else 0) + tw(part, INFO_EM)
    return w


def draw_right_part(draw, x, y, parts):
    em = INFO_EM
    for i, part in enumerate(parts):
        if isinstance(part, tuple):
            word = part[1]
            x += SB_GAP if i else 0
            f_b = font(SB_EM, bold=True)
            l, _, _, _ = ink_bbox(word, f_b)
            vref = word.replace("Ý", "Y").replace("Ě", "E")
            _, t, _, b = ink_bbox(vref, f_b)
            bw = boxed_word_w(word)
            cy = y - 0.716 * em / 2          # svislý střed verzálek (Arial cap height 0,716 em)
            hs = SB_STROKE / 2
            draw.rounded_rectangle((s(x - hs), s(cy - SB_H / 2 - hs), s(x + bw + hs), s(cy + SB_H / 2 + hs)),
                                   radius=s(SB_R + hs), outline=0, width=round(s(SB_STROKE)))
            draw.text((s(x + SB_PAD) - l, s(cy) - (t + b) / 2), word, font=f_b, fill=0, anchor="ls")
            x += bw + SB_GAP
        else:
            if i and not isinstance(parts[i - 1], tuple):
                x += tw(" ", INFO_EM)
            text(draw, (x, y), part, em, "ls")
            x += tw(part, em)


def draw_footer(draw, w_mm):
    em = INFO_EM
    sp, eq = tw(" ", em), tw("= ", em)
    totals = [tw(left, em) + sp + eq + right_part_w(right) for left, right in INFO_LINES]
    k = max(range(len(INFO_LINES)), key=lambda i: totals[i])
    eq_x = w_mm / 2 - totals[k] / 2 + tw(INFO_LINES[k][0], em) + sp   # x znaku "=" (nejdelší řádek na střed)
    for i, (left, right) in enumerate(INFO_LINES):
        y = INFO_Y + i * INFO_STEP
        text(draw, (eq_x - sp, y), left, em, "rs")
        text(draw, (eq_x, y), "=", em, "ls")
        draw_right_part(draw, eq_x + eq, y, right)
    print(f"info řádky: nejdelší '{INFO_LINES[k][0]}' {totals[k]:.2f} mm, '=' na x = {eq_x:.2f} mm")

    for i, c in enumerate(CONTACT_LINES):
        text(draw, (w_mm / 2, CONTACT_Y + i * CONTACT_STEP), c, CONTACT_EM, "ms")


def draw_forbidden(draw, w_mm, h_mm):
    """Obrys zakázaných oblastí ve spodních rozích (strany na okraji obrázku kryje rámeček)."""
    w, r, y0 = FORBID_LINE, FORBID_R, h_mm - FORBID_H
    for side in (-1, 1):                          # -1 = levý roh, 1 = pravý roh
        edge = 0.0 if side < 0 else w_mm
        xb = edge - side * FORBID_W               # svislá hranice oblasti
        cx, cy = xb + side * r, y0 + r            # střed oblouku
        line(draw, (edge, y0), (cx, y0), w)       # vodorovná hrana
        line(draw, (xb, cy), (xb, h_mm), w)       # svislá hrana
        ro = r + w / 2                            # Pillow kreslí oblouk dovnitř bboxu
        start, end = (270, 360) if side < 0 else (180, 270)
        draw.arc((s(cx - ro), s(cy - ro), s(cx + ro), s(cy + ro)), start, end, fill=0, width=round(s(w)))


def check_layout(img):
    """Ověří, že v zakázaných rozích není nic (kromě rámečku) a vypíše volné okraje obsahu."""
    px = lambda mm: round(mm2px(mm))
    inner = PIL.ImageChops.invert(img.crop((px(FRAME) + 2, px(FRAME) + 2,
                                            img.width - px(FRAME) - 2, img.height - px(FRAME) - 2)))
    off = px(FRAME) + 2
    fw, fh = px(FORBID_W + FORBID_CLEAR), px(FORBID_H + FORBID_CLEAR)
    for name, box in (("levý", (0, img.height - fh, fw, img.height)),
                      ("pravý", (img.width - fw, img.height - fh, img.width, img.height))):
        b = inner.crop((box[0] - off if box[0] else 0, box[1] - off, box[2] - off, box[3] - off)).point(
            lambda v: 255 if v > 8 else 0).getbbox()
        print(f"zakázaný {name} roh: {'OK, prázdný' if b is None else 'OBSAZENO ' + str(b)}")
    l, t, r, b = inner.point(lambda v: 255 if v > 8 else 0).getbbox()
    mm = lambda v: v / DPI * 25.4
    print(f"obsah od okraje: vlevo {mm(l + off):.2f}, vpravo {mm(img.width - r - off):.2f}, "
          f"nahoře {mm(t + off):.2f}, dole {mm(img.height - b - off):.2f} mm")


def main(out, bw=False):
    w_px, h_px = round(mm2px(W_MM)), round(mm2px(H_MM))
    w_mm, h_mm = w_px / DPI * 25.4, h_px / DPI * 25.4  # skutečný rozměr po zaokrouhlení
    img = PIL.Image.new("L", (w_px * SS, h_px * SS), 255)
    draw = PIL.ImageDraw.Draw(img)

    # rámeček – Pillow kreslí čáru dovnitř zadaného obdélníku
    draw.rectangle((0, 0, w_px * SS - 1, h_px * SS - 1), outline=0, width=round(s(FRAME)))

    cx0 = w_mm / 2
    for i, (label, vref, em) in enumerate(LABELS):
        cx = cx0 + (i - 1) * SPACING

        # puntík
        r = DOT_D / 2
        draw.ellipse((s(cx - r), s(DOT_Y - r), s(cx + r), s(DOT_Y + r)), fill=0)

        # text: vodorovně podle vlastních hranic, svisle podle textu bez diakritiky
        f = PIL.ImageFont.truetype(FONT_FILE, round(s(em)))
        l, _, rgt, _ = ink_bbox(label, f)
        _, t, _, b = ink_bbox(vref, f)
        x = s(cx) - (l + rgt) / 2
        y = s(BOX_CY) - (t + b) / 2
        draw.text((x, y), label, font=f, fill=0, anchor="ls")
        text_w = (rgt - l) / SS / DPI * 25.4

        # zakulacený rámeček; Pillow kreslí čáru dovnitř -> vnější obrys o půl čáry větší
        box_w = text_w + 2 * PAD_X
        hs = BOX_STROKE / 2
        draw.rounded_rectangle(
            (s(cx - box_w / 2 - hs), s(BOX_CY - BOX_H / 2 - hs),
             s(cx + box_w / 2 + hs), s(BOX_CY + BOX_H / 2 + hs)),
            radius=s(BOX_R + hs), outline=0, width=round(s(BOX_STROKE)))
        print(f"{label:6} text {text_w:5.2f} mm, box {box_w:5.2f} x {BOX_H:.2f} mm")

    # nákres kreslený do vlastní vrstvy a vodorovně vycentrovaný podle skutečných pixelů
    layer = PIL.Image.new("L", img.size, 255)
    draw_diagram(PIL.ImageDraw.Draw(layer))
    bl, bt, br_, bb = PIL.ImageChops.invert(layer).getbbox()
    dx = round((img.width - (bl + br_)) / 2)
    centred = PIL.Image.new("L", img.size, 255)
    centred.paste(layer.crop((bl, bt, br_, bb)), (bl + dx, bt))
    img = PIL.ImageChops.darker(img, centred)
    draw = PIL.ImageDraw.Draw(img)
    print(f"nákres: posun {dx / SS / DPI * 25.4:+.2f} mm, okraje "
          f"{(bl + dx) / SS / DPI * 25.4:.2f} / {(img.width - br_ - dx) / SS / DPI * 25.4:.2f} mm")
    draw_footer(draw, w_mm)

    check_layout(img.resize((w_px, h_px), PIL.Image.LANCZOS))  # kontrola ještě bez obrysů
    draw_forbidden(draw, w_mm, h_mm)
    img = img.resize((w_px, h_px), PIL.Image.LANCZOS)
    if bw:  # každý pixel černý/bílý podle pokrytí tvarem (práh 50 %), bez rastrování
        img = img.point(lambda v: 0 if v < 128 else 255).convert("1", dither=PIL.Image.Dither.NONE)
    img.save(out, dpi=(DPI, DPI))
    print(f"{w_px}x{h_px} px = {w_mm:.2f} x {h_mm:.2f} mm @ {DPI} dpi -> {out}")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--dpi", type=int, default=300)
    ap.add_argument("--bw", action="store_true")
    a = ap.parse_args()
    DPI = a.dpi
    SS = max(2, round(2400 / DPI))  # stejná hustota podvzorkování (2400 vzorků/palec)
    main(a.out, a.bw)
