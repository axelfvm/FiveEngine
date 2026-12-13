# Dependencies

- VitaSDK: external toolchain and platform stubs, not vendored here.
- libvita2d: renderer, image loading and shaders, MIT license by Sergi Granell
  (xerpi). License reproduced in licenses/libvita2d.txt.
- libpng, libjpeg and zlib: external toolchain dependencies with their own
  distribution licenses.
- Unicorn, PyYAML and Pillow: optional host test dependencies, not embedded in the VPK.
- Vita3K: external emulator. Firmware must be supplied by the user.
- Shader compiler: tools/cg/psp2cgc.exe (SHA-256 64abd485...3dcc5) is the
  proprietary PS Vita Cg compiler, kept in this repository at the owner's
  request so shaders can be regenerated without external setup. It is not
  covered by the FiveEngine MIT license and no redistribution right is granted
  by this repository; its terms must be reviewed before any public push or
  release. Normal builds do not need it: they use hash-verified cached GXP
  programs. FIVE_CG_COMPILER overrides the path. The open-shacccg build cannot
  regenerate every HDR shader currently used.

The FiveEngine project's own code and documentation are licensed under MIT;
see LICENSE. Existing third-party copyrights and license terms remain in force
and are not replaced by the project's license. This inventory does not grant
redistribution rights to private migration files, external compilers or firmware.
