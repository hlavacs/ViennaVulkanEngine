#!/usr/bin/env python3
"""Writes the arrow heads of this folder as glTF 2.0 files with their data inside (no .bin file).

Every head has the same place and size, so one can be swapped for another:
  - it points along +Y, the tip is at (0, 1, 0)
  - the shaft of the arrow ends at the origin, in the middle of the base of the head
  - the swept heads reach back behind the origin, to y = -0.25
  - one node "ArrowHead", one mesh with positions and normals, one material

Run it in this folder after a change:  python make_arrow_heads.py
Needs only Python 3.
"""
import base64
import json
import math
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
COLOUR = [0.90, 0.45, 0.12, 1.0]  # orange, seen on light and on dark backgrounds
INSIDE = (0.0, 0.3, 0.0)          # a point inside every head, to tell the outer side of a face


def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def unit(a):
    length = math.sqrt(dot(a, a))
    return (a[0] / length, a[1] / length, a[2] / length)


class Mesh:
    """Triangles with their own corners. A face is turned so that its front looks away from INSIDE."""

    def __init__(self):
        self.positions, self.normals, self.indices = [], [], []

    def triangle(self, a, b, c, normals=None):
        """normals: one per corner for a round surface. Without them the face is flat."""
        face = cross(sub(b, a), sub(c, a))
        centre = ((a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3, (a[2] + b[2] + c[2]) / 3)
        if dot(face, sub(centre, INSIDE)) < 0:  # counter-clockwise seen from outside, as glTF wants it
            b, c, face = c, b, (-face[0], -face[1], -face[2])
            if normals:
                normals = (normals[0], normals[2], normals[1])
        if not normals:
            normals = (unit(face),) * 3
        for corner, normal in zip((a, b, c), normals):
            self.indices.append(len(self.positions))
            self.positions.append(corner)
            self.normals.append(unit(normal) if dot(normal, face) > 0 else unit((-normal[0], -normal[1], -normal[2])))

    def quad(self, a, b, c, d):
        self.triangle(a, b, c)
        self.triangle(a, c, d)


def cone(radius, base_y, back_y=None, sides=32):
    """A round cone with its tip at y = 1 and its rim at base_y. back_y: the rim is swept back and the
    back is hollow, a cone that ends at (0, back_y, 0). Without it the back is a flat disc."""
    mesh = Mesh()
    tip, slope = (0.0, 1.0, 0.0), radius / (1.0 - base_y)
    for i in range(sides):
        a0, a1 = 2 * math.pi * i / sides, 2 * math.pi * (i + 1) / sides
        am = (a0 + a1) / 2
        p0, p1 = (radius * math.cos(a0), base_y, radius * math.sin(a0)), (radius * math.cos(a1), base_y, radius * math.sin(a1))
        side = lambda a: (math.cos(a), slope, math.sin(a))  # the normal of the side at an angle
        mesh.triangle(p0, tip, p1, (side(a0), side(am), side(a1)))
        if back_y is None:
            mesh.triangle(p0, p1, (0.0, base_y, 0.0))
        else:
            back = lambda a: (-math.cos(a) * (back_y - base_y), -radius, -math.sin(a) * (back_y - base_y))
            mesh.triangle(p0, p1, (0.0, back_y, 0.0), (back(a0), back(a1), back(am)))
    return mesh


def pyramid(half):
    mesh = Mesh()
    corners = [(half, 0.0, half), (-half, 0.0, half), (-half, 0.0, -half), (half, 0.0, -half)]
    for i in range(4):
        mesh.triangle(corners[i], corners[(i + 1) % 4], (0.0, 1.0, 0.0))
    mesh.quad(*corners)
    return mesh


def flat(outline, thickness):
    """A flat head: an outline in the plane z = 0, as a fan around its first point, with a thickness."""
    mesh = Mesh()
    z = thickness / 2
    for i in range(1, len(outline) - 1):
        for side in (z, -z):
            mesh.triangle(*((x, y, side) for x, y in (outline[0], outline[i], outline[i + 1])))
    for i in range(len(outline)):
        (x0, y0), (x1, y1) = outline[i], outline[(i + 1) % len(outline)]
        mesh.quad((x0, y0, z), (x1, y1, z), (x1, y1, -z), (x0, y0, -z))
    return mesh


def write(name, title, mesh):
    data = b"".join(struct.pack("<3f", *p) for p in mesh.positions) + b"".join(struct.pack("<3f", *n) for n in mesh.normals) + struct.pack(f"<{len(mesh.indices)}I", *mesh.indices)
    count, size = len(mesh.positions), 12 * len(mesh.positions)
    gltf = {
        "asset": {"version": "2.0", "generator": "VVE assets/arrows/make_arrow_heads.py"},
        "scene": 0,
        "scenes": [{"name": title, "nodes": [0]}],
        "nodes": [{"name": "ArrowHead", "mesh": 0}],
        "meshes": [{"name": title + "Mesh", "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}, "indices": 2, "material": 0}]}],
        "materials": [{"name": "ArrowHead", "pbrMetallicRoughness": {"baseColorFactor": COLOUR, "metallicFactor": 0.0, "roughnessFactor": 0.6}}],
        "buffers": [{"uri": "data:application/octet-stream;base64," + base64.b64encode(data).decode("ascii"), "byteLength": len(data)}],
        "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": size, "target": 34962},
            {"buffer": 0, "byteOffset": size, "byteLength": size, "target": 34962},
            {"buffer": 0, "byteOffset": 2 * size, "byteLength": 4 * len(mesh.indices), "target": 34963},
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": count, "type": "VEC3",
             "min": [round(min(p[i] for p in mesh.positions), 6) for i in range(3)], "max": [round(max(p[i] for p in mesh.positions), 6) for i in range(3)]},
            {"bufferView": 1, "componentType": 5126, "count": count, "type": "VEC3"},
            {"bufferView": 2, "componentType": 5125, "count": len(mesh.indices), "type": "SCALAR"},
        ],
    }
    (HERE / f"arrow_head_{name}.gltf").write_text(json.dumps(gltf, indent=1) + "\n", encoding="ascii")
    print(f"arrow_head_{name}.gltf: {len(mesh.indices) // 3} triangles")


def main():
    write("cone", "ArrowHeadCone", cone(0.30, 0.0))
    write("cone_swept", "ArrowHeadConeSwept", cone(0.35, -0.25, 0.0))
    write("pyramid", "ArrowHeadPyramid", pyramid(0.30))
    write("flat", "ArrowHeadFlat", flat([(0.0, 1.0), (0.35, 0.0), (-0.35, 0.0)], 0.08))
    write("flat_swept", "ArrowHeadFlatSwept", flat([(0.0, 1.0), (0.40, -0.25), (0.0, 0.0), (-0.40, -0.25)], 0.08))


if __name__ == "__main__":
    main()
