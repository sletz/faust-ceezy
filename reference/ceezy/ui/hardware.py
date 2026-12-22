"""Builds the hardware of the CZ-101 of ceezy.yui: the parts it is made of, and its paint.

Writes, into the folder hardware next to this file, a model for each kind of part and the
maps of the paint of each lettered face. ceezy.yui places the parts, and binds what moves or
lights up by the names they are given here.

    blender --background --python examples/cmajor/ui/hardware.py

Lengths are millimeters: x to the right, y to the back of the instrument and z up. A part is
modeled around where ceezy.yui puts it, and exported in meters.
"""

import math
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix

folder = Path(__file__).resolve().parent / "hardware"

MM = 0.001


def linear(color):
    """A '#rrggbb' color as the linear red, green, blue and alpha of a material."""
    channels = [int(color[i:i + 2], 16) / 255.0 for i in (1, 3, 5)]
    return [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in channels] + [1.0]


def material(name, color, roughness=0.5, coat=0.0, coat_roughness=0.1, specular=0.5, alpha=1.0):
    result = bpy.data.materials.new(name)
    shader = result.node_tree.nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = linear(color)
    shader.inputs["Metallic"].default_value = 0.0
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Coat Weight"].default_value = coat
    shader.inputs["Coat Roughness"].default_value = coat_roughness
    shader.inputs["Specular IOR Level"].default_value = specular
    shader.inputs["Alpha"].default_value = alpha
    if alpha < 1.0:
        result.surface_render_method = "BLENDED"
    return result


def circle(radius, z, segments, flutes=0, depth=0.0):
    """A ring of a lathed part. Flutes leave a ridge at the back, under the index."""
    points = []
    for j in range(segments):
        angle = 2 * math.pi * j / segments
        r = radius
        if flutes:
            r -= depth * (0.5 + 0.5 * math.cos(flutes * (angle - math.pi / 2) + math.pi))
        points.append((r * math.cos(angle), r * math.sin(angle), z))
    return points


def rounded_rect(w, d, radius, z, corner=2):
    points = []
    for sx, sy, start in ((1, -1, -90), (1, 1, 0), (-1, 1, 90), (-1, -1, 180)):
        ox, oy = sx * (w / 2 - radius), sy * (d / 2 - radius)
        for k in range(corner + 1):
            angle = math.radians(start + 90 * k / corner)
            points.append((ox + radius * math.cos(angle), oy + radius * math.sin(angle), z))
    return points


def inset(outline, distance, z):
    """An outline of right angles, counter-clockwise seen from above, moved in by a distance."""
    points = []
    for i, (x, y) in enumerate(outline):
        px, py = outline[i - 1]
        nx, ny = outline[(i + 1) % len(outline)]
        a, b = math.hypot(x - px, y - py), math.hypot(nx - x, ny - y)
        points.append((x - distance * ((y - py) / a + (ny - y) / b), y + distance * ((x - px) / a + (nx - x) / b), z))
    return points


class Shape:
    """The faces of a mesh, in millimeters."""

    def __init__(self):
        self.bm = bmesh.new()
        self.materials = []

    def join(self, points, material):
        if material not in self.materials:
            self.materials.append(material)

        face = self.bm.faces.new([self.bm.verts.new(point) for point in points])
        face.material_index = self.materials.index(material)
        face.smooth = True

    def loft(self, rings, material, top=False, bottom=False, at=(0, 0, 0)):
        """Joins rings of as many points each, counter-clockwise seen from where they go to, into a skin."""
        rings = [[(x + at[0], y + at[1], z + at[2]) for x, y, z in ring] for ring in rings]

        for lower, upper in zip(rings, rings[1:]):
            for j in range(len(lower)):
                k = (j + 1) % len(lower)
                self.join([lower[j], lower[k], upper[k], upper[j]], material)

        if top:
            self.join(rings[-1], material)
        if bottom:
            self.join(rings[0][::-1], material)

    def molded(self, outline, height, fillet, material, at=(0, 0, 0), steps=2, bottom=False):
        """A part standing on z = 0 with its top edge rounded. `outline (inset, z)` is a ring of it."""
        rings = [outline(0.0, 0.0), outline(0.0, height - fillet)]
        for angle in (math.pi / 2 * step / steps for step in range(1, steps + 1)):
            rings.append(outline(fillet * (1 - math.cos(angle)), height - fillet + fillet * math.sin(angle)))

        # A narrow ring keeps the top flat: its normals stay those of the top
        rings.append(outline(fillet + 0.2, height))
        self.loft(rings, material, top=True, bottom=bottom, at=at)

    def lathe(self, profile, segments, material, flutes=0, depth=0.0, **options):
        """Turns a profile of (radius, z) or (radius, z, True) for a fluted point around z."""
        rings = [circle(p[0], p[1], segments, flutes if len(p) > 2 else 0, depth) for p in profile]
        self.loft(rings, material, **options)

    def box(self, x0, y0, z0, x1, y1, z1, material):
        rings = [[(x1, y0, z), (x1, y1, z), (x0, y1, z), (x0, y0, z)] for z in (z0, z1)]
        self.loft(rings, material, top=True)

    def ribbon(self, profile, width, material, lift=0.06):
        """A stripe laid over a lathed profile, at the back: the index of a knob."""
        rows = []
        for i, (r, z, *_) in enumerate(profile):
            a, b = profile[max(i - 1, 0)], profile[min(i + 1, len(profile) - 1)]
            length = math.hypot(b[1] - a[1], a[0] - b[0])
            y, zz = r + (b[1] - a[1]) / length * lift, z + (a[0] - b[0]) / length * lift
            rows.append(((width / 2, y, zz), (-width / 2, y, zz)))

        for (r0, l0), (r1, l1) in zip(rows, rows[1:]):
            self.join([r0, l0, l1, r1], material)

    def mesh(self, name, sharp=50.0):
        bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=1e-4)
        bmesh.ops.transform(self.bm, matrix=Matrix.Scale(MM, 4), verts=self.bm.verts)

        mesh = bpy.data.meshes.new(name)
        self.bm.to_mesh(mesh)
        self.bm.free()
        for used in self.materials:
            mesh.materials.append(used)

        mesh.set_sharp_from_angle(angle=math.radians(sharp))
        return mesh


def export(name, parts):
    """Writes the model of a kind of part: its named pieces, each a shape and where it is."""
    for part, (shape, location) in parts.items():
        thing = bpy.data.objects.new(part, shape.mesh(part))
        thing.location = [MM * axis for axis in location]
        bpy.context.scene.collection.objects.link(thing)

    bpy.ops.export_scene.gltf(filepath=str(folder / (name + ".glb")), export_format="GLB", export_yup=True,
                              export_apply=False, export_cameras=False, export_lights=False, export_animations=False,
                              export_skins=False, export_morph=False, export_extras=False)

    triangles = sum(len(polygon.vertices) - 2 for thing in bpy.context.scene.objects for polygon in thing.data.polygons)
    print("%s: %d triangles" % (name, triangles))
    bpy.ops.wm.read_factory_settings(use_empty=True)


# ==================================================================================================

def key():
    """A button of the panel: its cap in the gap of the panel around it, and its lamp behind it.
    ceezy.yui gives the cap its color and the lamp its light."""
    plastic = material("Plastic", "#222428", roughness=0.42)
    gap = material("Gap", "#030304", roughness=1.0, specular=0.0)
    lens = material("Lens", "#260705", roughness=0.15, coat=1.0)

    cap = Shape()
    cap.molded(lambda i, z: rounded_rect(12.0 - 2 * i, 7.0 - 2 * i, max(0.8 - i, 0.1), z), 3.4, 0.55, plastic, at=(0, -3.5, 0))

    well = Shape()
    well.join(rounded_rect(13.0, 8.0, 1.2, 0.14), gap)

    lamp = Shape()
    lamp.molded(lambda i, z: rounded_rect(3.0 - 2 * i, 1.5 - 2 * i, max(0.45 - i, 0.05), z, corner=1), 0.9, 0.35, lens, steps=1)

    export("key", {"Cap": (cap, (0, 0, 0)), "Well": (well, (0, -3.5, 0)), "Lamp": (lamp, (0, 3.45, 0))})


def naturals():
    """The naturals of the keyboard, hinged at the back: each kind is cut for the sharps beside it."""
    half, length, height = 9.6, 86.0, 14.0
    cut, tail = 3.9, 52.8

    for name, left, right in (("natural", False, False), ("natural-c", False, True), ("natural-d", True, True), ("natural-e", True, False)):
        ivory = material("Ivory", "#e8e4d8", roughness=0.16, coat=0.6, coat_roughness=0.08)
        outline = [(-half, -length), (half, -length), (half, -tail)]
        outline += [(cut, -tail), (cut, 0.0)] if right else [(half, 0.0)]
        outline += [(-cut, 0.0), (-cut, -tail), (-half, -tail)] if left else [(-half, 0.0)]
        outline = [point for i, point in enumerate(outline) if point != outline[i - 1]]

        shape = Shape()
        shape.molded(lambda i, z: inset(outline, i, z), height, 0.7, ivory)
        export(name, {"Key": (shape, (0, 0, 0))})


def sharp():
    """A sharp: narrower at its top, which slopes down to its front."""
    ebony = material("Ebony", "#111113", roughness=0.2, coat=0.6, coat_roughness=0.08)
    height = 22.0

    def outline(i, z):
        w, front = 5.6 - 0.8 * z / height - i, -52.0 + 6.5 * z / height + i
        return [(-w, front, z), (w, front, z), (w, -i, z), (-w, -i, z)]

    shape = Shape()
    shape.molded(outline, height, 1.1, ebony)
    export("sharp", {"Key": (shape, (0, 0, 0))})


def knob():
    """A knob of the eighties, of the plastic of the dark keys: a straight grip with a fine knurl
    over a thin flange, and a flat top set into it. Its index, at the back, runs across the top
    and down the grip."""
    plastic = material("Plastic", "#222428", roughness=0.42)
    index = material("Index", "#e9e3cf", roughness=0.55)
    grip = [(7.9, 0), (7.9, 0.8), (7.5, 1.1), (6.9, 1.2), (6.8, 1.5, True), (6.4, 10.6, True), (6.2, 11.0), (5.7, 11.4),
            (5.4, 11.4), (5.2, 11.1)]

    shape = Shape()
    shape.lathe(grip, 64, plastic, flutes=32, depth=0.35, top=True, bottom=True)
    shape.ribbon(grip[4:] + [(1.2, 11.1)], 1.2, index)
    export("knob", {"Knob": (shape, (0, 0, 0))})


def fader():
    """The cap of a slider: a ridge across it is what is pushed."""
    cream = material("Cream", "#d1c8b0", roughness=0.42)
    index = material("Index", "#2a2b2e", roughness=0.6)

    shape = Shape()
    shape.molded(lambda i, z: rounded_rect(11.0 - 2 * i, 6.0 - 2 * i, max(0.9 - i, 0.1), z), 5.2, 0.7, cream, at=(0, -3.0, 0))
    shape.molded(lambda i, z: rounded_rect(9.4 - 2 * i, 1.9 - 2 * i, max(0.6 - i, 0.05), z), 2.0, 0.5, cream, at=(0, -3.0, 5.0))
    shape.box(-3.6, -3.2, 7.0, 3.6, -2.8, 7.04, index)
    export("fader", {"Cap": (shape, (0, 0, 0))})


def wheel():
    """The pitch bend wheel, turning around x: ribbed, with a mark at its top."""
    rubber = material("Rubber", "#1b1c1f", roughness=0.7)
    index = material("Index", "#cfccc2", roughness=0.6)
    profile = [(-6.5, 22.0), (-6.5, 25.6), (-5.9, 26.6, True), (-4.6, 27.0, True), (4.6, 27.0, True), (5.9, 26.6, True),
               (6.5, 25.6), (6.5, 22.0)]

    shape = Shape()
    shape.loft([[(x, y, z) for y, z, x in circle(p[1], p[0], 120, 60 if len(p) > 2 else 0, 0.7)] for p in profile], rubber,
               top=True, bottom=True)
    shape.box(-4.2, -0.45, 26.9, 4.2, 0.45, 27.12, index)
    export("wheel", {"Wheel": (shape, (0, 0, 0))})


# ==================================================================================================
# The paint of the shell, on the faces that are lettered: it is a metallic paint, a little worn

PIXELS_PER_MM = 4

# The lettered faces, with their width and their depth in millimeters
FACES = {"panel": (592, 106), "frame": (75, 107), "cheek": (39, 92)}


def box_blur(image, radius):
    """Blurs by averaging squares, twice, which is close to a soft round blur."""
    for _ in range(2):
        for axis in (0, 1):
            padded = np.concatenate((np.repeat(image.take([0], axis), radius + 1, axis), image,
                                     np.repeat(image.take([-1], axis), radius, axis)), axis)
            summed = np.cumsum(padded, axis, dtype=np.float32)
            size = image.shape[axis]
            image = (summed.take(range(2 * radius + 1, 2 * radius + 1 + size), axis)
                     - summed.take(range(0, size), axis)) / (2 * radius + 1)
    return image


def stretch(grid, height, width):
    """A coarse grid of values, smoothly enlarged."""
    ys = np.linspace(0, grid.shape[0] - 1.001, height, dtype=np.float32)
    xs = np.linspace(0, grid.shape[1] - 1.001, width, dtype=np.float32)
    y0, x0 = ys.astype(np.int32), xs.astype(np.int32)
    fy, fx = (ys - y0)[:, None], (xs - x0)[None, :]
    fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
    top = grid[y0][:, x0] * (1 - fx) + grid[y0][:, x0 + 1] * fx
    low = grid[y0 + 1][:, x0] * (1 - fx) + grid[y0 + 1][:, x0 + 1] * fx
    return top * (1 - fy) + low * fy


def clouds(random, height, width, cells, falloff=0.55, squash=1.0):
    """Noise from 0 to 1 made of layers, the largest features `cells` pixels across and the smallest 8."""
    result = np.zeros((height, width), np.float32)
    weight, total = 1.0, 0.0
    while cells >= 8:
        grid = random.random((int(height / (cells * squash)) + 3, int(width / cells) + 3), dtype=np.float32)
        result += weight * stretch(grid, height, width)
        total += weight
        weight *= falloff
        cells /= 2
    return result / total


def save(name, pixels):
    """Writes rows of pixels, the top one first, as a PNG."""
    height, width, _ = pixels.shape
    image = bpy.data.images.new(name, width, height)
    rgba = np.ones((height, width, 4), np.float32)
    rgba[:, :, :3] = pixels
    image.pixels.foreach_set(rgba[::-1].ravel())
    image.filepath_raw = str(folder / name)
    image.file_format = "PNG"
    image.save()
    bpy.data.images.remove(image)


def paint(face, w, d, seed):
    """The maps of a face: <face>-surface.png holds its occlusion, its roughness and how metallic
    it is in red, green and blue, and <face>-normal.png what marked it."""
    random = np.random.default_rng(seed)
    scale = PIXELS_PER_MM
    width, height = w * scale, d * scale
    xs = (np.arange(width, dtype=np.float32) + 0.5) / scale
    ys = ((np.arange(height, dtype=np.float32) + 0.5) / scale)[:, None]
    edge = np.minimum(np.minimum(xs, w - xs), np.minimum(ys, d - ys))

    def noise(size, falloff=0.55, squash=1.0):
        """Noise whose largest features are `size` millimeters across."""
        return clouds(random, height, width, size * scale, falloff, squash)

    def strokes(count, length, wander):
        """Thin marks, each as strong as it was pressed."""
        marks = np.zeros((height, width), np.float32)
        for _ in range(count):
            steps = int(random.uniform(*length) * scale * 1.5)
            direction = random.uniform(0, math.pi) + random.normal(0.0, wander) / scale * np.arange(steps)
            px = (random.uniform(0, width) + np.cumsum(np.cos(direction)) / 1.5).astype(np.int32)
            py = (random.uniform(0, height) + np.cumsum(np.sin(direction)) / 1.5).astype(np.int32)
            taper = np.clip(np.sin(np.pi * np.arange(steps) / max(steps - 1, 1)), 0.0, 1.0) ** 0.5 * random.uniform(0.3, 1.0)
            keep = (px >= 0) & (px < width) & (py >= 0) & (py < height)
            np.maximum.at(marks, (py[keep], px[keep]), taper[keep].astype(np.float32))
        return marks

    area = w * d / 1000.0
    scuffs = strokes(int(1.2 * area), (2.0, 20.0), 0.004)
    scratches = strokes(int(0.06 * area) + 1, (10.0, 50.0), 0.001)

    # Dust: specks that gather along the edges and in the corners
    dust = (random.random((height, width), dtype=np.float32) > 0.9997 - 0.002 * np.exp(-edge / 2.0)).astype(np.float32)
    dust = np.clip(box_blur(dust, 1) * 5.0, 0.0, 1.0)

    # Where it was wiped and where hands polished it, it shines unevenly
    sheen = 0.65 * (noise(90.0) - 0.5) + 0.2 * (noise(14.0) - 0.5) + 0.15 * (noise(30.0, 0.5, squash=0.12) - 0.5)
    roughness = 0.46 + 0.24 * sheen + 0.07 * scuffs + 0.06 * scratches + 0.12 * dust + 0.12 * np.exp(-edge / 1.5)
    occlusion = 1.0 - 0.35 * np.exp(-edge / 1.2)
    metallic = np.full_like(roughness, 0.6)
    save(face + "-surface.png", np.stack((occlusion * np.ones_like(roughness), np.clip(roughness, 0.25, 1.0), metallic), -1))

    # A molded face is never quite flat, and what scored it left a groove
    relief = 5.0 * noise(120.0, 0.4) - 0.1 * scuffs - 0.3 * scratches + 0.15 * dust
    dy, dx = np.gradient(relief)
    normal = np.stack((-dx, dy, np.ones_like(dx)), -1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    save(face + "-normal.png", normal * 0.5 + 0.5)


def slider():
    """The cap of the volume and of the power switch, which slide across: it is ribbed for the thumb."""
    plastic = material("Plastic", "#222428", roughness=0.42)

    shape = Shape()
    shape.molded(lambda i, z: rounded_rect(7.0 - 2 * i, 6.0 - 2 * i, max(0.8 - i, 0.1), z), 3.0, 0.5, plastic)
    for x in (-2.0, 0.0, 2.0):
        shape.molded(lambda i, z: rounded_rect(1.1 - 2 * i, 4.6 - 2 * i, max(0.4 - i, 0.05), z, corner=1), 1.3, 0.35, plastic, at=(x, 0, 2.9), steps=1)
    export("slider", {"Cap": (shape, (0, 0, 0))})


def lcd():
    """The window of the display: a frame sloping down to the display, behind a glass. The display
    is 86 by 24, from the origin to the front, and lies 0.3 above what the frame stands on."""
    black = material("Frame", "#08080a", roughness=0.28, coat=0.5, coat_roughness=0.1)
    glass = material("Glass", "#000000", roughness=0.03, alpha=0.1)

    frame = Shape()
    frame.loft([rounded_rect(91.0, 29.0, 1.6, 0.1), rounded_rect(91.0, 29.0, 1.6, 1.3), rounded_rect(90.5, 28.5, 1.35, 1.75),
                rounded_rect(89.6, 27.6, 1.0, 1.9), rounded_rect(88.8, 26.8, 0.8, 1.9), rounded_rect(86.2, 24.2, 0.4, 0.3)], black)

    pane = Shape()
    pane.join(rounded_rect(88.4, 26.4, 0.7, 1.6), glass)
    export("lcd", {"Frame": (frame, (0, -12.0, 0)), "Glass": (pane, (0, -12.0, 0))})


bpy.ops.wm.read_factory_settings(use_empty=True)
folder.mkdir(exist_ok=True)

key()
naturals()
sharp()
knob()
fader()
slider()
wheel()
lcd()

for seed, (face, (w, d)) in enumerate(FACES.items()):
    paint(face, w, d, 1984 + seed)
