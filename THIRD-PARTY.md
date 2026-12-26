# Work by others in Blockheads Vita

The MIT licence in [LICENSE](LICENSE) is for our own code and pictures. These parts keep their own licence. The icon, the start picture and the background in `own-look` belong to Majic Jungle Software and are used with the permission of its creator: they are not under the MIT licence. The signs of the buttons and the bar behind them (`own-look/signs`) were given to this project for its button hints.

**The finished app (`.vpk`) as a whole is under the GNU GPL 3**, because one of the libraries in it, SceShaccCgExt, is. In short: whoever passes the app on also has to offer the full source code. Our part is in this repository, and the exact versions of the libraries are below.

| Part | Who | Licence | Where |
| --- | --- | --- | --- |
| [vitaGL](https://github.com/Rinnegatamante/vitaGL), commit `a226645`, with our changes | Rinnegatamante | LGPL 3 | in the app; `tools/build_vitagl.sh` makes every change |
| [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK), commit `df24065` | Rinnegatamante | LGPL 3 | in the app |
| [SceShaccCgExt](https://github.com/bythos14/SceShaccCgExt), commit `1021923` | bythos14 | GPL 3 | in the app |
| [math-neon](https://github.com/Rinnegatamante/math-neon), commit `0faab81` | Lachlan Tychsen-Smith | MIT | in the app |
| [FFmpeg](https://ffmpeg.org) 7.1.1, only its AAC and MP4 parts, with one change | the FFmpeg developers | LGPL 2.1 or later | in the app; `tools/build_ffmpeg.sh` makes the change |
| [libdeflate](https://github.com/ebiggers/libdeflate) 1.23 | Eric Biggers, Google | MIT | `libs/libdeflate` |
| [FreeType](https://freetype.org) 2.13.3 | The FreeType Project | FreeType Licence | in the app |
| [libpng](http://www.libpng.org/pub/png/libpng.html) 1.6.44 | the PNG Reference Library authors | libpng | in the app |
| [zlib](https://zlib.net/) 1.3.1 | Jean-loup Gailly, Mark Adler | zlib | in the app |
| DejaVu Sans Mono, the font of the setup screen | the DejaVu Fonts team, Bitstream | Bitstream Vera licence, changes in the public domain | in the app, as pictures of its letters |
| [VitaSDK](https://vitasdk.org/): newlib, pthread-embedded, headers and tools | the VitaSDK team and others | their own free licences | in the app, and to build it |
| [kubridge](https://github.com/bythos14/kubridge), [taiHEN](https://github.com/yifanlu/taiHEN) | bythos14, yifanlu and others | their own | on your Vita, not in the app |

## reviveheads

[reviveheads](https://github.com/Harkavya/reviveheads) by Harkavya got the same Android version of the game running on 64-bit phones. Its notes showed which fixes the game's CoreFoundation and fonts need. Its licence:

```
MIT License

Copyright (c) 2026 Harkavya

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

This license covers the patches, tools and documentation in this repository only.
The Blockheads and its assets are (c) Majic Jungle / Noodlecake Studios and are not included.
```
