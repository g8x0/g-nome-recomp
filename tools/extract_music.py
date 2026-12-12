"""Extract CDDA from the supplied CUE/BIN, excluding inter-track pregaps."""
import hashlib
import json
import re
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    cue = ROOT / 'G-Nome Disc Dump/G_NOME.CUE'
    tracks = []
    for line in cue.read_text().splitlines():
        match = re.search(r'TRACK (\d+) (\S+)', line)
        if match:
            tracks.append(dict(track=int(match[1]), kind=match[2]))
        match = re.search(r'INDEX (\d+) (\d+):(\d+):(\d+)', line)
        if match:
            index, minutes, seconds, frames = map(int, match.groups())
            tracks[-1][f'index{index}'] = (minutes * 60 + seconds) * 75 + frames
    raw = cue.with_suffix('.BIN')
    report = []
    # Root track names also work with upstream's HTTP fallback loader.
    dest = ROOT / '.local/disc/G-NOME'
    with raw.open('rb') as src:
        for i, track in enumerate(tracks):
            if track['kind'] != 'AUDIO':
                continue
            start = track['index1']
            end = tracks[i + 1].get('index0', tracks[i + 1]['index1']) if i + 1 < len(tracks) else raw.stat().st_size // 2352
            assert end > start
            src.seek(start * 2352)
            pcm = src.read((end - start) * 2352)
            assert len(pcm) == (end - start) * 2352
            path = dest / f'TRACK{track["track"]:02}.WAV'
            with wave.open(str(path), 'wb') as wav:
                wav.setnchannels(2)
                wav.setsampwidth(2)
                wav.setframerate(44100)
                wav.writeframes(pcm)
            with wave.open(str(path)) as check:
                assert check.getnframes() == (end - start) * 588
            report.append(dict(track=track['track'], start_sector=start, end_sector=end,
                               seconds=round((end-start)/75, 4),
                               pcm_sha256=hashlib.sha256(pcm).hexdigest(), file=str(path.relative_to(ROOT))))
    out = ROOT / '.local/analysis/music-manifest.json'
    out.write_text(json.dumps(report, indent=2))
    print(f'Extracted and validated {len(report)} tracks ({sum(t["seconds"] for t in report):.1f} seconds)')


if __name__ == '__main__':
    main()
