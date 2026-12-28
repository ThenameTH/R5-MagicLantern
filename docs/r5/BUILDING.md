# Building the EOS R5 2.2.1 firmware

## Requirements

- Linux or a compatible POSIX shell (WSL/MSYS/Git Bash works on Windows)
- `arm-none-eabi-gcc` 15.2.1 (a compatible Magic Lantern toolchain)
- GNU Make
- Python 3
- A host C compiler and the normal Magic Lantern build prerequisites

Set `ARM_BINPATH` to the directory containing the `arm-none-eabi-*` tools. `HOST_CC` and `READELF` can be overridden in the environment if needed.

## Main firmware

From the repository root:

```bash
export ARM_BINPATH=/path/to/arm-none-eabi/bin
bash tools/r5/build_main.sh
```

The script builds only the main firmware and creates:

```text
platform/R5.221/build/autoexec.bin
platform/R5.221/build/R5_221.sym
```

The optional module tree is not built or shipped for this R5 2.2.1 port. The script does not invoke the full `cam_complete` target, which would also try to build the upstream modules.

## Card package

Copy the following files to a prepared card:

```text
platform/R5.221/build/autoexec.bin    -> AUTOEXEC.BIN
platform/R5.221/build/R5_221.sym      -> ML/modules/R5_221.sym
data/fonts/cjk.rbf                    -> ML/fonts/cjk.rbf
data/fonts/ui24.rbf                   -> ML/fonts/ui24.rbf
data/fonts/ui48.rbf                   -> ML/fonts/ui48.rbf
data/languages/zh_cn.bin              -> ML/data/zh_cn.bin
ML/LUTS/*                             -> ML/LUTS/*
```

`ML/LUTS` is a user asset directory generated from the LUT library; it is not produced by the firmware build. The repository does not contain third-party LUT blobs.

