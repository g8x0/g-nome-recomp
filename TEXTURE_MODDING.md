# Texture modding (Hardware 3D)

G-Nome can draw your own textures in place of the 1997 ones: higher resolution,
repainted, cleaned up, anything. Replacements are used only by the **Hardware 3D**
renderer. The Original renderer always draws the game exactly as it was, and no
texture change can affect gameplay, saves or timing.

## 1. Export the game's textures

1. In the launcher, set **Graphics → 3D renderer** to *Hardware 3D (Preview)*.
2. Turn on **Graphics → Export textures**.
3. Play the parts of the game whose textures you want. Every texture that appears
   is saved once, as a PNG, to
   `%LOCALAPPDATA%\GNomeStatic\Textures\Export`
4. Turn **Export textures** off again when you have what you need.

Each file is named after the texture, for example `0605C8DADBE21096_128x128.png`:
16 hexadecimal digits that identify the texture, then its original size. The name
does not change between runs, missions or lighting, so a replacement keeps working.

Transparent pixels in an export are holes in the original (the gaps between a
tree's branches, the edges of an explosion). Animated textures, such as
explosions, export one file per frame.

## 2. Make a replacement

Edit the PNG, or paint a new one, at **any size**. 4x (512x512 for a 128x128
original) is a good start. Keep the same file name, or at least the same first 16
characters: `0605C8DADBE21096 sand, my version.png` works too.

* PNG, JPG, BMP, TIFF, GIF and DDS all load (anything Windows can decode), up to 4096x4096.
* Pixels with alpha below 50% are holes. Keep the holes where the original has them,
  or the game shows a solid edge where there used to be a gap.
* Paint the texture fully lit. The game's own lighting (shaded faces, darker
  distance) is applied on top of your texture, as it is to the original.
* Keep the layout: the game maps the texture with the original's coordinates, so a
  detail at a quarter of the way across must stay at a quarter of the way across.

## 3. Install it

Put the file anywhere under

`%LOCALAPPDATA%\GNomeStatic\Textures\Replace`

Subfolders are fine, so a pack can be one folder you drop in or take out. Leave
**Graphics → Texture packs** on (the default) and play with Hardware 3D. If two
files claim the same texture, the first one found is used.

The game's log (`%LOCALAPPDATA%\GNomeStatic\Logs`) has a `[texmod]` line saying
how many replacements it found, and one line for each texture it replaced, or
could not load.

## Notes

* Lighting on a replacement is an average tint per lighting level. It matches the
  original closely (a pack of the game's own textures at 4x differs from no pack by
  about 2 levels in 255 on average), but texel-for-texel it is not the original's
  palette remap.
* Textures are loaded the first time they are seen, so a very large pack can cause
  a brief hitch the first time a new texture appears.
