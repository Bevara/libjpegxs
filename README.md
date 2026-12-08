# libjpegxs
This filter decodes JPEG XS (ISO/IEC 21122) - YUV 4:2:0, 4:2:2, 4:4:4, RGB with the reversible colour transform, grey, with or without alpha, 8 to 16 bits - found in MP4 files ('jxsm') and .jxs codestreams, to RGB.

## What it reads

JPEG XS is a low-latency, visually lossless wavelet intra codec for production links (SMPTE ST 2110-22, IPMX) and mezzanine files. The filter, `jxsdec`, takes it two ways:

| Input | How | Tag |
|---|---|---|
| `.jxs` raw codestream | whole file, decoded as a still picture (the first frame) | `<img>` |
| MP4 with the `jxsm` sample entry (ISO/IEC 21122-3) | chain link: `isobmff_1` hands over the samples | `<video>` |

| Coded layout | Output |
|---|---|
| Y'CbCr 4:2:0, 4:2:2, 4:4:4 | RGB, BT.709 video range (the codestream does not name a matrix), chroma repeated |
| RGB through the reversible colour transform (Cpih = 1) | RGB |
| with alpha (4:4:4:4, 4:2:2:4) | RGB, alpha dropped |
| grey | the value on R, G and B (not covered by the tests: SVT's encoder does not write it) |

```html
<img is="universal-img_1" src="picture.jxs" using="mm_solver_minimal_1.0.1" with="libjpegxs_1" />
<video is="universal-video_1" src="clip.mp4" using="mm_solver_1.0.8"
       with="isobmff_1;libjpegxs_1;rgbyuv_1;isobmff_1;libx264_1" controls></video>
```

The decoding is Intel's SVT-JPEG-XS (BSD-2-Clause-Patent), on its portable C paths. Its API runs the decoding stages on worker threads, which a WebAssembly side module does not have, so it is built with a small addition: a synchronous decoder calling the same stages in order on the caller's thread. On the test signals the result is the same, byte for byte, as the stock decoder with its threads, and the lossless ones give back their source picture exactly.

JPEG XS is covered by essential patents licensed through a pool: see LICENCE.

## Requirements

[CMake](https://cmake.org/) is used as a build system. To install it, follow
[Debian build instructions](developing_in_debian.md).

[Emscripten SDK](https://emscripten.org/) is required for building
WebAssembly artifacts. To install it, follow the
[Download and Install](https://emscripten.org/docs/getting_started/downloads.html)
guide:

```bash
cd $OPT

# Get the emsdk repo.
git clone https://github.com/emscripten-core/emsdk.git

# Enter that directory.
cd emsdk

# Download and install the latest SDK tools.
./emsdk install latest

# Make the "latest" SDK "active" for the current user. (writes ~/.emscripten file)
./emsdk activate latest
```

## Building the accessor

```bash
# Setup EMSDK and other environment variables. In practice EMSDK is set to be
# $OPT/emsdk.
source $OPT/emsdk/emsdk_env.sh

# Assuming you are in the root level of the cloned repo :
emcmake cmake .
emmake make
```

Once built, you can use and distribute libjpegxs_1.wasm with your universal tags.

## Documentation

For more details, please visit our documentation at https://bevara.com/documentation/develop/.
