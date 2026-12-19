import bpy, os
# Run in Blender 5.x (Scripting tab) with work\2583.glb imported. WORK = the folder with the textures.
WORK = r"C:\path\to\work"
# Plain colours become 64 x 64 one-colour textures (the 8-bit renderer washes plain colours out), then export.
for m in bpy.data.materials:
    if not m.name.startswith("MK_"): continue
    nt = m.node_tree; b = nt.nodes.get("Principled BSDF")
    if any(n.type == 'TEX_IMAGE' for n in nt.nodes): continue
    c = list(b.inputs["Base Color"].default_value)
    im = bpy.data.images.new("c_" + m.name[3:].lower(), 64, 64); im.pixels = (c[:3] + [1.0]) * 4096
    im.pack()
    t = nt.nodes.new("ShaderNodeTexImage"); t.image = im
    nt.links.new(t.outputs["Color"], b.inputs["Base Color"])
for m in bpy.data.materials: m.use_backface_culling = True
bpy.ops.export_scene.gltf(filepath=os.path.join(WORK, "hawc-mk2.glb"), export_format='GLB', export_apply=True, export_animations=False)
print("ok", [(i.name, tuple(i.size)) for i in bpy.data.images])
