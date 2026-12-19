# 1997 addresses the native layer uses

Every fixed address in `native/`, `tools/patch_lift.py` and `tools/prepare_present.py`, with the
function of the [G-Nome decompilation](https://github.com/rages4calm/g-nome-decompilation) that
holds it (Ghidra 12.2 pseudocode: not 7th Level's source, and `FUN_` names are Ghidra's). The
recompiled RENDER, NETGN and SMACKER are rebased; the second column is the address in the
decompilation. Made by `python tools/decomp_names.py <clone of the decompilation>`; run it again
after adding an address.

| Address | Decompilation | Function | Used in |
|---|---|---|---|
| `0x00400000` | G-NOME.EXE `0x400000` | outside any function (data, or a bound) | native/main.c:494, native/main.c:531 |
| `0x00401000` | G-NOME.EXE `0x401000` | [`FUN_00401000`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/G-NOME.EXE/functions/0x401000.c) | native/graphics.c:367, native/graphics.c:369 |
| `0x00401290` | G-NOME.EXE `0x401290` | [`entry`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/G-NOME.EXE/functions/0x401290.c) | native/main.c:495 |
| `0x00404FFF` | G-NOME.EXE `0x404FFF` | outside any function (data, or a bound) | native/graphics.c:367 |
| `0x00405000` | G-NOME.EXE `0x405000` | outside any function (data, or a bound) | native/graphics.c:369 |
| `0x10001000` | RTLIB32.DLL `0x10001000` | [`FUN_10001000`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10001000.c) | native/graphics.c:367, native/graphics.c:369 |
| `0x10006798` | RTLIB32.DLL `0x10006798` | [`FUN_10009771`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled-rea-orphans/RTLIB32.DLL/functions/0x10009771.c) (a separate piece of it) | native/coop.c:26 |
| `0x10010B82` | RTLIB32.DLL `0x10010B82` | [`FUN_10010b82`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10010b82.c) | native/fraglimit.c:20, native/scriptmod.c:7 |
| `0x10010C99` | RTLIB32.DLL `0x10010C99` | [`switchD_10010c5e::switchdataD_10010c99`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled-rea-deep/RTLIB32.DLL/functions/ptrtargets__0x10010c99.c) | native/scriptmod.c:8 |
| `0x100114E5` | RTLIB32.DLL `0x100114E5` | [`FUN_100114e5`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x100114e5.c) | native/fraglimit.c:20, native/mapmod.c:559 |
| `0x1001182D` | RTLIB32.DLL `0x1001182D` | [`FUN_1001182d`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001182d.c) | native/coop.c:26, native/fraglimit.c:19, native/scriptmod.c:6, native/timertrace.c:272 |
| `0x1001186A` | RTLIB32.DLL `0x1001186A` | [`FUN_1001186a`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001186a.c) | native/scriptmod.c:4 |
| `0x1001AA10` | RTLIB32.DLL `0x1001AA10` | [`RtDynamicResource`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001a9c2.c) +0x4E | native/mapmod.c:1123 |
| `0x1001AF10` | RTLIB32.DLL `0x1001AF10` | [`RtRunMsg`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001af10.c) | native/main.c:417 |
| `0x1001B274` | RTLIB32.DLL `0x1001B274` | [`RtSetText`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001b274.c) | native/pilothud.c:117 |
| `0x1001C130` | RTLIB32.DLL `0x1001C130` | [`RtService`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001c130.c) | native/main.c:564 |
| `0x1001F1F7` | RTLIB32.DLL `0x1001F1F7` | [`FUN_1001f1f7`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001f1f7.c) | native/killfeed.c:20, native/mapmod.c:425, tools/patch_lift.py:78 |
| `0x1001FCFE` | RTLIB32.DLL `0x1001FCFE` | [`FUN_1001fcfe`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001fcfe.c) | native/scriptmod.c:4, native/scriptmod.c:174, native/timertrace.c:109, tools/patch_lift.py:42 |
| `0x1001FDC6` | RTLIB32.DLL `0x1001FDC6` | [`FUN_1001fdc6`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1001fdc6.c) | native/scriptmod.c:5, native/timertrace.c:189 |
| `0x10020B1A` | RTLIB32.DLL `0x10020B1A` | [`FUN_10020b1a`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10020b1a.c) | native/pilothud.c:114 |
| `0x10020B9E` | RTLIB32.DLL `0x10020B9E` | [`FUN_10020b9e`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10020b9e.c) | native/killfeed.c:356, native/killfeed.c:518 |
| `0x10020C60` | RTLIB32.DLL `0x10020C60` | [`FUN_10020c60`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10020c60.c) | native/graphics.c:424, native/graphics.c:438, native/pilothud.c:114, tools/patch_lift.py:51 |
| `0x10020D8F` | RTLIB32.DLL `0x10020D8F` | [`FUN_10020d8f`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10020d8f.c) | native/killfeed.c:356, native/killfeed.c:520, native/pilothud.c:114 |
| `0x1002104E` | RTLIB32.DLL `0x1002104E` | [`FUN_1002104e`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1002104e.c) | native/timertrace.c:273 |
| `0x10021894` | RTLIB32.DLL `0x10021894` | [`FUN_10021894`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10021894.c) | native/timertrace.c:6 |
| `0x100219BC` | RTLIB32.DLL `0x100219BC` | [`FUN_100219bc`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x100219bc.c) | native/timertrace.c:6 |
| `0x10021E7B` | RTLIB32.DLL `0x10021E7B` | [`FUN_10021e7b`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10021e7b.c) | native/freecam.c:36, native/freecam.c:679, native/timertrace.c:7 |
| `0x100227EE` | RTLIB32.DLL `0x100227EE` | [`FUN_100227ee`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x100227ee.c) | native/scriptmod.c:194, tools/patch_lift.py:87 |
| `0x1002B6C1` | RTLIB32.DLL `0x1002B6C1` | [`winfree`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1002b6c1.c) | native/mapmod.c:26, native/modelimport.c:13 |
| `0x1002B72A` | RTLIB32.DLL `0x1002B72A` | [`winmalloc`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1002b72a.c) | native/mapmod.c:25, native/modelimport.c:13, native/modelimport.c:177 |
| `0x1003913D` | RTLIB32.DLL `0x1003913D` | [`SpritePaintRect`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1003913d.c) | native/artmod.c:8, native/main.c:571 |
| `0x1003E647` | RTLIB32.DLL `0x1003E647` | [`FUN_1003e647`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1003e647.c) | native/killfeed.c:220 |
| `0x1003FF00` | RTLIB32.DLL `0x1003FF00` | [`FUN_1003ff00`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x1003ff00.c) | native/artmod.c:11, native/artmod.c:267 |
| `0x100441E0` | RTLIB32.DLL `0x100441E0` | [`FUN_100441e0`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x100441e0.c) | native/artmod.c:11, native/artmod.c:267 |
| `0x10044A90` | RTLIB32.DLL `0x10044A90` | [`FUN_10044a90`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10044a90.c) | native/artmod.c:115 |
| `0x10044B3A` | RTLIB32.DLL `0x10044B3A` | [`FUN_10044b3a`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10044b3a.c) | native/artmod.c:116 |
| `0x10044D1B` | RTLIB32.DLL `0x10044D1B` | [`FUN_10044d1b`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10044d1b.c) | native/modelimport.c:36, native/modelimport.c:136 |
| `0x10045893` | RTLIB32.DLL `0x10045893` | [`ResLoadResource`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10045893.c) | native/mapmod.c:23, native/mapmod.c:572, native/mapmod.c:628, native/modelimport.c:12 (+2) |
| `0x10045A91` | RTLIB32.DLL `0x10045A91` | [`ResLoadResource`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10045893.c) +0x1FE | native/mapmod.c:204 |
| `0x10046941` | RTLIB32.DLL `0x10046941` | [`ResGetConstStr`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10046941.c) | native/scriptmod.c:192, tools/patch_lift.py:87, tools/patch_lift.py:98, tools/patch_lift.py:99 (+1) |
| `0x10046B8C` | RTLIB32.DLL `0x10046B8C` | [`ResGetType`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x10046b8c.c) | native/scriptmod.c:12 |
| `0x100480D0` | RTLIB32.DLL `0x100480D0` | [`FUN_100480d0`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RTLIB32.DLL/functions/0x100480d0.c) | native/modelimport.c:33 |
| `0x10054788` | RTLIB32.DLL `0x10054788` | outside any function (data, or a bound) | native/collide.c:42, native/coop.c:85, native/fraglimit.c:39, native/freecam.c:85 (+15) |
| `0x10060428` | RTLIB32.DLL `0x10060428` | outside any function (data, or a bound) | native/graphics.c:56, native/graphics.c:64, native/widescreen.c:59 |
| `0x10103F0B` | RENDER.R32 `0x10003F0B` | [`FUN_10003f0b`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10003f0b.c) | native/modelimport.c:30 |
| `0x10104E10` | RENDER.R32 `0x10004E10` | [`FUN_10004e10`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10004e10.c) | native/replay.c:16 |
| `0x10105BD1` | RENDER.R32 `0x10005BD1` | [`FUN_10005bd1`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10005bd1.c) | native/freecam.c:6, native/freecam.c:28, native/freecam.c:435 |
| `0x10106085` | RENDER.R32 `0x10006085` | [`FUN_10006085`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10006085.c) | native/replay.c:17 |
| `0x10106198` | RENDER.R32 `0x10006198` | [`FUN_10006198`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10006198.c) | native/freecam.c:4, native/freecam.c:15, native/freecam.c:19, native/freecam.c:315 (+4) |
| `0x10106446` | RENDER.R32 `0x10006446` | [`FUN_10006446`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10006446.c) | native/freecam.c:20, native/freecam.c:397, native/replay.c:20 |
| `0x10106A8D` | RENDER.R32 `0x10006A8D` | [`FUN_10006a8d`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10006a8d.c) | native/freecam.c:20, native/freecam.c:397 |
| `0x1010C631` | RENDER.R32 `0x1000C631` | [`CheckActionState`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x1000c631.c) | native/main.c:422, native/mouselook.c:10 |
| `0x1011271E` | RENDER.R32 `0x1001271E` | [`GetProperty`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x1001271e.c) | native/timertrace.c:143 |
| `0x10112E29` | RENDER.R32 `0x10012E29` | [`ListSetElem`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10012e29.c) | native/mapmod.c:1189 |
| `0x10116C76` | RENDER.R32 `0x10016C76` | [`SetPosition`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10016c76.c) | native/collide.c:20 |
| `0x10117408` | RENDER.R32 `0x10017408` | [`SetTargetTwistAngle`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10017408.c) | native/main.c:364, native/main.c:412 |
| `0x101177A4` | RENDER.R32 `0x100177A4` | [`StepTwist`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x100177a4.c) | native/main.c:365, native/main.c:411 |
| `0x101177CA` | RENDER.R32 `0x100177CA` | [`StepTwist`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x100177a4.c) +0x26 | native/main.c:375 |
| `0x1011D780` | RENDER.R32 `0x1001D780` | [`FUN_1001d780`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x1001d780.c) | native/collide.c:18 |
| `0x1011FD0C` | RENDER.R32 `0x1001FD0C` | [`DSPlayWave`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x1001fd0c.c) | native/main.c:421 |
| `0x10125193` | RENDER.R32 `0x10025193` | [`FUN_10025193`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10025193.c) | native/replay.c:64 |
| `0x10128DA7` | RENDER.R32 `0x10028DA7` | [`FUN_10028da7`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10028da7.c) | native/main.c:228 |
| `0x10128FB2` | RENDER.R32 `0x10028FB2` | [`FUN_10028fb2`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10028fb2.c) | native/freecam.c:33, native/freecam.c:402, native/main.c:40, tools/patch_lift.py:70 |
| `0x10128FF7` | RENDER.R32 `0x10028FF7` | [`FUN_10028fb2`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10028fb2.c) +0x45 | native/main.c:256 |
| `0x10129856` | RENDER.R32 `0x10029856` | [`FUN_10029856`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10029856.c) | native/replay.c:5 |
| `0x1012999B` | RENDER.R32 `0x1002999B` | [`FUN_10029856`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10029856.c) +0x145 | native/main.c:39 |
| `0x101299B4` | RENDER.R32 `0x100299B4` | [`FUN_10029856`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10029856.c) +0x15E | native/main.c:234 |
| `0x101299D0` | RENDER.R32 `0x100299D0` | [`FUN_10029856`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10029856.c) +0x17A | native/freecam.c:34 |
| `0x10129BAF` | RENDER.R32 `0x10029BAF` | [`FUN_10029856`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10029856.c) +0x359 | native/main.c:44 |
| `0x10129C01` | RENDER.R32 `0x10029C01` | [`FUN_10029856`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/RENDER.R32/functions/0x10029856.c) +0x3AB | native/freecam.c:34 |
| `0x10137BF8` | RENDER.R32 `0x10037BF8` | outside any function (data, or a bound) | native/collide.c:45, native/freecam.c:201, native/freecam.c:230, native/mapmod.c:67 |
| `0x10137BFC` | RENDER.R32 `0x10037BFC` | outside any function (data, or a bound) | native/collide.c:46, native/freecam.c:201, native/freecam.c:230, native/mapmod.c:68 |
| `0x1013A7D8` | RENDER.R32 `0x1003A7D8` | outside any function (data, or a bound) | native/main.c:35 |
| `0x1013CF38` | RENDER.R32 `0x1003CF38` | outside any function (data, or a bound) | native/collide.c:44, native/coop.c:89, native/freecam.c:5, native/freecam.c:87 (+5) |
| `0x1013CF40` | RENDER.R32 `0x1003CF40` | outside any function (data, or a bound) | native/artmod.c:207, native/collide.c:207, native/coop.c:648, native/freecam.c:88 (+56) |
| `0x1013CF58` | RENDER.R32 `0x1003CF58` | outside any function (data, or a bound) | native/freecam.c:5, native/freecam.c:89, native/graphics.c:122, native/graphics.c:147 (+7) |
| `0x1013CFB0` | RENDER.R32 `0x1003CFB0` | outside any function (data, or a bound) | native/freecam.c:714, native/main.c:35, native/main.c:48, native/timertrace.c:216 |
| `0x1013D3D4` | RENDER.R32 `0x1003D3D4` | outside any function (data, or a bound) | native/graphics.c:65, native/graphics.c:79, native/graphics.c:80, native/graphics.c:81 (+1) |
| `0x1013D3D8` | RENDER.R32 `0x1003D3D8` | outside any function (data, or a bound) | native/freecam.c:9, native/freecam.c:415, native/freecam.c:442, native/graphics.c:56 (+6) |
| `0x1013D618` | RENDER.R32 `0x1003D618` | outside any function (data, or a bound) | native/main.c:378 |
| `0x10140264` | RENDER.R32 `0x10040264` | outside any function (data, or a bound) | native/replay.c:11, native/replay.c:60 |
| `0x10140268` | RENDER.R32 `0x10040268` | outside any function (data, or a bound) | native/graphics.c:603, native/replay.c:11, native/replay.c:61 |
| `0x1014026C` | RENDER.R32 `0x1004026C` | outside any function (data, or a bound) | native/collide.c:172, native/collide.c:214, native/freecam.c:142, native/freecam.c:146 (+3) |
| `0x10141274` | RENDER.R32 `0x10041274` | outside any function (data, or a bound) | native/graphics.c:602 |
| `0x101412B8` | RENDER.R32 `0x100412B8` | outside any function (data, or a bound) | native/replay.c:65 |
| `0x10141354` | RENDER.R32 `0x10041354` | outside any function (data, or a bound) | native/graphics.c:602 |
| `0x10141420` | RENDER.R32 `0x10041420` | outside any function (data, or a bound) | native/replay.c:72 |
| `0x10141434` | RENDER.R32 `0x10041434` | outside any function (data, or a bound) | native/replay.c:78 |
| `0x10141474` | RENDER.R32 `0x10041474` | outside any function (data, or a bound) | native/replay.c:67 |
| `0x10141480` | RENDER.R32 `0x10041480` | outside any function (data, or a bound) | native/replay.c:66 |
| `0x101414E0` | RENDER.R32 `0x100414E0` | outside any function (data, or a bound) | native/replay.c:73 |
| `0x10141544` | RENDER.R32 `0x10041544` | outside any function (data, or a bound) | native/replay.c:68 |
| `0x1014154C` | RENDER.R32 `0x1004154C` | outside any function (data, or a bound) | native/replay.c:74 |
| `0x101417CC` | RENDER.R32 `0x100417CC` | outside any function (data, or a bound) | native/replay.c:76 |
| `0x101417D0` | RENDER.R32 `0x100417D0` | outside any function (data, or a bound) | native/replay.c:77 |
| `0x101417D8` | RENDER.R32 `0x100417D8` | outside any function (data, or a bound) | native/replay.c:75 |
| `0x101418A4` | RENDER.R32 `0x100418A4` | outside any function (data, or a bound) | native/replay.c:69 |
| `0x10141984` | RENDER.R32 `0x10041984` | outside any function (data, or a bound) | native/graphics.c:602 |
| `0x101419D4` | RENDER.R32 `0x100419D4` | outside any function (data, or a bound) | native/replay.c:71 |
| `0x101419DC` | RENDER.R32 `0x100419DC` | outside any function (data, or a bound) | native/replay.c:70 |
| `0x1020178C` | NETGN.R32 `0x1000178C` | [`FUN_1000178c`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x1000178c.c) | native/main.c:210 |
| `0x10202214` | NETGN.R32 `0x10002214` | [`DPIsValidVersion`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002214.c) | native/main.c:190 |
| `0x102022ED` | NETGN.R32 `0x100022ED` | [`DPCheckForConnect`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100022ed.c) | native/main.c:171 |
| `0x10202359` | NETGN.R32 `0x10002359` | [`DPEnumProviders`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002359.c) | native/main.c:180, native/main.c:218, native/main.c:413 |
| `0x102023C2` | NETGN.R32 `0x100023C2` | [`DPEnumProviders`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002359.c) +0x69 | native/main.c:211 |
| `0x10202458` | NETGN.R32 `0x10002458` | [`DPInit`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002458.c) | native/main.c:186 |
| `0x1020265B` | NETGN.R32 `0x1000265B` | [`DPInitINetAddress`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x1000265b.c) | native/main.c:187 |
| `0x102027E7` | NETGN.R32 `0x100027E7` | [`DPInitPhoneAddress`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100027e7.c) | native/main.c:188 |
| `0x102028EA` | NETGN.R32 `0x100028EA` | [`DPInitSerialAddress`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100028ea.c) | native/main.c:189 |
| `0x102029CB` | NETGN.R32 `0x100029CB` | [`DPDeInit`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100029cb.c) | native/main.c:175, native/main.c:341, native/main.c:420 |
| `0x10202AC2` | NETGN.R32 `0x10002AC2` | [`DPEnumSessions`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002ac2.c) | native/main.c:181, native/main.c:312, native/main.c:415 |
| `0x10202BB4` | NETGN.R32 `0x10002BB4` | [`DPEnableNewPlayers`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002bb4.c) | native/main.c:177 |
| `0x10202BE6` | NETGN.R32 `0x10002BE6` | [`DPEnumInSession`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002be6.c) | native/main.c:178 |
| `0x10202CC7` | NETGN.R32 `0x10002CC7` | [`DPJoinSession`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002cc7.c) | native/main.c:191, native/main.c:323, native/main.c:416 |
| `0x10202E79` | NETGN.R32 `0x10002E79` | [`DPCreateSession`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10002e79.c) | native/main.c:174, native/main.c:318, native/main.c:414 |
| `0x10203052` | NETGN.R32 `0x10003052` | [`DPClose`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10003052.c) | native/main.c:172 |
| `0x102030F9` | NETGN.R32 `0x100030F9` | [`DPEnumPlayers`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100030f9.c) | native/main.c:179 |
| `0x10203269` | NETGN.R32 `0x10003269` | [`DPCreatePlayer`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10003269.c) | native/main.c:173 |
| `0x1020351A` | NETGN.R32 `0x1000351A` | [`DPDestroyPlayer`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x1000351a.c) | native/main.c:176 |
| `0x102035CB` | NETGN.R32 `0x100035CB` | [`DPGetNumPlayers`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100035cb.c) | native/main.c:184 |
| `0x10203636` | NETGN.R32 `0x10003636` | [`DPGetPlayerInfo`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10003636.c) | native/main.c:185 |
| `0x102036DE` | NETGN.R32 `0x100036DE` | [`DPGetMaxBufLen`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100036de.c) | native/main.c:183 |
| `0x102037C2` | NETGN.R32 `0x100037C2` | [`DPPlayerIsHost`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100037c2.c) | native/collide.c:174, native/main.c:192 |
| `0x1020392F` | NETGN.R32 `0x1000392F` | [`DPSendMsg`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x1000392f.c) | native/main.c:202 |
| `0x10203D1F` | NETGN.R32 `0x10003D1F` | [`DPReceiveMsg`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10003d1f.c) | native/main.c:203, native/modes.c:29, native/modes.c:309 |
| `0x102043CC` | NETGN.R32 `0x100043CC` | [`DPBufToStr`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100043cc.c) | native/main.c:170 |
| `0x1020441E` | NETGN.R32 `0x1000441E` | [`DPStrToBuf`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x1000441e.c) | native/main.c:193 |
| `0x102058B9` | NETGN.R32 `0x100058B9` | [`NetDPListen`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100058b9.c) | native/main.c:194 |
| `0x10205B27` | NETGN.R32 `0x10005B27` | [`NetDPSendCreDO`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10005b27.c) | native/main.c:201 |
| `0x10205E20` | NETGN.R32 `0x10005E20` | [`NetDPSendEject`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10005e20.c) | native/main.c:200 |
| `0x102061E5` | NETGN.R32 `0x100061E5` | [`NetDPSendDamage`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100061e5.c) | native/main.c:196 |
| `0x10206789` | NETGN.R32 `0x10006789` | [`NetDPSendUpdDO`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10006789.c) | native/main.c:418 |
| `0x10206839` | NETGN.R32 `0x10006839` | [`NetDPDelta`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10006839.c) | native/main.c:419 |
| `0x10206E0A` | NETGN.R32 `0x10006E0A` | [`NetDPSendDestObj`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10006e0a.c) | native/main.c:197 |
| `0x10206EE8` | NETGN.R32 `0x10006EE8` | [`NetDPSendPleaseKill`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10006ee8.c) | native/main.c:198 |
| `0x102072DF` | NETGN.R32 `0x100072DF` | [`DPGetIndex`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x100072df.c) | native/main.c:182 |
| `0x1020735A` | NETGN.R32 `0x1000735A` | [`NetDPGetKiller`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x1000735a.c) | native/main.c:199 |
| `0x10207400` | NETGN.R32 `0x10007400` | [`NetDPLostConnect`](https://github.com/rages4calm/g-nome-decompilation/blob/main/decompiled/NETGN.R32/functions/0x10007400.c) | native/main.c:195 |
| `0x1021E01C` | NETGN.R32 `0x1001E01C` | outside any function (data, or a bound) | native/collide.c:174, native/collide.c:213, native/coop.c:90, native/mapmod.c:924 (+2) |
