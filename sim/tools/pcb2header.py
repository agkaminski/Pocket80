#!/usr/bin/env python3
"""Convert the top side of the KiCad board to a C++ header with vector data.

Usage: tools/pcb2header.py ../kicad/pocket80.kicad_pcb > app/pcb_data.h
"""

import math
import re
import sys

TOKEN = re.compile(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()]+')


def parse(text):
    stack = [[]]
    for match in TOKEN.finditer(text):
        token = match.group()
        if token == "(":
            stack.append([])
        elif token == ")":
            node = stack.pop()
            stack[-1].append(node)
        elif token[0] == '"':
            stack[-1].append(token[1:-1].replace('\\"', '"'))
        else:
            stack[-1].append(token)
    return stack[0][0]


def nodes(node, name):
    return [x for x in node if isinstance(x, list) and x and x[0] == name]


def value(node, name, default=None):
    found = nodes(node, name)
    return found[0][1] if found else default


def floats(node, name):
    return [float(x) for x in nodes(node, name)[0][1:] if re.match(r"^-?[\d.]+$", x)]


def on_layer(node, layer):
    names = [n for l in nodes(node, "layer") + nodes(node, "layers") for n in l[1:]]
    return layer in names or ("*" + layer[1:]) in names


class Placement:
    def __init__(self, node):
        at = floats(node, "at") + [0]
        self.x, self.y, self.angle = at[0], at[1], at[2]
        self.cos = math.cos(math.radians(self.angle))
        self.sin = math.sin(math.radians(self.angle))

    def __call__(self, x, y):
        return self.x + x * self.cos + y * self.sin, self.y - x * self.sin + y * self.cos


def fmt(*args):
    return "{ " + ", ".join(("%.3f" % a).rstrip("0").rstrip(".") + ("f" if "." in ("%.3f" % a).rstrip("0").rstrip(".") else "")
                            if isinstance(a, float) else str(a) for a in args) + " }"


def cstr(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main():
    pcb = parse(open(sys.argv[1], encoding="utf-8").read())
    silk = "F.SilkS"
    tracks, vias, pads, lines, polys, texts, parts = [], [], [], [], [], [], []

    def add_text(text, x, y, angle, node):
        font = nodes(nodes(node, "effects")[0], "font")[0]
        size = floats(font, "size")
        thickness = float(value(font, "thickness", size[0] * 0.15))
        justify = [w for j in nodes(nodes(node, "effects")[0], "justify") for w in j[1:]]
        align = -1 if "left" in justify else 1 if "right" in justify else 0
        vertical = int(abs(angle) % 180 == 90)
        texts.append(fmt(cstr(text), x, y, size[0], thickness, vertical, align))

    for seg in nodes(pcb, "segment"):
        if on_layer(seg, "F.Cu"):
            tracks.append(fmt(*floats(seg, "start"), *floats(seg, "end"), float(value(seg, "width"))))
    for via in nodes(pcb, "via"):
        vias.append(fmt(*floats(via, "at"), float(value(via, "size"))))
    for text in nodes(pcb, "gr_text"):
        if on_layer(text, silk):
            at = floats(text, "at") + [0]
            add_text(text[1], at[0], at[1], at[2], text)
    for line in nodes(pcb, "gr_line"):
        if on_layer(line, silk):
            stroke = nodes(line, "stroke")[0]
            lines.append(fmt(*floats(line, "start"), *floats(line, "end"), float(value(stroke, "width"))))
    for poly in nodes(pcb, "gr_poly"):
        if on_layer(poly, silk):
            polys.append([(float(p[1]), float(p[2])) for p in nodes(nodes(poly, "pts")[0], "xy")])
    for circle in nodes(pcb, "gr_circle"):
        if on_layer(circle, silk):
            (cx, cy), (ex, ey) = floats(circle, "center"), floats(circle, "end")
            r = math.hypot(ex - cx, ey - cy)
            polys.append([(cx + r * math.cos(a * math.pi / 16), cy + r * math.sin(a * math.pi / 16)) for a in range(32)])

    for foot in nodes(pcb, "footprint"):
        place = Placement(foot)
        props = {p[1]: p for p in nodes(foot, "property")}
        ref = props["Reference"][2]

        for prop in props.values():
            if on_layer(prop, silk) and value(prop, "hide") != "yes" and prop[2] not in ("", "~"):
                at = floats(prop, "at") + [0]
                add_text(prop[2], *place(at[0], at[1]), at[2], prop)
        for line in nodes(foot, "fp_line"):
            if on_layer(line, silk):
                width = float(value(nodes(line, "stroke")[0], "width"))
                lines.append(fmt(*place(*floats(line, "start")), *place(*floats(line, "end")), width))
        for rect in nodes(foot, "fp_rect"):
            if on_layer(rect, silk):
                width = float(value(nodes(rect, "stroke")[0], "width"))
                (x1, y1), (x2, y2) = floats(rect, "start"), floats(rect, "end")
                for a, b in (((x1, y1), (x2, y1)), ((x2, y1), (x2, y2)), ((x2, y2), (x1, y2)), ((x1, y2), (x1, y1))):
                    lines.append(fmt(*place(*a), *place(*b), width))
        for poly in nodes(foot, "fp_poly"):
            if on_layer(poly, silk):
                polys.append([place(float(p[1]), float(p[2])) for p in nodes(nodes(poly, "pts")[0], "xy")])
        for pad in nodes(foot, "pad"):
            if not on_layer(pad, "F.Cu"):
                continue
            at = floats(pad, "at") + [0]
            size = floats(pad, "size")
            drill = [float(x) for d in nodes(pad, "drill") for x in d[1:] if re.match(r"^[\d.]+$", x)]
            # Pad angle in the file already includes the footprint rotation
            if abs(at[2]) % 180 == 90:
                size.reverse()
            pads.append(fmt(*place(at[0], at[1]), *size, min(drill) if drill else 0.0, int(pad[3] in ("circle", "oval"))))
        if value(foot, "layer") == "F.Cu" and not ref.startswith("REF"):
            parts.append(fmt(cstr(ref), place.x, place.y, int(place.angle) % 360))

    arcs = nodes(pcb, "gr_line") + nodes(pcb, "gr_arc")
    edge = [floats(a, k) for a in arcs if on_layer(a, "Edge.Cuts") for k in ("start", "end")]
    xs, ys = [p[0] for p in edge], [p[1] for p in edge]

    out = ["/* Generated by tools/pcb2header.py from kicad/pocket80.kicad_pcb, do not edit */", "",
           "#ifndef SIM_PCB_DATA_H_", "#define SIM_PCB_DATA_H_", "", "/* All dimensions in mm, Y axis points down */",
           "namespace pcb {", "",
           "struct Track { float x1, y1, x2, y2, width; };",
           "struct Via { float x, y, size; };",
           "struct Pad { float x, y, w, h, drill; int round; };",
           "struct Text { const char *text; float x, y, size, thickness; int vertical, align; };",
           "struct Point { float x, y; };",
           "struct Poly { int first, count; };",
           "struct Part { const char *ref; float x, y; int angle; };", ""]
    for name, val in (("kLeft", min(xs)), ("kTop", min(ys)), ("kRight", max(xs)), ("kBottom", max(ys))):
        out.append("constexpr float %s = %.3ff;" % (name, val))

    def table(kind, name, rows):
        out.extend(["", "constexpr %s %s[] = {" % (kind, name)] + ["\t%s," % r for r in rows] + ["};"])

    table("Track", "tracks", tracks)
    table("Via", "vias", vias)
    table("Pad", "pads", pads)
    table("Track", "silk_lines", lines)
    points, index = [], []
    for poly in polys:
        if poly[0] == poly[-1]:
            poly = poly[:-1]
        index.append(fmt(len(points), len(poly)))
        points += [fmt(*p) for p in poly]
    table("Point", "silk_points", points)
    table("Poly", "silk_polys", index)
    table("Text", "silk_texts", texts)
    table("Part", "parts", sorted(parts))
    out += ["", "}", "", "#endif"]
    print("\n".join(out))


main()
