#!/usr/bin/env python3
"""Rysuje schemat połączeń do docs/schemat.svg. Numery GPIO jak w include/pins.h.

    python3 tools/make_wiring.py
"""
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "docs" / "schemat.svg"

ROW = 24                     # odstęp między pinami
TOP = 130                    # y pierwszego pinu
DEV_L = (30, 270)            # moduły po lewej: x od, x do (piny po prawej stronie)
DEV_R = (960, 1170)          # moduły po prawej (piny po lewej stronie)
BOARD = (520, 720)           # płytka ESP32-S3

COL = {"spi": "#2563eb", "i2s": "#9333ea", "i2c": "#0d9488",
       "enc": "#ea580c", "btn": "#64748b"}
POWER = {"3V3": "#dc2626", "5V": "#b91c1c", "GND": "#111827"}

# Moduł: nazwa, podpis, lista pinów (nazwa na module, cel, kolor).
# Cel: liczba = GPIO, "3V3"/"5V"/"GND" = zasilanie, "nc" = niepodłączony,
# ("=", "SCK") = połączony z innym pinem tego samego modułu.
LEFT = [
    ("TFT 3,5\" ST7796 + dotyk XPT2046", "SPI, 480×320", [
        ("VCC", "3V3", None), ("GND", "GND", None),
        ("CS", 10, "spi"), ("RESET", 9, "spi"), ("DC", 14, "spi"),
        ("SDI (MOSI)", 11, "spi"), ("SCK", 12, "spi"), ("LED", 21, "spi"),
        ("SDO (MISO)", 13, "spi"),
        ("T_CLK", ("=", "SCK"), "spi"), ("T_CS", 47, "spi"),
        ("T_DIN", ("=", "SDI (MOSI)"), "spi"), ("T_DO", ("=", "SDO (MISO)"), "spi"),
        ("T_IRQ", "nc", None),
    ]),
    ("RDA5807M", "tuner FM, I2C (nieobsługiwany)", [
        ("VCC", "3V3", None), ("GND", "GND", None),
        ("SDA", 1, "i2c"), ("SCL", 2, "i2c"),
    ]),
]
RIGHT = [
    ("PCM5102", "DAC I2S", [
        ("VIN", "5V", None), ("GND", "GND", None),
        ("LCK", 7, "i2s"), ("DIN", 6, "i2s"), ("BCK", 5, "i2s"),
        ("SCK", "GND", None),
    ]),
    ("ENC1", "głośność", [
        ("+", "3V3", None), ("GND", "GND", None),
        ("S1", 8, "enc"), ("S2", 18, "enc"), ("KEY", 17, "enc"),
    ]),
    ("ENC2", "stacje", [
        ("+", "3V3", None), ("GND", "GND", None),
        ("S1", 39, "enc"), ("S2", 40, "enc"), ("KEY", 41, "enc"),
    ]),
    ("MODE", "przycisk SW1", [
        ("1", 42, "btn"), ("2", "GND", None),
    ]),
]
NOTES = {
    "RDA5807M": "4,7 kΩ z SDA i SCL do 3V3",
    "PCM5102": "zworki: FLT=L DEMP=L XSMT=H FMT=L",
}

svg = []


def add(s):
    svg.append(s)


def text(x, y, s, size=13, anchor="start", weight="normal", fill="#111827", italic=False):
    st = ' font-style="italic"' if italic else ""
    add(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" '
        f'font-weight="{weight}" fill="{fill}"{st}>{s}</text>')


def net_label(x, y, net, side):
    """Flaga zasilania: krótki odcinek i nazwa sieci."""
    c = POWER[net]
    dx = 30 if side == "left" else -30
    add(f'<line x1="{x}" y1="{y}" x2="{x + dx}" y2="{y}" stroke="{c}" stroke-width="2"/>')
    w = 34
    bx = x + dx if side == "left" else x + dx - w
    add(f'<rect x="{bx}" y="{y - 9}" width="{w}" height="18" rx="3" fill="{c}"/>')
    text(bx + w / 2, y + 4.5, net, 11, "middle", "bold", "#fff")


def draw_side(modules, side, board_pins):
    (x0, x1) = DEV_L if side == "left" else DEV_R
    pin_x = x1 if side == "left" else x0
    board_x = BOARD[0] if side == "left" else BOARD[1]
    y = TOP
    jog = 0
    for name, sub, pins in modules:
        top = y - 46
        rows = {}
        for i, (pname, _, _) in enumerate(pins):
            rows[pname] = y + i * ROW
        bottom = y + (len(pins) - 1) * ROW + 16
        add(f'<rect x="{x0}" y="{top}" width="{x1 - x0}" height="{bottom - top}" rx="8" '
            f'fill="#f8fafc" stroke="#334155" stroke-width="1.5"/>')
        tx = x0 + 12 if side == "left" else x1 - 12
        anchor = "start" if side == "left" else "end"
        text(tx, top + 18, name, 13, anchor, "bold")
        text(tx, top + 34, sub, 11, anchor, fill="#475569", italic=True)
        note = NOTES.get(name)
        if note:
            text((x0 + x1) / 2, bottom + 16, note, 10, "middle", fill="#475569", italic=True)

        for pname, target, color in pins:
            py = rows[pname]
            lx = pin_x - 8 if side == "left" else pin_x + 8
            la = "end" if side == "left" else "start"
            text(lx, py + 4.5, pname, 12, la)
            add(f'<circle cx="{pin_x}" cy="{py}" r="3" fill="#334155"/>')
            if target in POWER:
                net_label(pin_x, py, target, side)
            elif target == "nc":
                dx = 18 if side == "left" else -18
                add(f'<line x1="{pin_x}" y1="{py}" x2="{pin_x + dx}" y2="{py}" stroke="#94a3b8" stroke-width="2"/>')
                cx = pin_x + dx
                add(f'<path d="M{cx - 5},{py - 5} L{cx + 5},{py + 5} M{cx - 5},{py + 5} L{cx + 5},{py - 5}" '
                    f'stroke="#94a3b8" stroke-width="2"/>')
                text(cx + (10 if side == "left" else -10), py + 4.5, "niepodłączony", 11,
                     "start" if side == "left" else "end", fill="#94a3b8", italic=True)
            elif isinstance(target, tuple):
                # pin połączony z innym pinem modułu: odcinek w bok i w górę do tamtej linii
                ty = rows[target[1]]
                c = COL[color]
                jx = pin_x + (40 + jog * 22) * (1 if side == "left" else -1)
                jog += 1
                add(f'<polyline points="{pin_x},{py} {jx},{py} {jx},{ty}" fill="none" '
                    f'stroke="{c}" stroke-width="2" stroke-dasharray="6 3"/>')
                add(f'<circle cx="{jx}" cy="{ty}" r="4" fill="{c}"/>')
            else:
                c = COL[color]
                add(f'<line x1="{pin_x}" y1="{py}" x2="{board_x}" y2="{py}" stroke="{c}" stroke-width="2.2"/>')
                board_pins.append((side, py, target, c))
        y = bottom + (84 if note else 64)
    return y


def main():
    W = 1200
    text(W / 2, 34, "Radio internetowe ESP32-S3: schemat połączeń", 20, "middle", "bold")

    board_pins = []
    yl = draw_side(LEFT, "left", board_pins)
    yr = draw_side(RIGHT, "right", board_pins)
    bottom = max(yl, yr) - 30

    # płytka
    bx0, bx1 = BOARD
    btop = TOP - 50
    add(f'<rect x="{bx0}" y="{btop}" width="{bx1 - bx0}" height="{bottom - btop}" rx="10" '
        f'fill="#ecfdf5" stroke="#065f46" stroke-width="2"/>')
    text((bx0 + bx1) / 2, btop + 24, "ESP32-S3", 18, "middle", "bold", "#065f46")
    text((bx0 + bx1) / 2, btop + 42, "Freenove N16R8", 12, "middle", fill="#065f46")
    for side, py, gpio, c in board_pins:
        x = bx0 if side == "left" else bx1
        add(f'<rect x="{x - 4}" y="{py - 4}" width="8" height="8" fill="{c}"/>')
        tx = x + 10 if side == "left" else x - 10
        text(tx, py + 4.5, f"GPIO{gpio}", 12, "start" if side == "left" else "end", "bold", c)

    # wyprowadzenia zasilania płytki
    py = bottom - 92
    text(bx0 + 10, py - 18, "zasilanie", 11, "start", fill="#065f46", italic=True)
    for i, net in enumerate(("3V3", "5V", "GND")):
        y = py + i * ROW
        add(f'<rect x="{bx0 - 4}" y="{y - 4}" width="8" height="8" fill="{POWER[net]}"/>')
        text(bx0 + 10, y + 4.5, net, 12, "start", "bold", POWER[net])
        net_label(bx0 - 4, y, net, "right")
    text((bx0 + bx1) / 2, bottom - 14, "USB (CH343): zasilanie 5 V i log", 10, "middle",
         fill="#065f46", italic=True)

    # legenda
    ly = bottom + 40
    items = [("SPI: ekran i dotyk", COL["spi"]), ("I2S: DAC", COL["i2s"]), ("I2C: tuner FM", COL["i2c"]),
             ("enkodery", COL["enc"]), ("przycisk", COL["btn"])]
    x = 40
    for label, c in items:
        add(f'<line x1="{x}" y1="{ly}" x2="{x + 28}" y2="{ly}" stroke="{c}" stroke-width="3"/>')
        text(x + 36, ly + 4.5, label, 12)
        x += 52 + len(label) * 7.2
    add(f'<line x1="{x}" y1="{ly}" x2="{x + 28}" y2="{ly}" stroke="{COL["spi"]}" stroke-width="2" '
        f'stroke-dasharray="6 3"/>')
    text(x + 36, ly + 4.5, "linia wspólna (kropka = połączenie)", 12)
    text(40, ly + 24, "Wszystkie sieci o tej samej nazwie (3V3, 5V, GND) są ze sobą połączone. "
         "Piny ESP32-S3 nie tolerują 5 V: enkodery zasilaj z 3V3.", 11, fill="#475569")

    H = int(ly + 44)
    svg[:0] = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
               f'font-family="DejaVu Sans, Verdana, Arial, sans-serif">',
               f'<rect width="{W}" height="{H}" fill="#ffffff"/>']
    add("</svg>")
    print(f"rozmiar {W}x{H}")
    OUT.parent.mkdir(exist_ok=True)
    OUT.write_text("\n".join(svg) + "\n", encoding="utf-8")
    print(f"zapisano {OUT}")


if __name__ == "__main__":
    main()
