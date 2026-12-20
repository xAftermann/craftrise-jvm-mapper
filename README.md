# craftrise-jvm-mapper

Runtime JNI/reflection mapper for CraftRise (`craftrise.*`, `crsecond.*`, `net.minecraft.*`). Dumps resolved classes, fields, methods and block IDs to `CraftRiseMappings/`.

## Build

Requires Windows x64, MinGW-w64 (`gcc`) and Python 3:

```bat
build.bat
```

## Run

1. Open CraftRise and wait until the main menu loads (don't minimize the window).
2. Run `CRMapper.exe` as admin.
3. Outputs are saved under `CraftRiseMappings/` (`.srg`, `.json`, `.txt`).
