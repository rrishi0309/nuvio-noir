# Nuvio Noir credits

Built by Rishi.

[Better Stremio / Origin](https://github.com/betterstremio/origin) is the work of nesgarbo and the [Origin contributors](https://github.com/betterstremio/origin/graphs/contributors). Origin builds on the native [Stremio Origin](https://github.com/stremio-origin/webos) app and the [Samsung backend](https://github.com/stremio-origin/tizen).

Watch Together adapts [Better Stremio’s room support](https://github.com/betterstremio/origin/pull/329). The [webOS fork by kbarni05](https://github.com/kbarni05/webos) inspired replay with captions, dialogue search and saved scenes.

[Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy) contributed ideas for webOS playback and the legacy Tizen host. The account and collections design comes from [NuvioTVSmart](https://github.com/NuvioMedia/NuvioTVSmart).

[Nuvio Engine](https://github.com/NuvioMedia/nuvio-engine), libtorrent and Boost handle P2P. FFmpeg and libdovi handle audio conversion, remuxing and Dolby Vision. See the [native library notices](../third_party/licenses/README.txt) and the [Rust dependencies included with libdovi](../third_party/licenses/dovi).

The interface uses SDL2, FreeType, HarfBuzz, FriBidi, libass, libwebp, zlib, cJSON, stb and qrcodegen. Thanks to the authors of Onest, Atkinson Hyperlegible, Noto Sans Arabic and Unicode CLDR, to Kenney for [Interface Sounds](https://kenney.nl/assets/interface-sounds), and to rdev for [liquid-glass-react](https://github.com/rdev/liquid-glass-react), which the glass effects draw on. [Font notices](../assets/fonts)

Networking and cryptography use curl, platform TLS or Mbed TLS and OpenSSL, crypto-algorithms and micro-ecc. Other targets use AndroidX Media3 / ExoPlayer and AndroidX Annotation, mpv, ANGLE, MinGW-w64 and winpthreads, and the Vulkan loader. The Apple TV port also links libplacebo, MoltenVK and their dependencies. [Complete library notices](../third_party/licenses/README.txt)

Nuvio Noir is an independent, unofficial project. Nuvio, Stremio, Dolby Vision, Dolby Atmos and LG are trademarks of their owners.
