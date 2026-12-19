# Run after swatches_export.py: renames the parts for the Sentry's middle (18 parts) and far (15) models and exports both.
import bpy
WORK = r"C:\path\to\work"
D = WORK
def export(path):
    bpy.ops.export_scene.gltf(filepath=path, export_format='GLB', export_apply=True, export_animations=False)
ob = bpy.data.objects
ren = {"part12": "toeL", "part13": "toeR", "part14": "part12", "part15": "part13", "part16": "part14", "part17": "part15",
       "part18": "part16", "part19": "part17", "part20": "part18"}
for a in ren: ob[a].name = "tmp_" + a
for a, b in ren.items(): ob["tmp_" + a].name = b
export(D + r"\hawc-mk2-middle.glb")
for n in ("part16", "part17", "part18"): bpy.data.objects.remove(ob[n])
export(D + r"\hawc-mk2-far.glb")
print("ok")
