# External Server Minimal Template

This C17 development starter links the public renderer-free Henka runtime
from a selected local checkout. It is not the bundled dedicated-server
deployment packager.

## Configure and validate locally

```powershell
cmake -S . -B build -DHENKA_ENGINE_DIR="C:/Path/To/HenkaEngine"
cmake --build build --config Debug --target external_server_minimal
.\build\Debug\external_server_minimal.exe
```

The template disables graphical client, KTX, bundled examples, and engine
tests. It retains networking through the shared runtime.

## Distribution boundary

Keep [HENKA_TEMPLATE_LICENSE.txt](HENKA_TEMPLATE_LICENSE.txt) with copied
starter source. The build copies the selected engine's exact MIT notice to
`third_party/henka-engine/LICENSE` beside the executable and places a
`DEVELOPMENT-ONLY.txt` marker there. This is a local development/validation
output, not a verified standalone server distribution. The notice does not
establish the final linked-object inventory, applicable dependency notices,
or rights to consumer-specific assets and configuration.

Create a separate server-owned release staging directory. Verify the actual
binary, runtime dependencies, rights and notices, platform runtime servicing,
and provenance; never archive operator saves, configuration, test fixtures,
or unrelated build files by default. See `docs/compliance-and-accessibility.md`
in the engine checkout for the engine's current compliance scope and gates.
