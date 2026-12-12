$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot -Parent)
function Check-Exit { if ($LASTEXITCODE -ne 0) { throw "Setup command failed ($LASTEXITCODE)." } }
if (!(Test-Path '.tools/pcrecomp')) { git clone https://github.com/sp00nznet/pcrecomp.git .tools/pcrecomp; Check-Exit }
if (!(Test-Path '.tools/gnome-reference')) { git clone https://github.com/insideou7/g-nome.git .tools/gnome-reference; Check-Exit }
if (!(Test-Path '.tools/companion-launcher')) { git clone https://github.com/rages4calm/companion-launcher.git .tools/companion-launcher; Check-Exit }
git -C .tools/pcrecomp checkout e3a44f078d57ca2b62117ee62b17a9532501186a; Check-Exit
git -C .tools/gnome-reference checkout ad0db5468d3985cbfb98df729b47eb418f21947c; Check-Exit
git -C .tools/companion-launcher checkout e4efb39f36fb1f9e2127f5e1d51794cfefffecde; Check-Exit
if (!(Test-Path '.local/disc/G-NOME/G-NOME.BIN')) { python tools/inspect_disc.py --extract; Check-Exit }
if (!(Test-Path '.local/disc/G-NOME/TRACK20.WAV')) { python tools/extract_music.py; Check-Exit }
python -m pip install -r tools/requirements.txt; Check-Exit
if (!(Test-Path 'generated/modules.h')) { python tools/generate.py; Check-Exit }
python tools/make_host_image.py; Check-Exit
python tools/prepare_native.py; Check-Exit
& .\tools\build-native.cmd; Check-Exit
dotnet publish desktop/GNome.csproj -c Release -r win-x64 --self-contained true -o Game; Check-Exit
Write-Host 'Native development build created. See VALIDATION.md for its current qualification status.'
