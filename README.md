# OpenAKAO

Tiny lib to stream AKAO files (squaresoft music/sounds on PSX).

C++ API is defined in openakao.h and C API is defined in openakao_c.h.

## Build

```sh
git submodule update --init
cmake -B .build
cmake --build .build -j3
cmake --install .build --prefix .deploy
```

## File formats

Songs are `.akaom` files, instrument banks `.akaoi` files: see
[docs/file-format.md](docs/file-format.md). `tools/akaopack.py` makes them
from the game files or from PSF rips.

## Supported Games

 - Final Fantasy VII
 - Final Fantasy VIII

## Usage

```cpp
OpenAkao akao;
akao.open("/path/to/file.akaom");
int sample_count = 1024;
int16_t data[sample_count * 2];
for (;;) {
  int read = akao.decode(data, sample_count);
  if (read < 0) {
    break; // Error
  }
  if (read == 0) {
    break; // EOF
  }
  // Use data + read
}
akao.close();
```

## Credits

Thanks to
 - Neill Corlett (author of Highly Experimental)
 - Nocash (author of psx-spx documentation and `no$psx`)
 - And all project contributors

## VLC plugin

`plugins/vlc` is a VLC 3 and 4 plugin (demuxer) playing `.akaom` files, built
apart against an installed OpenAKAO:

```
cmake -S plugins/vlc -B build-vlc -DCMAKE_PREFIX_PATH=<openakao prefix>
cmake --build build-vlc
```
