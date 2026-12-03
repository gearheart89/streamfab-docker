# StreamFab Wine 11.23 runtime DLLs

These two Wine `msvcrt.dll` files are the tested 64-bit and 32-bit builds of
Wine 11.23 with `wtempnam.patch` applied. They contain Wine code, not StreamFab
code. See `COPYING.LIB` and `LICENSE` in this directory.

The source archive is the Wine project tag `wine-11.23` at
`https://github.com/wine-mirror/wine/archive/refs/tags/wine-11.23.tar.gz`,
SHA-256 `8e44c3759cf8eaf123f18b447c42afa198ffa674033408717f65f54e2ad177a6`.
Extract the archive and apply `wtempnam.patch` with `patch -p1`. The test builds
used Ubuntu 24.04, the corresponding x86-64 and i686 MinGW compilers, `make`,
`flex`, and `bison`. They configured separate source trees as follows:

```
./configure --enable-win64 --without-x --without-freetype --without-alsa --without-pulse --without-gstreamer --without-dbus --without-udev --without-usb --without-vulkan --without-opengl
make -j4 dlls/msvcrt/x86_64-windows/msvcrt.dll

./configure --enable-archs=i386 --without-x --without-freetype --without-alsa --without-pulse --without-gstreamer --without-dbus --without-udev --without-usb --without-vulkan --without-opengl
make -j2 dlls/msvcrt/i386-windows/msvcrt.dll
```

Each configure command must run in its own clean, patched source tree. Compiler
versions and build paths may affect the hashes of rebuilt debug-bearing files.
The container variant pins the matching WineHQ runtime version and verifies the
hashes of the exact DLLs that were tested before installing them.
