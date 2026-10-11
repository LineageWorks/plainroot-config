# Validating theme snapshots

`plainroot-config` supplies a generic typed value tree and recursive schema
validation. These can validate a theme snapshot after a data-only theme parser
has decoded it. The API intentionally does not choose the serialization
format, translate values into widget structures, or persist user settings.

Theme schemas should be versioned and describe semantic values, including:

- a required schema version;
- semantic color roles with finite RGBA components in the inclusive range
  `0..1`;
- typography roles and positive font sizes and line heights;
- non-negative spacing and corner-radius tokens;
- non-negative motion durations and a reduced-motion policy;
- named component variants and optional overrides.

Keep palette selection (theme ID, light/dark choice, accent, and contrast
preference) in the settings service. `plainroot-ui` maps a validated theme
snapshot into its semantic theme model. If parsing or validation fails, the
consumer should retain its active snapshot or use its documented built-in
fallback.

Application Lua configuration and theme serialization have different trust
and ownership rules. A theme file must remain data-only; do not execute theme
content as Lua. When a theme format is selected, add a format-specific decoder
that builds the shared typed values and runs the same schema validation.
