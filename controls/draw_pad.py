#!/usr/bin/env python3
"""Draws the picture of the pad that the Controls screen shows: python3 draw_pad.py out.png. Needs cairocffi."""
import math, sys
import cairocffi as cairo

W, H = 1280, 720
AMBER, PALE, DIM = (1.0, .58, .12), (.93, .95, .94), (.52, .62, .60)
HEAD, TEXT = 'Anton', sys.argv[2] if len(sys.argv) > 2 else 'Fira Sans'
s = cairo.ImageSurface(cairo.FORMAT_ARGB32, W, H)
c = cairo.Context(s)


def grey(top, bottom, y0, y1):
    g = cairo.LinearGradient(0, y0, 0, y1)
    g.add_color_stop_rgb(0, *top)
    g.add_color_stop_rgb(1, *bottom)
    return g


def box(x, y, w, h, r):
    c.new_sub_path()
    for cx, cy, a in ((x + w - r, y + r, -90), (x + w - r, y + h - r, 0), (x + r, y + h - r, 90), (x + r, y + r, 180)):
        c.arc(cx, cy, r, math.radians(a), math.radians(a + 90))
    c.close_path()


def paint(fill, edge=None, width=2):
    c.set_source(fill) if isinstance(fill, cairo.Pattern) else c.set_source_rgb(*fill)
    c.fill_preserve()
    if edge:
        c.set_source_rgb(*edge)
        c.set_line_width(width)
        c.stroke()
    c.new_path()


def text(t, x, y, size, colour, face=None, align=0.0):
    c.select_font_face(face or TEXT, cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_NORMAL)
    c.set_font_size(size)
    c.set_source_rgb(*colour)
    c.move_to(x - c.text_extents(t)[4] * align, y)
    c.show_text(t)


# Behind: a tunnel, as in the game.
c.set_source(grey((.03, .06, .07), (.01, .02, .03), 0, H))
c.paint()
for i in range(9):
    k = 1.45 ** i * 46
    c.rectangle(W / 2 - k * 1.78, 385 - k, k * 3.56, 2 * k)
    c.set_source_rgba(.10, .42, .38, .05 + .018 * i)
    c.set_line_width(2)
    c.stroke()

text('CONTROLS', W / 2, 78, 54, PALE, HEAD, .5)

X, Y = W / 2, 385          # the pad's middle
# Triggers and shoulders stand behind the body.
for side in (-1, 1):
    box(X + side * 172 - 52, Y - 211, 104, 74, 24)
    paint(AMBER if side > 0 else grey((.36, .41, .42), (.20, .24, .25), Y - 205, Y - 130), (.05, .07, .08), 3)
    box(X + side * 165 - 84, Y - 162, 168, 52, 20)
    paint(AMBER if side > 0 else grey((.46, .51, .52), (.28, .32, .33), Y - 156, Y - 110), (.05, .07, .08), 3)
text('LT', X - 172, Y - 175, 24, PALE, HEAD, .5)
text('RT', X + 172, Y - 175, 24, (.1, .06, .02), HEAD, .5)
text('LB', X - 165, Y - 135, 20, PALE, HEAD, .5)
text('RB', X + 165, Y - 135, 20, (.1, .06, .02), HEAD, .5)

c.new_path()
c.move_to(X - 150, Y - 128)
c.curve_to(X - 90, Y - 142, X + 90, Y - 142, X + 150, Y - 128)
c.curve_to(X + 230, Y - 118, X + 262, Y - 60, X + 288, Y + 60)
c.curve_to(X + 306, Y + 150, X + 300, Y + 206, X + 258, Y + 210)
c.curve_to(X + 212, Y + 212, X + 176, Y + 128, X + 130, Y + 112)
c.curve_to(X + 60, Y + 98, X - 60, Y + 98, X - 130, Y + 112)
c.curve_to(X - 176, Y + 128, X - 212, Y + 212, X - 258, Y + 210)
c.curve_to(X - 300, Y + 206, X - 306, Y + 150, X - 288, Y + 60)
c.curve_to(X - 262, Y - 60, X - 230, Y - 118, X - 150, Y - 128)
c.close_path()
paint(grey((.80, .84, .83), (.50, .55, .55), Y - 140, Y + 210), (.05, .07, .08), 4)


def stick(x, y):
    c.arc(x, y, 50, 0, 7)
    paint(grey((.42, .46, .46), (.62, .67, .66), y - 50, y + 50), (.30, .34, .34), 2)
    c.arc(x, y, 38, 0, 7)
    paint(grey((.30, .34, .35), (.10, .12, .13), y - 38, y + 38), (.04, .05, .06), 3)
    c.arc(x, y, 26, 0, 7)
    paint(grey((.12, .15, .16), (.24, .28, .29), y - 26, y + 26))
    for a in range(4):
        c.save()
        c.translate(x, y)
        c.rotate(a * math.pi / 2)
        c.move_to(0, -21)
        c.line_to(6, -13)
        c.line_to(-6, -13)
        c.close_path()
        paint(AMBER)
        c.restore()


LS, RS, DP, FACE = (X - 172, Y - 42), (X + 78, Y + 42), (X - 84, Y + 42), (X + 174, Y - 42)
stick(*LS)
stick(*RS)

c.arc(*DP, 46, 0, 7)
paint(grey((.62, .67, .66), (.46, .50, .50), Y, Y + 90), (.36, .40, .40), 2)
x, y = DP
c.new_path()
for px, py in ((-13, -38), (13, -38), (13, -13), (38, -13), (38, 13), (13, 13), (13, 38), (-13, 38), (-13, 13), (-38, 13), (-38, -13), (-13, -13)):
    c.line_to(x + px, y + py)
c.close_path()
paint(grey((.30, .34, .35), (.12, .14, .15), y - 38, y + 38), (.04, .05, .06), 3)

BUTTONS = {'Y': (0, -41, (.93, .74, .16)), 'B': (41, 0, (.82, .22, .17)), 'A': (0, 41, (.35, .70, .25)), 'X': (-41, 0, (.20, .46, .80))}
for name, (dx, dy, colour) in BUTTONS.items():
    c.new_path()
    c.arc(FACE[0] + dx, FACE[1] + dy, 22, 0, 7)
    paint(colour, (.05, .07, .08), 3)
    text(name, FACE[0] + dx, FACE[1] + dy + 9, 24, (1, 1, 1), HEAD, .5)

for side, name in ((-1, 'BACK'), (1, 'START')):
    box(X + side * 48 - 19, Y - 53, 38, 20, 10)
    paint((.25, .29, .30), (.05, .07, .08), 2)


def label(name, what, side, y, path, more=None):
    """Name and action at the side, with a line to the button through the points of path."""
    x = X + side * 356
    align = 1.0 if side < 0 else 0.0
    c.new_path()
    c.move_to(x - side * 12, y)
    for p in path:
        c.line_to(*p)
    c.set_line_join(cairo.LINE_JOIN_ROUND)
    for width, colour in ((6, (.02, .03, .04)), (2.5, AMBER)):
        c.set_source_rgb(*colour)
        c.set_line_width(width)
        c.stroke_preserve()
    c.new_path()
    c.arc(*path[-1], 5, 0, 7)
    paint(AMBER, (.02, .03, .04), 2)
    text(name, x, y - 13, 19, AMBER, TEXT, align)
    text(what, x, y + 17, 31, PALE, TEXT, align)
    for i, line in enumerate((more or '').split('|')):
        text(line, x, y + 43 + 26 * i, 21, DIM, TEXT, align)


label('LT', 'Fire missile', -1, 196, [(X - 218, 196)])
label('LB', 'Drop mine', -1, 268, [(X - 262, 268), (X - 243, Y - 133)])
label('LEFT STICK', 'Move', -1, 352, [(X - 217, LS[1] + 9)], 'up / down: forward, back|left / right: slide')
label('D-PAD', 'Weapons', -1, 468, [(X - 250, 468), (DP[0] - 32, DP[1] + 6)], 'left / right: gun|up / down: missile')
label('RT', 'Shoot', 1, 196, [(X + 218, 196)])
label('RB', 'Nitro', 1, 268, [(X + 262, 268), (X + 243, Y - 133)])
label('Y  /  B', 'Roll left / right', 1, 340, [(X + 262, 340), (FACE[0] + 60, FACE[1])])
label('X  /  A', 'Forward / back', 1, 428, [(X + 262, 428), (FACE[0] + 12, FACE[1] + 58)])
label('RIGHT STICK', 'Look and turn', 1, 516, [(X + 262, 516), (X + 130, 516), (RS[0] + 20, RS[1] + 38)], 'up, down, left, right')
c.new_path()
c.move_to(X + 48, Y - 53)
c.line_to(X + 48, 210)
c.set_line_width(2.5)
c.set_source_rgb(*AMBER)
c.stroke()
text('START', X + 48, 176, 19, AMBER, TEXT, .5)
text('Menu', X + 48, 203, 27, PALE, TEXT, .5)
text('Press any button to go back', W / 2, 676, 24, DIM, TEXT, .5)
s.write_to_png(sys.argv[1])
