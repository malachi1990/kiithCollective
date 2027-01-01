# Third-Party Libraries

This project makes use of the following third-party libraries

## SDL2 

The Simple DirectMedia Layer (SDL) library is licensed under the LGPL.
It is a key component of this project and the foundation for cross-platform compatibility.
The source code to SDL is available at

- http://www.libsdl.org/

## FFmpeg

FFmpeg libraries provide Bink movie demuxing/decoding, timing, and video pixel
conversion. FFmpeg is generally available under LGPL 2.1 or later, but the
effective license depends on build options and external libraries.

- Project: https://ffmpeg.org/
- Source: https://github.com/FFmpeg/FFmpeg
- License overview: https://github.com/FFmpeg/FFmpeg/blob/master/LICENSE.md

## stb headers

`src/ThirdParty/stb` contains single-header libraries from the stb project.
Their dual MIT/public-domain notices are embedded in the source headers.

- https://github.com/nothings/stb

## Custom Planet Textures (`CustomAssets/Derelicts/`)

- **`Earth.png`**: Derived from **NASA's Blue Marble: Next Generation** dataset
  (MODIS / Terra satellite, Public Domain).
  Credit: **Reto Stöckli, NASA Earth Observatory (NASA Goddard Space Flight Center)**.

- All other planets were sourced from Solar System Scope via Wikimedia Commons under the CC BY 4.0 license. All images were resized from the original.
- Neptune - https://commons.wikimedia.org/wiki/File:Solarsystemscope_texture_2k_neptune.jpg
- Mercury - https://commons.wikimedia.org/wiki/File:Solarsystemscope_texture_2k_mercury.jpg
- Saturn - https://www.solarsystemscope.com/textures/download/8k_saturn.jpg
- Uranus  - https://commons.wikimedia.org/wiki/File:Solarsystemscope_texture_2k_uranus.jpg
- Venus - https://commons.wikimedia.org/wiki/File:Solarsystemscope_texture_2k_venus_atmosphere.jpg
- Mars - https://www.solarsystemscope.com/textures/download/2k_mars.jpg 
- Saturn_ring.png - https://commons.wikimedia.org/wiki/File:Solarsystemscope_texture_8k_saturn_ring_alpha.png

Source: https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/base-map/

Solar System Scope, CC BY 4.0, via Wikimedia Commons


- ** These assets were generated :**
  `Neptune_ring.png`, 
- `Uranus_ring.png`.
