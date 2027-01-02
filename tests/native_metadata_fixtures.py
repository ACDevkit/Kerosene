# Synthetic silence, encoded once using libsndfile 1.2.2. No external media or
# third-party tracks. Test playback and parsing do not require libsndfile.
import base64
import struct
import sys
import zlib
from pathlib import Path

FLAC = zlib.decompress(base64.b64decode(
    'eJxL80l0ZmBgUBJgEABSfAwMAtw7mD4wMJYzeKRbf50sdC54XVrIhdvqgQktDAwaCkA1RalpqUWpecmpCjmZSW4+js4K'
    'hnomesYKRgZGxgZmRsZAJQz/f5ySYKhnAIN1TCAeYwWEZ1kO4jEVQngMb0E85jIIZ/oMEI8lGcIrvgnisaZAeE/WgHhs'
    'uRDeXTMQjz0LwvNyBvE43CG8qRtBPE4HCI/pCIjH5QnhWceBeNx+EN4abRCPJxrC88gC8XhjILz78iAeXyiE96wVxOMP'
    'gvAKP4B4AvwQ3s0UEE+QA8LzEwTxhBghvPJuEE+YDcJ78A/EExGG8Fj2g3iiIhDe5FMgnpgshLcq4P+PKglxtv8zoSGj'
    'BgDiF3p5'
))

MP3 = zlib.decompress(base64.b64decode(
    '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'
    '10r5d+drQe/O15JiNfa/uf/fAJjM120='
))


def flac_tags(tags):
    # STREAMINFO is first, followed by the last metadata block (Vorbis comment).
    assert FLAC[:4] == b'fLaC' and FLAC[42] == 0x84
    old_len = int.from_bytes(FLAC[43:46], 'big')
    def field(value):
        data = value.encode('utf-8')
        return struct.pack('<I', len(data)) + data
    block = field('Synthetic test') + struct.pack('<I', len(tags))
    block += b''.join(field(key + '=' + value) for key, value in tags.items())
    return FLAC[:42] + b'\x84' + len(block).to_bytes(3, 'big') + block + FLAC[46+old_len:]

def mp3_tags(tags):
    def frame(key, value):
        payload = b'\x01' + value.encode('utf-16')
        return key.encode('ascii') + len(payload).to_bytes(4, 'big') + b'\0\0' + payload
    body = b''.join(frame(k,v) for k,v in tags.items())
    size = bytes((len(body) >> shift) & 127 for shift in (21,14,7,0))
    return b'ID3\x03\x00\x00' + size + body + MP3

root = Path(sys.argv[1])
root.mkdir(parents=True, exist_ok=True)
(root/'01.flac').write_bytes(flac_tags({'TITLE':'Test title \u0416','ARTIST':'Test artist'}))
(root/'01.mp3').write_bytes(mp3_tags({'TIT2':'MP3 title \u0416','TPE1':'MP3 artist'}))
(root/'Fallback Artist - Filename.flac').write_bytes(flac_tags({}))
(root/'Fallback Artist - Partial.flac').write_bytes(flac_tags({'TITLE':'Tagged title'}))

(root/'CJK song.flac').write_bytes(flac_tags({'TITLE':'\u82b1\u6708\u613f','ARTIST':'\u80e1\u590f'}))
