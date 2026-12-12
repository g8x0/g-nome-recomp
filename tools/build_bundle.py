"""Build the owner's ready-to-play, single-file Windows Companion package."""
from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import zipfile
import argparse

root=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path,default=root/'GNome.exe');args=parser.parse_args()
target=args.output.resolve();target.parent.mkdir(parents=True,exist_ok=True)
work=root/'.local/bundle';work.mkdir(parents=True,exist_ok=True)
files=[]
def add(path,name):
    files.append((path,name))
add(root/'build/native-ninja/GNomeNative.exe','Runtime/GNomeNative.exe')
for path in sorted((root/'.local/disc/G-NOME').iterdir()):
    if path.is_file():add(path,'Data/'+path.name)
for path in sorted((root/'.local/rebased').iterdir()):
    if path.is_file():add(path,'Maps/'+path.name)
library=root/'.local/assets/library'
if (library/'library.json').is_file():
    for path in sorted(library.rglob('*')):
        if path.is_file() and path.suffix.lower() in {'.jpg','.json'}:add(path,'Library/'+path.relative_to(library).as_posix())
else:print('No manual scans in .local/assets/library (tools/prepare_manual.py); the launcher will have no Manual page.',flush=True)
for project in ['pcrecomp','companion-launcher']:
    add(root/'.tools'/project/'LICENSE','Licenses/'+project+'.txt')
manifest={'format':1,'native':'Runtime/GNomeNative.exe','data':'Data','maps':'Maps','files':[]}
for path,name in files:
    manifest['files'].append({'path':name,'size':path.stat().st_size,'sha256':hashlib.file_digest(path.open('rb'),'sha256').hexdigest()})
manifest['id']=hashlib.sha256(json.dumps(manifest,sort_keys=True,separators=(',',':')).encode()).hexdigest()[:24]
manifest_path=work/'manifest.json';manifest_path.write_text(json.dumps(manifest,indent=2))
archive=work/'payload.zip'
with zipfile.ZipFile(archive,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=6,allowZip64=True) as output:
    for path,name in files:output.write(path,name)
print('Payload:',manifest['id'],len(files),'files;',archive.stat().st_size,'compressed bytes',flush=True)
subprocess.run(['dotnet','publish',str(root/'desktop/GNome.csproj'),'-c','Release','-r','win-x64','--self-contained','true',
    '-p:PublishSingleFile=true','-p:IncludeNativeLibrariesForSelfExtract=true','-p:PublishTrimmed=false',
    '-p:BundlePayloadPath='+str(archive),'-p:BundleManifestPath='+str(manifest_path),'-o',str(work/'publish')],cwd=root,check=True)
shutil.copy2(work/'publish/GNome.exe',target)
(work/'package.json').write_text(json.dumps({'bundle_id':manifest['id'],'file':target.name,'bytes':target.stat().st_size,
    'sha256':hashlib.file_digest(target.open('rb'),'sha256').hexdigest()},indent=2))
print('Ready-to-play artifact:',target,flush=True)
