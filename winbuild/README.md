# Native RX on Windows x64

From the repository root, in PowerShell with Python 3.14 and `curl.exe`:

```powershell
py -3.14 winbuild/bootstrap.py  # once; default E:\BichTools, override with $env:BICH_TOOLS
py -3.14 winbuild/build.py      # compile, package, offline tests
py -3.14 winbuild/test_package.py # just the isolated smoke test
```

Bootstrap extracts SHA-256-pinned MSYS2 UCRT64 packages into a dedicated tools directory. No driver installation or system PATH edits. Keep the archives to rebuild if mirrors rotate. `lock.py` is only for maintainers updating the pins from a trusted ucrt64.db. Build requires SSE4.1 on the target, as upstream does. The package uses the Windows 10/11 system Universal CRT. Python and the compiler are not runtime dependencies.

Keep `bin/droneid_rx.exe`, `hackrf_info.exe`, `hackrf_transfer.exe`, `libhackrf.dll`, `libusb-1.0.dll`, `libwinpthread-1.dll` and `libfftw3f-3.dll` together. The build traverses PE imports. The native tests stay in `winbuild/obj`; run from `native/` with `bin` on PATH. `test_empty` is built but requires the optional fixture `tests/1001_empty.cs8` to run. The whole-block `test_dsp` and overlapping-window CLI use different segmentation; counts can differ.

```powershell
bin\droneid_rx.exe --input samples\mini2_sm --format cf32 --sample-rate 50e6
bin\droneid_rx.exe --input samples\mavic_air_2 --format cf32 --sample-rate 50e6
# Optional hardware check, receive only:
bin\hackrf_info.exe
bin\droneid_rx.exe --seconds 3
```

JSON lines go to stdout; diagnostics go to stderr. Use `--input -` for a binary IQ pipe, not PowerShell text conversion. For a fixed channel use `--frequency HZ`. Use Ctrl+C or Ctrl+Break to stop a console session.

Reuse `winbuild/obj/{dsp,empty,turbo_dec,turbo_enc,turbo_rate_match}.o` (no main function) with `E:\BichTools\ucrt64\bin\gcc.exe`, `-std=gnu11 -msse4.1 -Inative -Inative/third_party/turbofec/include`, then the objects followed by `-lfftw3f -lm -pthread`. Add application-specific libraries separately. Put the toolchain bin first on PATH in that shell only.
