# GN-HAWC Mk II: the scripts that made it

The showcase model in MODDING.md (*Showcase: the GN-HAWC Mk II*), built entirely from scripts so every step
can be read and changed. It replaces the Union Sentry HAWC (catalog row 0, models 2583-2595).

1. **Export the original** (its skeleton and parts are what the new mech is built on):

       python tools\gnome_models.py export 2583,2589,2595 -o work

2. **Textures.** Download two CC0 textures from Poly Haven (polyhaven.com, by Rob Tuytel) into `work\ph\`:
   `blue_metal_plate` and `metal_plate`, diffuse map, saved as `blue_metal_plate.jpg` and `metal_plate.jpg`.
   Then `python tools\examples\hawc-mk2\textures.py work` paints seven 1024 x 1024 panels into `work\tex\`
   (armour, light plates, gunmetal, hazard stripes, diamond plate, the 07 unit number, vents).

3. **Blender 5.x**: File > Import > glTF 2.0, `work\2583.glb`. In the Scripting tab open each script, set
   `WORK` at the top to your `work` folder, and run them in order:
   - `build_mech.py` replaces every part's mesh with the new one (about 4,750 vertices), each face mapped
     to its panel texture;
   - `swatches_export.py` turns plain colours into small textures and writes `work\hawc-mk2.glb`;
   - `lod_export.py` renames the parts for the middle and far models and writes `hawc-mk2-middle.glb` and
     `hawc-mk2-far.glb`.

4. **Into the game:**

       python tools\gnome_models.py import work\hawc-mk2.glb --id 2583,2585,2587
       python tools\gnome_models.py import work\hawc-mk2-middle.glb --id 2589,2591,2593
       python tools\gnome_models.py import work\hawc-mk2-far.glb --id 2595

   Each writes its model mod to `GNome Data\Models\Mods\<name>\` and the full-colour textures to
   `GNome Data\Textures\Replace\<name>\`. Start mission 1-3: the Sentry HAWC near the start is the new one.

Parts are built in world space around the original's joints (`Part.box`, `cyl`, `rod`, `piston` in
`build_mech.py`) and moved into each part's own space at the end, so a new piece only has to sit where it
should on the standing mech. Keep each part close to the joint it hangs from, or it swings oddly when walking.
