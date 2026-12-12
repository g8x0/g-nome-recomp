"""Make a data-only PE container for host-served interface callback addresses.

Its .text stays non-executable; native32 dispatches every entry to native C.
No original code is present in this file.
"""
from pathlib import Path
import struct

root = Path(__file__).resolve().parents[1]
data = bytearray(0x1200)
data[:2] = b'MZ'
struct.pack_into('<I', data, 0x3c, 0x80)
data[0x80:0x84] = b'PE\0\0'
struct.pack_into('<HHIIIHH', data, 0x84, 0x14c, 1, 0, 0, 0, 224, 0x2102)
optional = 0x98
struct.pack_into('<H', data, optional, 0x10b)
struct.pack_into('<I', data, optional+4, 0x1000)
struct.pack_into('<I', data, optional+20, 0x1000)
struct.pack_into('<I', data, optional+28, 0x50000000)
struct.pack_into('<II', data, optional+32, 0x1000, 0x200)
struct.pack_into('<HHHHHH', data, optional+40, 4, 0, 0, 0, 4, 0)
struct.pack_into('<II', data, optional+56, 0x2000, 0x200)
struct.pack_into('<H', data, optional+68, 3)
struct.pack_into('<IIII', data, optional+72, 0x100000, 0x1000, 0x100000, 0x1000)
struct.pack_into('<I', data, optional+92, 16)
section = optional+224
data[section:section+8] = b'.text\0\0\0'
struct.pack_into('<IIII', data, section+8, 0x1000, 0x1000, 0x1000, 0x200)
struct.pack_into('<I', data, section+36, 0x60000020)
data[0x200:] = b'\xcc'*0x1000
dest = root / '.local/rebased/host-shims.dll'
dest.parent.mkdir(parents=True, exist_ok=True)
dest.write_bytes(data)
print(dest)
