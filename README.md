# plainroot-config

`plainroot-config` loads Lua 5.4 or 5.5 application configuration into an owned,
typed value tree and validates it against caller-owned schemas. Its versioned C
ABI and small C++ RAII wrapper provide one-shot loading and transactional
reload. The library does not own an application's schema or persistent
settings.

## Load Lua from an open directory

Use `Document::load_lua_at()` or `plainroot_config_document_load_lua_at_v1()`
with an open `plainroot-core` directory root to load a document and its Lua
includes. Pass a root-relative file name. Each include is resolved relative
to the source that declared it and must remain inside the same root. Leave
`include_root_count` at zero. Parsing and include limits still apply, and
cycle detection uses the identity of each opened file to recognize aliases.
The loader borrows the root during the call. Call it again to load another
snapshot from the same root.

## File watching and reload

`ReloadableDocument` (and the matching C API) watches the root configuration
file and every file loaded by `include()` through `plainroot-core`'s directory
watcher. One borrowed pollable fd aggregates the source directories. Call
`dispatch()` on the thread that created the reloadable document. Watch events
are hints; the config library applies a quiet-period debounce (150 ms by
default, configurable from 1 to 60,000 ms) before trying to load the current
sources.

After a successful load, the watcher set follows the full include dependency
graph. Replacing the root file or an included file triggers reload. If a
candidate adds an allowed include that is not present yet, the last-known-good
document remains active and the watcher tracks the attempted path so creating
the missing file can trigger another load. Missing parent directories are
tracked through their nearest existing ancestor as they are created.

An optional caller validator runs for both the initial document and each
candidate reload. A candidate replaces the active document only after Lua
loading and validation succeed. Parse, I/O, or validation failures are returned
from dispatch and leave the last valid document and generation unchanged. A
successful replacement increments the generation. Overflow notifications
trigger a full reload attempt. If a watched source directory disappears, the
document attempts a reload after the debounce and moves its watch to the
nearest existing ancestor while the source is unavailable.

The load options, including include-root strings, are copied when the watcher
is created. The validator and its user data remain caller-owned and must outlive
the reloadable document. The current document and its value views are borrowed
and remain valid until the next successful reload or destruction. Keep schema
ownership and application-specific diagnostics with the consumer.

In a poll-based application loop, combine the watch fd with the application's
other descriptors and use `next_timeout_ms()` as the debounce deadline:

```cpp
pollfd config_fd{config.notification_fd(), POLLIN, 0};
poll(&config_fd, 1, config.next_timeout_ms());

bool reloaded = false;
std::string error;
const auto result = config.dispatch(0, nullptr, &reloaded, &error);
if (result == PLAINROOT_CONFIG_RESULT_OK && reloaded) {
  // Read the new borrowed value tree and update application state.
}
```

When the app has other descriptors, pass all of them to its poll call and use
the earliest of their own deadlines and the config debounce timeout. Report a
reload error while continuing to use the active document.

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

Requires a C++23 compiler, Meson, pkg-config, Lua 5.4 or 5.5 development files, and
`plainroot-core` 0.5.0 or newer.

```sh
meson setup builddir
meson compile -C builddir
meson install -C builddir
```

Consumers use `dependency('plainroot-config', version: '>= 0.2.1')` in Meson.
The reload API requires `plainroot-core >= 0.5.0`; Meson metadata declares that
dependency.

## License

Copyright © 2026 Alexei Nasra. This project is licensed under the GNU Lesser General Public License, version 3 or any later version. See [LICENSE](LICENSE) and [COPYING](COPYING).
