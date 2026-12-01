"""Iron Horizon: a preview video of the mountain line, rendered in Blender (Cycles) from the game's own models: the AC
diesel and its train rolling through the first horseshoe at dawn, headlights and ditch lights on, the camera following
like a drone. Not the game running (that's recorded on the owner's PC): a camera and the train moved along the real
line, frame by frame.

usage: python3 Tools/render_video.py OUT_DIR wide|tall FIRST LAST     (frames FIRST..LAST, 12 fps; 96 frames)
Frames go to OUT_DIR/<shape>/f0000.png; join them with ffmpeg.
"""
import math
import os
import sys
from pathlib import Path

import bpy
from mathutils import Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
import render_preview as R  # noqa: E402

FPS = 12              # rendered at 12 a second, smoothed to 24 when the video is put together
SECONDS = 8.0
HEAD_START = 6150.0   # m along the line: the train's head, entering the first horseshoe
SPEED = 17.0          # m/s, about 38 mph
CARS = 14


def consist():
    """The cars front to back: (kind, length, truck centres)."""
    out = [("diesel", 22.6, 14.2)]
    for i in range(CARS):
        out.append(("boxcar", 17.4, 12.3) if i % 3 == 2 else ("hopper", 18.0, 12.6))
    return out


def make_train(mats):
    """The train's objects, made once; placed every frame by place_train."""
    stock = {}
    for name in ("DieselBody", "DieselStripe", "DieselFrame", "DieselGrille", "DieselGlass", "DieselTruck", "BoxcarBody",
                 "HopperBody", "FreightTruck"):
        m = mats["StockTruck"] if "Truck" in name else mats[name]
        obj = R.load(R.MODELS / "Stock" / name / f"{name}.fbx", m)[0]
        obj.hide_render = True
        stock[name] = obj
    cars = []
    for kind, length, centres in consist():
        bodies = {"diesel": ["DieselBody", "DieselStripe", "DieselFrame", "DieselGrille", "DieselGlass"],
                  "boxcar": ["BoxcarBody"], "hopper": ["HopperBody"]}[kind]
        truck = "DieselTruck" if kind == "diesel" else "FreightTruck"
        objs = [R.place_copy(stock[b], Vector((0, 0, 0)), Vector((1, 0, 0))) for b in bodies]
        trucks = [R.place_copy(stock[truck], Vector((0, 0, 0)), Vector((1, 0, 0))) for _ in range(2)]
        for o in objs + trucks:
            o.hide_render = False
        cars.append({"kind": kind, "length": length, "centres": centres, "bodies": objs, "trucks": trucks})
    # the diesel's lights: made at the origin, then carried with the body each frame
    before = set(bpy.data.objects)
    R.lights(Vector((0, 0, 0)), Vector((1, 0, 0)))
    lamps = [o for o in bpy.data.objects if o not in before]
    for o in lamps:
        o["local"] = list(o.location)
        o.rotation_mode = "QUATERNION"
        o["localrot"] = list(o.rotation_quaternion)
    cars[0]["lamps"] = lamps
    return cars


def place_train(cars, head):
    s = head
    for car in cars:
        s -= car["length"] / 2
        a, _ = R.at(s + car["centres"] / 2)
        b, _ = R.at(s - car["centres"] / 2)
        mid, fwd = (a + b) / 2, (a - b).normalized()
        q = Vector((1, 0, 0)).rotation_difference(fwd)
        for o in car["bodies"]:
            o.location = mid
            o.rotation_quaternion = q
        for o, t in zip(car["trucks"], (s + car["centres"] / 2, s - car["centres"] / 2)):
            p, f = R.at(t)
            o.location = p
            o.rotation_quaternion = Vector((1, 0, 0)).rotation_difference(f)
        for o in car.get("lamps", []):
            from mathutils import Quaternion
            o.location = mid + q @ Vector(o["local"])
            o.rotation_quaternion = q @ Quaternion(o["localrot"])
        s -= car["length"] / 2
    return cars[0]["bodies"][0].location.copy(), (R.at(head)[1])


def camera_for(shape, t, loco, fwd):
    """A drone: low ahead and to the outside of the curve at first, swinging round and up as the train comes through."""
    left = Vector((-fwd.y, fwd.x, 0)).normalized()
    k = t / SECONDS
    ang = math.radians(-35 + 110 * k)           # from ahead-left round to the side
    if shape == "wide":
        dist, height, lens = 48.0, 14.0 + 16.0 * k, 30
    else:
        dist, height, lens = 40.0, 22.0 + 20.0 * k, 24
    flat = Vector((fwd.x, fwd.y, 0)).normalized()
    offset = (flat * math.cos(ang) + left * math.sin(ang)) * dist
    eye = loco + offset + Vector((0, 0, height))
    target = loco + Vector((0, 0, 2.5)) - flat * (6.0 + 10.0 * k)
    return eye, target, lens


def main():
    out, shape, first, last = Path(sys.argv[1]), sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    (out / shape).mkdir(parents=True, exist_ok=True)
    sc, mats = R.scene()
    w, h = (1120, 630) if shape == "wide" else (630, 1120)
    sc.render.resolution_x, sc.render.resolution_y = w, h
    sc.cycles.samples = int(os.environ.get("SAMPLES", "10"))
    centre = R.at(HEAD_START + SPEED * SECONDS / 2)[0]
    R.build(sc, mats, centre, 2600)
    cars = make_train(mats)
    cam = bpy.data.cameras.new("Camera")
    cam.clip_end = 30000
    cam_obj = bpy.data.objects.new("Camera", cam)
    sc.collection.objects.link(cam_obj)
    sc.camera = cam_obj
    cam_obj.rotation_mode = "QUATERNION"
    dg = bpy.context.evaluated_depsgraph_get()
    for f in range(first, last + 1):
        t = f / FPS
        loco, fwd = place_train(cars, HEAD_START + SPEED * t)
        eye, target, lens = camera_for(shape, t, loco, fwd)
        hit, loc, *_ = sc.ray_cast(dg, Vector((eye.x, eye.y, 3000.0)), Vector((0, 0, -1)))
        if hit and loc.z > eye.z - 3:
            eye.z = loc.z + 4
        cam.lens = lens
        cam_obj.location = eye
        cam_obj.rotation_quaternion = (target - eye).to_track_quat("-Z", "Y")
        sc.render.filepath = str(out / shape / f"f{f:04d}.png")
        import time
        t0 = time.time()
        bpy.ops.render.render(write_still=True)
        print("frame", f, round(time.time() - t0, 1), flush=True)


if __name__ == "__main__":
    main()
