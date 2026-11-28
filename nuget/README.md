# Digi21.CrsKit.Native

Native libraries of [crskit](https://github.com/digi21/crskit) (coordinate reference systems and coordinate
transformations) and the EPSG database they read. The package contains no managed code; it is for wrappers that call the
C application programming interface (API) through .NET Platform Invocation Services (P/Invoke).

## Contents

| Path in the package | Content |
|---|---|
| `runtimes/win-x64/native/crskit_c.dll` | C API library for Windows x64. The C runtime is linked statically. |
| `runtimes/linux-x64/native/libcrskit_c.so` | C API library for Linux x64, built against glibc 2.28. libstdc++ and libgcc are linked statically. |
| `data/epsg.sqlite` | EPSG Geodetic Parameter Dataset as a SQLite database. |
| `buildTransitive/Digi21.CrsKit.Native.targets` | Copies `data/epsg.sqlite` to `crskit/epsg.sqlite` in the output folder and the publish folder of each project that references the package, directly or transitively, with or without a runtime identifier. |
| `include/crskit_c.h` | Declarations of the exported functions, with their contracts; reference for the wrapper author. |
| `LICENSE`, `EPSG-TERMS-OF-USE.md` | Apache-2.0 license of crskit and the terms of use of the EPSG data. |

The libraries export only functions whose names start with `crskit_`. Use `DllImport("crskit_c")`; the .NET runtime
resolves it to `crskit_c.dll` or `libcrskit_c.so`.

## Initialisation

`crskit_initialize(epsg_database_path, grid_directory_path)` opens the database and must return successfully before the application calls any function
that reads the EPSG database. A .NET application passes

```csharp
Path.Combine(AppContext.BaseDirectory, "crskit", "epsg.sqlite")
```

as `epsg_database_path`. When the environment variable `DIGI21_EPSG_SQLITE` is set and not empty, its value replaces
`epsg_database_path`. `grid_directory_path` is the folder with the NTv2 grid files; `NULL` selects the folder of the
database.

## EPSG data

The data are the EPSG Geodetic Parameter Dataset, owned by the International Association of Oil & Gas Producers (IOGP) and
used under the EPSG Terms of Use in `EPSG-TERMS-OF-USE.md`. By using this package, you accept the EPSG Terms of Use. IOGP does not endorse
crskit. `crskit_get_epsg_version` returns the dataset version of the database opened by `crskit_initialize`.
