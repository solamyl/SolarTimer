"""Schema: RC snubber (zhasici clen) on the contactor coil switched by the SolarTimer relay.

Usage: py contactor_rc_snubber.py contactor_rc_snubber.svg
"""
import sys

W, H = 1200, 860
INK = "#1a1a1a"
FILL = "#f4f6f8"
MAINS = "#b3261e"
SNUB = "#1f7a3a"
out = []


def a(s):
    out.append(s)


def line(pts, color=INK, w=2, dash=None):
    d = " ".join(f"{x},{y}" for x, y in pts)
    da = f' stroke-dasharray="{dash}"' if dash else ""
    a(f'<polyline points="{d}" fill="none" stroke="{color}" stroke-width="{w}" '
      f'stroke-linejoin="round" stroke-linecap="round"{da}/>')


def text(x, y, s, size=15, anchor="start", weight="normal", color=INK, italic=False):
    st = ' font-style="italic"' if italic else ""
    a(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" '
      f'font-weight="{weight}" fill="{color}"{st}>{s}</text>')


def dot(x, y, color=INK):
    a(f'<circle cx="{x}" cy="{y}" r="4.5" fill="{color}"/>')


def term(x, y, color=INK):
    a(f'<circle cx="{x}" cy="{y}" r="4.5" fill="white" stroke="{color}" stroke-width="2"/>')


def rect(x, y, w, h, dashed=False, color=INK, fill=FILL):
    da = ' stroke-dasharray="8 5"' if dashed else ""
    a(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="4" fill="{fill}" '
      f'stroke="{color}" stroke-width="2"{da}/>')


def no_contact(x, y1, y2, color=INK):
    """normally-open contact, vertical, open state, terminals at y1 (top) and y2 (bottom)"""
    m = (y1 + y2) / 2
    line([(x, y1), (x, m - 18)], color)
    line([(x, m - 18), (x + 22, m + 16)], color, 2.4)
    line([(x, m + 20), (x, y2)], color)
    line([(x - 8, m + 20), (x, m + 20)], color)
    term(x, y1, color)
    term(x, y2, color)
    return m


def lamp(cx, cy, r=24):
    a(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="white" stroke="{INK}" stroke-width="2.2"/>')
    k = r * 0.707
    line([(cx - k, cy - k), (cx + k, cy + k)])
    line([(cx - k, cy + k), (cx + k, cy - k)])


a(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
  f'font-family="Segoe UI, Helvetica, Arial, sans-serif">')
a(f'<rect width="{W}" height="{H}" fill="white"/>')

LY, NY = 100, 640          # L and N rails
# rails
line([(80, LY), (1120, LY)], MAINS, 2.6)
line([(80, NY), (1120, NY)], INK, 2.6)
text(70, LY + 5, "L", 18, "end", "bold", MAINS)
text(70, NY + 5, "N", 18, "end", "bold")
text(90, LY - 14, "230 V~ (přívod v rozvaděči)", 14, "start", color=MAINS)

# ---------- SolarTimer ----------
rect(160, 140, 290, 270, dashed=True)
text(305, 130, "SOLARTIMER", 16, "middle", "bold")
# PS1
rect(185, 300, 100, 70, fill="white")
text(235, 330, "PS1", 14, "middle", "bold")
text(235, 350, "IRM-10-5", 12, "middle")
line([(210, LY), (210, 300)], MAINS)
dot(210, LY, MAINS)
line([(260, 370), (260, NY)])
dot(260, NY)
# relay contact K1
KX = 360
line([(KX, LY), (KX, 175)], MAINS)
dot(KX, LY, MAINS)
no_contact(KX, 175, 265, MAINS)
text(KX + 14, 180, "COM", 13, "start", "bold")
text(KX + 14, 270, "NO", 13, "start", "bold")
text(KX - 14, 225, "K1", 15, "end", "bold")
text(305, 395, "K1 = relé modulu SolarTimeru", 12, "middle", color="#555", italic=True)

# NO -> contactor A1
CX = 720
A1Y, A2Y = 320, 480
line([(KX, 265), (KX, 285), (CX, 285), (CX, A1Y)], MAINS)

# ---------- Contactor KM1 ----------
rect(672, 150, 358, 360, dashed=True, fill="none")
text(851, 140, "STYKAČ KM1", 16, "middle", "bold")
# coil
term(CX, A1Y)
term(CX, A2Y)
text(CX + 12, A1Y + 5, "A1", 14, "start", "bold")
text(CX + 12, A2Y + 5, "A2", 14, "start", "bold")
line([(CX, A1Y), (CX, 360)])
a(f'<rect x="{CX - 22}" y="360" width="44" height="80" fill="white" stroke="{INK}" stroke-width="2.4"/>')
text(CX + 32, 395, "cívka", 13, "start", color="#555", italic=True)
text(CX + 32, 411, "230 V~", 13, "start", color="#555", italic=True)
line([(CX, 440), (CX, A2Y)])
line([(CX, A2Y), (CX, NY)])
dot(CX, NY)

# RC snubber directly on A1-A2
RX = 620
line([(CX, A1Y), (RX, A1Y), (RX, 345)], SNUB, 2.4)
a(f'<rect x="{RX - 10}" y="345" width="20" height="50" fill="white" stroke="{SNUB}" stroke-width="2.4"/>')
line([(RX, 395), (RX, 420)], SNUB, 2.4)
line([(RX - 20, 420), (RX + 20, 420)], SNUB, 3)
line([(RX - 20, 432), (RX + 20, 432)], SNUB, 3)
line([(RX, 432), (RX, A2Y), (CX, A2Y)], SNUB, 2.4)
text(RX - 22, 368, "R 100 Ω", 13, "end", "bold", SNUB)
text(RX - 22, 384, "0,5–1 W", 12, "end", color=SNUB)
text(RX - 30, 424, "C 100 nF", 13, "end", "bold", SNUB)
text(RX - 30, 440, "X2, 275 V~", 12, "end", color=SNUB)
a(f'<rect x="488" y="335" width="172" height="122" rx="6" fill="none" stroke="{SNUB}" '
  f'stroke-width="1.6" stroke-dasharray="4 4"/>')
text(560, 474, "RC člen (zhášecí člen)", 14, "middle", "bold", SNUB)
text(560, 492, "přímo na svorky A1–A2", 13, "middle", color=SNUB)

# main contact
MX = 940
line([(MX, LY), (MX, 175)], MAINS, 3)
dot(MX, LY, MAINS)
m = no_contact(MX, 175, 265, MAINS)
text(MX + 14, 180, "1 / L1", 13, "start", "bold")
text(MX + 14, 270, "2 / T1", 13, "start", "bold")
text(MX + 40, 225, "hlavní kontakt", 12, "start", color="#555", italic=True)
# mechanical link coil -> main contact
line([(CX + 22, 380), (850, 380), (850, m), (MX + 8, m)], INK, 1.6, "6 4")
# lamps
line([(MX, 265), (MX, 546)], MAINS, 3)
lamp(MX, 570)
line([(MX, 594), (MX, NY)], INK, 3)
dot(MX, NY)
text(MX + 34, 565, "osvětlení ulice", 14, "start", "bold")
text(MX + 34, 583, "(velký proud)", 13, "start", color="#555")

# ---------- notes ----------
ny = 700
text(80, ny, "Poznámky", 15, "start", "bold")
notes = [
    "RC člen připojit přímo na svorky A1–A2 cívky stykače, co nejkratšími vodiči (ne k relé SolarTimeru).",
    "Hodnoty pro cívku 230 V~: R 100 Ω / 0,5–1 W v sérii s C 100 nF třídy X2 (275 V~). Nebo hotový RC modul pro daný typ stykače.",
    "Proč ne paralelně ke kontaktům relé: rozepnutým relé by přes RC tekl ~7 mA a stykač by mohl bzučet nebo nepustit.",
    "Doplněk / alternativa: varistor 275 V~ (např. S14K275) také paralelně k A1–A2.",
]
for i, s in enumerate(notes):
    text(80, ny + 24 + i * 22, "• " + s, 13)

# title
text(W - 80, 40, "SolarTimer – odrušení cívky stykače", 20, "end", "bold")

a("</svg>")
open(sys.argv[1], "w", encoding="utf-8").write("\n".join(out))
