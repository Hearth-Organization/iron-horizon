"""Iron Horizon's drop-in folder: put a downloaded train (a .zip, or its unpacked folder) in
~/Iron Horizon/Drop trains here and the next time the game starts it's imported, with no other steps.

usage: <engine python> Tools/ihcontent/dropin.py PROJECT_DIR

The game runs this itself when it starts (TestLineComponent), with the engine's own Python (it has numpy and Pillow).
Each drop is imported once (remembered by name, size and time); a changed drop is imported again. It understands:
  - Train Simulator / Open Rails vehicles (.eng / .wag with their .s shapes and .ace/.dds textures): import_msts.py
  - text FBX models (Sketchfab, SketchUp ...): import_fbx.py
and writes PROJECT_DIR/Assets/Content/<id>/, which the engine's asset processor picks up. What happened is written to
PROJECT_DIR/user/ContentImport/status.json (the game shows it) and the full log beside it.
"""
import json
import os
import shutil
import sys
import time
import traceback
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

DROP = os.path.join(os.path.expanduser("~"), "Iron Horizon", "Drop trains here")
README = """Drop a downloaded train here: the .zip as it came, or its folder.

Iron Horizon imports it the next time the game starts. Then pick it with the console:
  ih_content            lists what's imported
  ih_engine <its id>    drives it
It understands Train Simulator / Open Rails trains (.eng, .wag) and FBX models.
"""


def key_of(path):
    st = os.stat(path)
    return "%s|%d|%d" % (os.path.basename(path), st.st_size, int(st.st_mtime))


def unpack(path, work):
    """A drop as a folder to look in."""
    if os.path.isdir(path):
        return path
    target = os.path.join(work, os.path.splitext(os.path.basename(path))[0])
    if os.path.isdir(target):
        shutil.rmtree(target)
    os.makedirs(target)
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            name = os.path.normpath(info.filename)
            if name.startswith("..") or os.path.isabs(name):
                continue                                  # never outside the folder
            z.extract(info, target)
    return target


def import_drop(folder, content, log):
    """Imports every vehicle in a folder; gives back the ids made."""
    made = []
    vehicles, models = [], []
    for root, _dirs, files in os.walk(folder):
        for f in files:
            low = f.lower()
            if low.endswith((".eng", ".wag")):
                vehicles.append(os.path.join(root, f))
            elif low.endswith(".fbx"):
                models.append(os.path.join(root, f))
    if vehicles:
        import import_msts
        # an Open Rails version of a vehicle (OpenRails/<same name>.eng) replaces the plain one: better physics
        best = {}
        for v in sorted(vehicles):
            name = os.path.basename(v).lower()
            if name not in best or "/openrails/" in v.lower().replace("\\", "/"):
                best[name] = v
        for v in sorted(best.values()):
            try:
                result = import_msts.main(v, content)
                made.append(result["id"])
                log.append("imported %s as %s" % (os.path.relpath(v, folder), result["id"]))
            except SystemExit as stop:
                log.append("skipped %s: %s" % (os.path.relpath(v, folder), stop))
            except Exception as error:                     # one bad car doesn't stop the rest
                log.append("couldn't import %s: %s" % (os.path.relpath(v, folder), error))
                log.append(traceback.format_exc())
    elif models:
        import import_fbx
        for m in sorted(models):
            with open(m, "rb") as f:
                binary = f.read(32).startswith(b"Kaydara FBX Binary")
            name = os.path.basename(folder.rstrip("/"))
            vid = import_fbx.slug(name.split("-", 1)[-1] if name[:8].isalnum() and "-" in name else name)
            if binary:
                try:
                    import bpy  # noqa: F401
                except ImportError:
                    log.append("skipped %s: a binary FBX needs Blender, which isn't here yet" % os.path.basename(m))
                    continue
            try:
                result = import_fbx.main(m, content, vid if len(models) == 1 else None)
                made.append(result["id"])
                log.append("imported %s as %s" % (os.path.relpath(m, folder), result["id"]))
            except Exception as error:
                log.append("couldn't import %s: %s" % (os.path.relpath(m, folder), error))
                log.append(traceback.format_exc())
    else:
        log.append("nothing I know how to import in %s (looked for .eng, .wag, .fbx)" % os.path.basename(folder))
    return made


def main(project):
    os.makedirs(DROP, exist_ok=True)
    readme = os.path.join(DROP, "README.txt")
    if not os.path.exists(readme):
        with open(readme, "w") as f:
            f.write(README)
    state_dir = os.path.join(project, "user", "ContentImport")
    work = os.path.join(state_dir, "unpacked")
    os.makedirs(work, exist_ok=True)
    content = os.path.join(project, "Assets", "Content")
    os.makedirs(content, exist_ok=True)
    state_file = os.path.join(state_dir, "state.json")
    try:
        with open(state_file) as f:
            state = json.load(f)
    except (OSError, ValueError):
        state = {}
    status = {"started": time.time(), "imported": [], "messages": []}
    for entry in sorted(os.listdir(DROP)):
        path = os.path.join(DROP, entry)
        if entry == "README.txt" or entry.startswith("."):
            continue
        if not (os.path.isdir(path) or entry.lower().endswith(".zip")):
            continue
        key = key_of(path)
        if state.get(entry) == key:
            continue
        log = []
        try:
            folder = unpack(path, work)
            made = import_drop(folder, content, log)
            status["imported"] += made
        except Exception as error:
            log.append("couldn't open %s: %s" % (entry, error))
            log.append(traceback.format_exc())
        status["messages"].append({"drop": entry, "log": [l for l in log if not l.startswith("Traceback")][:20]})
        with open(os.path.join(state_dir, "last.log"), "a") as f:
            f.write("== %s %s\n%s\n" % (time.strftime("%Y-%m-%d %H:%M"), entry, "\n".join(log)))
        state[entry] = key
        tmp = state_file + ".tmp"
        with open(tmp, "w") as f:
            json.dump(state, f, indent=2)
        os.replace(tmp, state_file)
    status["finished"] = time.time()
    tmp = os.path.join(state_dir, "status.json.tmp")
    with open(tmp, "w") as f:
        json.dump(status, f, indent=2)
    os.replace(tmp, os.path.join(state_dir, "status.json"))
    print(json.dumps(status))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.getcwd())
