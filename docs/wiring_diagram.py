import sys

# drawing extent (content coords) 18..1616 x 95..941 -> uniform 40 px margin
MARGIN = 40
SIDE = 20   # side labels "230 V~ mains" / "street lighting circuit" may reach into the margin
OX, OY = SIDE - 18, MARGIN - 95
W, H = (1616 - 18) + 2 * SIDE, (941 - 95) + 2 * MARGIN
out = []
INK = "#1a1a1a"
FILL = "#f4f6f8"
BUS = "#1f5fa8"
MAINS = "#b3261e"


def a(s):
    out.append(s)


def line(pts, color=INK, w=2, dash=None):
    d = " ".join(f"{x},{y}" for x, y in pts)
    da = f' stroke-dasharray="{dash}"' if dash else ""
    a(f'<polyline points="{d}" fill="none" stroke="{color}" stroke-width="{w}" stroke-linejoin="round" stroke-linecap="round"{da}/>')


def text(x, y, s, size=15, anchor="start", weight="normal", color=INK, italic=False):
    st = ' font-style="italic"' if italic else ""
    a(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" font-weight="{weight}" fill="{color}"{st}>{s}</text>')


def dot(x, y, color=INK):
    a(f'<circle cx="{x}" cy="{y}" r="4.5" fill="{color}"/>')


def term(x, y, color=INK):
    a(f'<circle cx="{x}" cy="{y}" r="4" fill="white" stroke="{color}" stroke-width="2"/>')


def box(x, y, w, h, title, sub=None, dashed=False):
    da = ' stroke-dasharray="8 5"' if dashed else ""
    a(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="4" fill="{FILL}" stroke="{INK}" stroke-width="2.2"{da}/>')
    text(x + w / 2, y - 24 if sub else y - 10, title, 16, "middle", "bold")
    if sub:
        text(x + w / 2, y - 7, sub, 13, "middle", color="#555")


def pin(x, y, side, label, num=None, L=30):
    """pin stub from box edge (x,y) outward; label inside box"""
    if side == "L":
        line([(x, y), (x - L, y)])
        text(x + 8, y + 5, label, 14)
    elif side == "R":
        line([(x, y), (x + L, y)])
        text(x - 8, y + 5, label, 14, "end")
    elif side == "B":
        line([(x, y), (x, y + L)])
        a(f'<text x="{x}" y="{y - 8}" font-size="14" text-anchor="middle" fill="{INK}">{label}</text>')
    elif side == "T":
        line([(x, y), (x, y - L)])
        text(x, y + 18, label, 14, "middle")


def gnd(x, y):
    line([(x, y), (x, y + 14)])
    line([(x - 13, y + 14), (x + 13, y + 14)], w=2.4)
    line([(x - 8, y + 20), (x + 8, y + 20)], w=2.2)
    line([(x - 3, y + 26), (x + 3, y + 26)], w=2)


def vcc(x, y, label="+5V", down=False, color=INK):
    if not down:
        line([(x, y), (x, y - 16)], color)
        line([(x - 11, y - 16), (x + 11, y - 16)], color, 2.6)
        text(x, y - 23, label, 14, "middle", "bold", color)
    else:
        line([(x, y), (x, y + 16)], color)
        line([(x - 11, y + 16), (x + 11, y + 16)], color, 2.6)
        text(x, y + 34, label, 14, "middle", "bold", color)


def netlabel(x, y, label, direction="L", color=INK):
    """flag attached at (x,y), pointing away"""
    w = 12 + 9 * len(label)
    if direction == "L":
        pts = [(x, y), (x - 8, y - 10), (x - w, y - 10), (x - w, y + 10), (x - 8, y + 10), (x, y)]
        tx = x - 8 - (w - 8) / 2
    else:
        pts = [(x, y), (x + 8, y - 10), (x + w, y - 10), (x + w, y + 10), (x + 8, y + 10), (x, y)]
        tx = x + 8 + (w - 8) / 2
    line(pts, color, 1.8)
    text(tx, y + 5, label, 13, "middle", "bold", color)


def resistor_v(x, y1, y2, label, left=False, ly=None):
    m = (y1 + y2) / 2
    line([(x, y1), (x, m - 24)])
    line([(x, m + 24), (x, y2)])
    a(f'<rect x="{x - 9}" y="{m - 24}" width="18" height="48" fill="white" stroke="{INK}" stroke-width="2.2"/>')
    if left:
        text(x - 16, m - 4 if ly is None else ly, label, 14, "end", "bold")
    else:
        text(x + 16, m - 4, label, 14, "start", "bold")


def button(x1, y, x2, label):
    """normally-open push button between x1 and x2 at height y"""
    mx = (x1 + x2) / 2
    cx1, cx2 = mx - 20, mx + 20          # compact symbol, rest is plain wire
    line([(x1, y), (cx1, y)])
    line([(cx2, y), (x2, y)])
    term(cx1, y)
    term(cx2, y)
    line([(cx1 - 4, y - 12), (cx2 + 4, y - 12)], w=2.4)
    line([(mx, y - 12), (mx, y - 22)])
    line([(mx - 7, y - 22), (mx + 7, y - 22)])
    text(mx, y - 29, label, 12, "middle", "bold")


def lamp(cx, cy, r=20):
    a(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="white" stroke="{INK}" stroke-width="2.2"/>')
    k = r * 0.707
    line([(cx - k, cy - k), (cx + k, cy + k)])
    line([(cx - k, cy + k), (cx + k, cy - k)])


def led_h(x1, x2, y):
    """LED, anode left -> cathode right"""
    mx = (x1 + x2) / 2
    line([(x1, y), (mx - 10, y)])
    line([(mx + 10, y), (x2, y)])
    a(f'<polygon points="{mx - 10},{y - 11} {mx - 10},{y + 11} {mx + 10},{y}" fill="white" stroke="{INK}" stroke-width="2"/>')
    line([(mx + 10, y - 12), (mx + 10, y + 12)], w=2.4)
    for dx in (0, 9):
        sx, sy = mx - 2 + dx, y - 14
        line([(sx, sy), (sx + 10, sy - 12)], w=1.6)
        a(f'<polygon points="{sx + 10},{sy - 12} {sx + 3},{sy - 9} {sx + 9},{sy - 5}" fill="{INK}"/>')


def antenna(x, y):
    line([(x, y), (x, y - 40)])
    line([(x - 14, y - 58), (x, y - 40), (x + 14, y - 58)])
    line([(x, y - 40), (x, y - 58)])


a(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
  f'font-family="Segoe UI, Helvetica, Arial, sans-serif">')
a(f'<rect width="{W}" height="{H}" fill="white"/>')
a(f'<g transform="translate({OX},{OY})">')

# ---------------- Arduino Nano ----------------
NX, NY, NW, NH = 670, 190, 260, 560
box(NX, NY, NW, NH, "U1  ARDUINO NANO", "ATmega328P, 5 V")
left = {"SDA": 260, "SCL": 310, "5V": 400, "3V3": 470, "GND": 540, "VIN": 620}
lbl_left = {"SDA": "A4 / SDA", "SCL": "A5 / SCL", "5V": "5V", "3V3": "3V3", "GND": "GND", "VIN": "VIN"}
for k, y in left.items():
    pin(NX, y, "L", lbl_left[k])
right = {"D12": 270, "D9": 360, "D8": 410, "D7": 460, "D4": 590, "D3": 640, "GND": 700}
lbl_right = {"D4": "D4 (SoftSerial RX)", "D3": "D3 (SoftSerial TX)"}
for k, y in right.items():
    pin(NX + NW, y, "R", lbl_right.get(k, k))
PL, PR = NX - 30, NX + NW + 30

# 5V pin: not connected in this (AC-powered) variant
line([(PL - 6, left["5V"] - 6), (PL + 6, left["5V"] + 6)], w=2.2)
line([(PL - 6, left["5V"] + 6), (PL + 6, left["5V"] - 6)], w=2.2)
text(PL - 12, left["5V"] + 5, "n.c. *", 13, "end", italic=True, color="#555")

# 3V3 -> net label
line([(PL, left["3V3"]), (PL - 20, left["3V3"])])
netlabel(PL - 20, left["3V3"], "3V3")
# GND
line([(PL, left["GND"]), (PL - 25, left["GND"])])
gnd(PL - 25, left["GND"])
# right GND
line([(PR, right["GND"]), (PR + 25, right["GND"])])
gnd(PR + 25, right["GND"])

# ---------------- I2C bus ----------------
SDA_X, SCL_X = 495, 525   # SDA left, SCL right
# LCD
DX, DY, DW, DH = 120, 165, 220, 170
box(DX, DY, DW, DH, "LCD 20×4 (2004A)", "I²C address 0x27")
lcd = {"VCC": 200, "GND": 230, "SDA": 270, "SCL": 300}   # SDA/SCL centred between A4 (260) and A5 (310)
for k, y in lcd.items():
    pin(DX + DW, y, "R", k)
DP = DX + DW + 30
vcc(DP + 25, lcd["VCC"])
line([(DP, lcd["VCC"]), (DP + 25, lcd["VCC"])])
line([(DP, lcd["GND"]), (DP + 25, lcd["GND"])])
gnd(DP + 25, lcd["GND"])
# RTC
RX_, RY, RW, RH = 120, 425, 220, 160
box(RX_, RY, RW, RH, "RTC DS3231 + AT24C32", "I²C 0x68 (RTC), 0x57 (EEPROM)")
rtc = {"VCC": 450, "GND": 480, "SDA": 520, "SCL": 550}   # same order as LCD
for k, y in rtc.items():
    pin(RX_ + RW, y, "R", k)
RP = RX_ + RW + 30
line([(RP, rtc["VCC"]), (RP + 25, rtc["VCC"])])
vcc(RP + 25, rtc["VCC"])
line([(RP, rtc["GND"]), (RP + 25, rtc["GND"])])
gnd(RP + 25, rtc["GND"])

# bus lines: vertical SDA / SCL wires, pull-ups R1 / R2 continue them straight up
PU_TOP, PU_BOT = 140, 220
line([(SDA_X, PU_BOT), (SDA_X, rtc["SDA"]), (RP, rtc["SDA"])], BUS, 2.4)
line([(SCL_X, PU_BOT), (SCL_X, rtc["SCL"]), (RP, rtc["SCL"])], BUS, 2.4)
line([(DP, lcd["SDA"]), (SDA_X, lcd["SDA"])], BUS, 2.4)
dot(SDA_X, lcd["SDA"], BUS)
line([(DP, lcd["SCL"]), (SCL_X, lcd["SCL"])], BUS, 2.4)       # crosses SDA wire, no junction
dot(SCL_X, lcd["SCL"], BUS)
line([(PL, left["SDA"]), (SDA_X, left["SDA"])], BUS, 2.4)    # crosses SCL wire, no junction
dot(SDA_X, left["SDA"], BUS)
line([(PL, left["SCL"]), (SCL_X, left["SCL"])], BUS, 2.4)
dot(SCL_X, left["SCL"], BUS)
text(SDA_X - 8, (PU_BOT + rtc["SCL"]) / 2 + 5, "SDA", 13, "end", "bold", BUS)   # mid of vertical wire, outside
text(SCL_X + 8, (PU_BOT + rtc["SCL"]) / 2 + 5, "SCL", 13, "start", "bold", BUS)
# I2C pull-ups R1 (SDA), R2 (SCL) on top of the vertical bus wires
for x, name, dx, anc in ((SDA_X, "R1", -14, "end"), (SCL_X, "R2", 14, "start")):   # labels outside
    resistor_v(x, PU_BOT, PU_TOP, "")
    m = (PU_TOP + PU_BOT) / 2
    text(x + dx, m - 4, name, 14, anc, "bold")
    text(x + dx, m + 13, "4k7", 14, anc, "bold")
# common +5V for both pull-ups
line([(SCL_X, PU_TOP), (SDA_X, PU_TOP)])
dot((SCL_X + SDA_X) / 2, PU_TOP)
vcc((SCL_X + SDA_X) / 2, PU_TOP)

# ---------------- AC/DC power supply ----------------
SX, SY, SW, SH = 120, 760, 220, 150   # same width as LCD / RTC
box(SX, SY, SW, SH, "PS1  MEAN WELL IRM-10-5", "AC/DC 230 V~ → 5 V / 2 A, 10 W")
text(SX + SW / 2, SY + 82, "~ / =", 26, "middle", color="#555")
ps_in = {"L": 800, "N": 870}
for k, y in ps_in.items():
    pin(SX, y, "L", "AC/" + k, L=40)
    term(SX - 40, y, MAINS)
text(SX - 52, 840, "230 V~", 15, "end", "bold", MAINS)
text(SX - 52, 858, "mains", 13, "end", color=MAINS)
ps_out = {"+5V": 800, "GND": 870}
for k, y in ps_out.items():
    pin(SX + SW, y, "R", {"+5V": "+V", "GND": "−V"}[k])
SO = SX + SW + 30
# +5V -> VIN
VX = 600
line([(SO, ps_out["+5V"]), (VX, ps_out["+5V"]), (VX, left["VIN"]), (PL, left["VIN"])])
dot(SO + 30, ps_out["+5V"])
vcc(SO + 30, ps_out["+5V"])          # same distance as GND
line([(SO, ps_out["GND"]), (SO + 30, ps_out["GND"])])
gnd(SO + 30, ps_out["GND"])

# ---------------- Relay module ----------------
KX, KY, KW, KH = 1150, 130, 260, 190
box(KX, KY, KW, KH, "K1  1-CHANNEL RELAY MODULE 5 V", "active LOW: D12 = LOW → relay ON", dashed=True)
pin(KX, right["D12"], "L", "IN", L=30)
line([(PR, right["D12"]), (KX - 30, right["D12"])])
# VCC / GND on the left above IN (same style as LCD / RTC)
kb = {"VCC": right["D12"] - 70, "GND": right["D12"] - 40}
for k, y in kb.items():
    pin(KX, y, "L", k)
line([(KX - 30, kb["VCC"]), (KX - 55, kb["VCC"])])
vcc(KX - 55, kb["VCC"])
line([(KX - 30, kb["GND"]), (KX - 55, kb["GND"])])
gnd(KX - 55, kb["GND"])
# coil
cx, cy = 1240, 215
a(f'<rect x="{cx - 16}" y="{cy - 26}" width="32" height="52" fill="white" stroke="{INK}" stroke-width="2.2"/>')
line([(cx - 16, cy + 26), (cx + 16, cy - 26)], w=1.6)
# contacts: NO top, COM middle, NC bottom
ko = {"NO": 170, "COM": 230, "NC": 290}
for k, y in ko.items():
    line([(KX + KW, y), (KX + KW + 30, y)])
    term(KX + KW + 30, y)
    text(KX + KW + 7, y - 7, k, 12, "start", "bold")
line([(KX + KW, ko["NO"]), (1325, ko["NO"]), (1325, 198)])
line([(KX + KW, ko["NC"]), (1325, ko["NC"]), (1325, 262)])
line([(KX + KW, ko["COM"]), (1360, ko["COM"])])    # COM terminal → blade pivot
dot(1360, ko["COM"])
line([(1360, ko["COM"]), (1327, 262)], w=2.4)          # blade resting on NC
line([(1325, 198), (1335, 198)])
line([(1320, 262), (1332, 262)])
line([(cx + 16, cy), (1344, 246)], dash="5 4", w=1.6)  # mechanical link
# panel indicator LED wired to module LED pads
lx1, lx2 = 1310, 1390
for x in (lx1, lx2):
    line([(x, KY + KH), (x, KY + KH + 8)])
text((lx1 + lx2) / 2, KY + KH - 8, "LED pads", 12, "middle", color="#555")
line([(lx1, KY + KH + 8), (lx1, 380)])
line([(lx2, KY + KH + 8), (lx2, 380)])
led_h(lx1, lx2, 380)
text((lx1 + lx2) / 2, 408, "relay status LED", 13, "middle", "bold")
text((lx1 + lx2) / 2, 424, "(module LED moved off-board)", 12, "middle", color="#555", italic=True)

# load circuit
LX = 1540
LY = (ko["NO"] + ko["COM"]) / 2          # lamp centred between NO and COM
line([(KX + KW + 30, ko["NO"]), (LX, ko["NO"]), (LX, LY - 20)])
lamp(LX, LY)
line([(LX, LY + 20), (LX, ko["COM"]), (KX + KW + 30, ko["COM"])])
text(LX + 28, LY - 12, "street", 13, "start", "bold")
text(LX + 28, LY + 4, "lighting", 13, "start", "bold")
text(LX + 28, LY + 20, "circuit", 13, "start", "bold")
text(KX + KW + 42, ko["NC"] + 5, "n.c.", 13, "start", color="#555", italic=True)

# ---------------- Buttons ----------------
GX = 1130
for k, lab in (("D9", "SW1 [SEL]"), ("D8", "SW2 [+]"), ("D7", "SW3 [−]")):
    y = right[k]
    button(PR, y, GX, lab)
    dot(GX, y) if k != "D9" else None
line([(GX, right["D9"]), (GX, right["D7"]), (GX, right["D7"] + 20)])
gnd(GX, right["D7"] + 20)
text(PR + 10, right["D7"] + 30, "active LOW, internal pull-ups", 12, "start", color="#555", italic=True)

# ---------------- GPS ----------------
GPX, GPY, GPW, GPH = 1170, 570, 230, 170
box(GPX, GPY, GPW, GPH, "GPS  u-blox NEO-6M", "UART 9600 Bd")
gp = {"VCC": 600, "RX": right["D3"], "TX": 680, "GND": 715}   # RX level with D3
for k, y in gp.items():
    pin(GPX, y, "L", k)
GL = GPX - 30
line([(GL, gp["VCC"]), (GL - 20, gp["VCC"])])
netlabel(GL - 20, gp["VCC"], "3V3")
# D4 (RX) <- GPS TX ; D3 (TX) -> GPS RX
BMX = (PR + GX) / 2   # under the centre of the buttons
line([(PR, right["D4"]), (BMX, right["D4"]), (BMX, gp["TX"]), (GL, gp["TX"])])
line([(PR, right["D3"]), (GL, gp["RX"])])                    # straight
line([(GL, gp["GND"]), (GL - 25, gp["GND"])])
gnd(GL - 25, gp["GND"])
line([(GPX + GPW, 610), (GPX + GPW + 40, 610)])
antenna(GPX + GPW + 40, 610)
text(GPX + GPW + 60, 570, "antenna", 12, "start", color="#555", italic=True)

# ---------------- Notes ----------------
nx, ny = 670, 838 + 86 - 24 - 4 * 21   # last note baseline = last title-block line (ty + 86)
text(nx, ny, "Notes", 15, "start", "bold")
notes = [
    "Power symbols +5V / GND / 3V3 with the same name are connected.",
    "+5V rail = output of PS1; it feeds VIN and all 5 V modules.",
    "* USB-powered variant: PS1 omitted, +5V rail is taken from the Nano 5V pin.",
    "I²C pull-ups R1, R2 4k7 on SDA and SCL (modules have none).",
    "Wire crossings without a dot are not connected.",
]
for i, s in enumerate(notes):
    text(nx, ny + 24 + i * 21, "• " + s, 13)

# title block
tw, th = 400, 100
tx, ty = 1561 - tw, 838   # right edge aligned with the lamp (graphics edge)
a(f'<rect x="{tx}" y="{ty}" width="{tw}" height="{th}" fill="none" stroke="{INK}" stroke-width="2"/>')
line([(tx, ty + 44), (tx + tw, ty + 44)], w=1.4)
line([(tx + 200, ty + 44), (tx + 200, ty + th)], w=1.4)
text(tx + 12, ty + 30, "SolarTimer – wiring diagram", 19, "start", "bold")
text(tx + 12, ty + 66, "Sun-driven street light switch", 12)
text(tx + 12, ty + 86, "Arduino Nano", 12)
text(tx + 212, ty + 66, "Author: Štěpán Škrob", 12)
text(tx + 212, ty + 86, "Rev. 4 · 2026-12-29", 12)

a("</g>")
a("</svg>")
open(sys.argv[1], "w", encoding="utf-8").write("\n".join(out))
