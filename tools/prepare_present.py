"""Per-game presenter adjustment; keep the pinned toolkit checkout untouched."""
from pathlib import Path
root=Path(__file__).resolve().parents[1]
source=root/'.tools/pcrecomp/runtime/present/present_win.c'
text=source.read_text()
old='|| vk == VK_F10 ||'
new='|| (vk == VK_F10 && (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000)) ||'
if text.count(old)!=1:
    raise RuntimeError('Presenter key handling changed; review the F10 gameplay binding before building.')
text=text.replace(old,new).replace('F10 settings','Ctrl+Shift+F10 settings')
text+='\nvoid *gnome_present_game_proc(void) { return (void*)s_game_proc; }\n'
out=root/'build/present_win.c';out.parent.mkdir(exist_ok=True)
if not out.exists() or out.read_text()!=text:
    out.write_text(text)
text=(source.parent/'present_d3d.c').read_text()
start=text.index('int present_d3d_draw(')
text=text[:start]+'int gnome_gpu_display(void*,const present_frame*,int,int,int,int);\n'+text[start:]
needle='    if (!ready()) return 0;\n'
if text.count(needle)!=1:raise RuntimeError('Review native GPU presenter boundary.')
text=text.replace(needle,'    if (hw && gnome_gpu_display(hw,f,cw,ch,scale,vsync)) return 1;\n'+needle)
out=root/'build/present_d3d.c'
if not out.exists() or out.read_text()!=text:out.write_text(text)
text=(source.parent/'present.c').read_text()
start=text.index('const char* present_ini(void) {')
end=text.index('\n}',start)+2
text=text[:start]+'extern const char *gnome_presentation_ini(void);\nconst char* present_ini(void) { return gnome_presentation_ini(); }'+text[end:]
out=root/'build/present.c'
if not out.exists() or out.read_text()!=text:
    out.write_text(text)

# Hardware 3D: "Stretch to fill" (GNOME_ASPECT=stretch) makes the picture the whole window, as present_fit
# does for the Original renderer when each frame carries the window's aspect (graphics.c show_bitmap).
text=(root/'.tools/pcrecomp/runtime/gpu3d/gpu3d.c').read_text()
needle='    G.pic.left = (bw - w) / 2, G.pic.top = (bh - h) / 2,'
if text.count(needle)!=1:raise RuntimeError('Review gpu3d layout() before building.')
text=text.replace(needle,'    { extern int gnome_gpu_stretch(void); if (gnome_gpu_stretch()) w = bw, h = bh; }\n'+needle)
text=text.replace('#include "gpu3d.h"','#include "'+(root/'.tools/pcrecomp/runtime/gpu3d/gpu3d.h').as_posix()+'"')
out=root/'build/gpu3d.c'
if not out.exists() or out.read_text()!=text:out.write_text(text)
