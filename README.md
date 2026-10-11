# plainroot-config

`plainroot-config` loads Lua 5.4 application configuration into an owned,
typed value tree and validates it against caller-owned schemas. It provides a
versioned C ABI and a small C++ RAII wrapper. The library does not own an
application's schema or persistent settings.

Lua configs run with the base, table, string, math, and UTF-8 libraries. File,
process, module-loading, debug, coroutine, and dynamic-library APIs are not
opened. `include(path)` is limited to the root configuration directory and
explicit include roots. Each load has configurable memory, instruction,
source-size, nesting, and value-count bounds.

This restricted environment reduces accidental access to host resources; it
is not a hardened sandbox for executing hostile programs. Applications should
only load configuration from locations they trust.

## Theme data

The typed-value builders and schema APIs can validate semantic theme
snapshots, including color roles, typography, spacing, radii, motion values,
and widget variants. A theme remains versioned data and does not execute Lua.
The theme serialization format is a separate decision; a future data-only
decoder can build the same values and pass them through the shared schemas.
The settings daemon remains the owner of the selected theme ID and persistent
appearance preferences, while `plainroot-ui` owns the semantic theme model.

## Build

Requires a C++23 compiler, Meson, pkg-config, and Lua 5.4 development files.

```sh
meson setup builddir
meson compile -C builddir
meson install -C builddir
```

Consumers use `dependency('plainroot-config', version: '>= 0.1.0')` in Meson.

## License

Copyright © 2026 Alexei Nasra. This project is licensed under the GNU Lesser General Public License, version 3 or any later version. See [LICENSE](LICENSE) and [COPYING](COPYING).
