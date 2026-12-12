# Dependencies

- VitaSDK: external toolchain and platform stubs, not vendored here.
- libvita2d: renderer, image loading and shaders, MIT license by Sergi Granell
  (xerpi). License reproduced in licenses/libvita2d.txt.
- libpng, libjpeg and zlib: external toolchain dependencies with their own
  distribution licenses.
- Unicorn, PyYAML and Pillow: optional host test dependencies, not embedded in the VPK.
- Vita3K: external emulator. Firmware must be supplied by the user.
- Shader compiler: optional external tool supplied by the developer, not
  vendored. Normal builds use hash-verified cached GXP programs. Compatible
  Cg compiler availability/terms and generated shader redistribution still
  require review before publication. The available open-shacccg build cannot
  regenerate every HDR shader currently used.

The FiveEngine project's own code and documentation are licensed under MIT;
see LICENSE. Existing third-party copyrights and license terms remain in force
and are not replaced by the project's license. This inventory does not grant
redistribution rights to private migration files, external compilers or firmware.
