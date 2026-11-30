# Build environment

Use `python tools/nexfoot.py build` to create a community firmware package.
The build wrapper compiles the application and runs the JieLi packer offline.

## Dependencies

- Python 3.10+, Git, and the Python packages in `requirements.txt`.
- Official JieLi q32s toolchain. Obtain it from
  https://doc.zh-jieli.com/Tools/zh-cn/dev_tools/dev_env/index.html.
- Windows: toolchain root normally `C:/JL/pi32`, with `bin`, `q32s-lib`, and
  `q32s-include`. Windows uses the pinned SDK's GNU make and vendor packers.
- Linux: toolchain root normally `/opt/jieli/q32s`, with `bin`, `lib`, `include`;
  GNU make and Wine are required. Raise the open-file limit if the linker asks.
- macOS: use Wine for packaging and a compatible q32s compiler for compilation.
  You can also compile in a Linux VM or container with the vendor toolchain.

On macOS/Linux, the wrapper can use a local `linux/amd64` Docker image with the
vendor Linux q32s toolchain installed at `/opt/jieli/q32s`:

```sh
python tools/nexfoot.py build --container YOUR_LOCAL_JL_IMAGE
```

Prepare the image from your own vendor toolchain installation. The wrapper
records the image ID and compiler hash. Wine performs offline packaging
on the host.

`bootstrap` fetches the public SDK commit and verifies the binary dependency
hashes. Keep the SDK cache clean and make source edits in this repository's
`apps`, `cpu`, and `include_lib` directories.

The build uses a fresh stage outside the repository. By default, a checkout
named `Nexfoot` uses the sibling directory `.Nexfoot-work`. Set
`NEXFOOT_WORKSPACE` to choose another location or run
`python tools/nexfoot.py paths` to see the resolved paths. The packager checks
the recovery reference and the size of the application image.

```sh
python tools/nexfoot.py build --toolchain C:/JL/pi32 --version my-build-1
python tools/nexfoot.py inspect dist/nexfoot-my-build-1.nexfoot
```

Packages record source, compiler, ELF, SDK, firmware, and recovery hashes.
Install a compatible q32s toolchain from JieLi. Package contents can vary with
the compiler version.

`.nexfoot` is a ZIP containing only `manifest.json` and `firmware.bin`.
Checksums verify package integrity. Use a firmware package from a source you trust.

## Antivirus detections in the SDK

Windows Defender may quarantine
`build/sdk/cpu/br23/tools/AC695X_config_tool/conf/source/tone/wtgv2_decode.exe`
as `Trojan:Win32/Kepavll!rfn`. This was observed on 2026-12-01. Defender reported
that the file never ran.

- This file is an unsigned JieLi tone converter. It decodes `.wts` prompt sounds
  for the config tool (`tone.lua`). The other `.exe` files in that folder are
  also unsigned.
- The `!rfn` suffix indicates a reputation/heuristic detection, not a specific
  malware signature. A false positive is likely, but nobody has analyzed the
  file to confirm it.
- `tools/nexfoot.py build` does not use the file. Firmware build, packaging, and
  flashing work with the file in quarantine.
- Keep the file in quarantine. Before you restore it or add a Defender exclusion,
  compare its hash with the file in the official JieLi SDK repository.

## Release logs

Release builds (`CONFIG_RELEASE_ENABLE`) compile `printf` and the `log_*`
macros out of the sources built from this repository
(`include_lib/system/debug.h`), because UART0 is disabled and the text has no
consumer. This saves about 15 KB of flash. The JL debug backend
(`CONFIG_DEBUG_ENABLE`) still initialises. Builds that enable a diagnostic UART
(`CONFIG_MD400_UART0_RX_TEST_ENABLE` or `CONFIG_MD400_BLE_ASSERT_DIAG_ENABLE`)
keep their logs. To keep them in another build, add `-DNEXFOOT_KEEP_LOGS`.
