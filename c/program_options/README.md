# `bpo` — Pure C11 Port of Boost.Program_options

A zero-dependency ISO C11 implementation of **Boost.Program_options** featuring declarative option tables, composable `options_description` groups, positional arguments, subcommands, column-aligned `--help` generation, `.ini` / `KEY=VALUE` configuration files, environment variable binding, and Boost's layered `variables_map` + `notify()` model.

## Architecture & Feature Overview

1. **Declarative Option Tables & Grouped `options_description` (`bpo_desc_t`)**
   - Supports static `BPO_OPT_END`-terminated `bpo_opt_spec_t[]` arrays, explicit-length tables, and fluent builder helpers (`bpo_desc_add_flag`, `bpo_desc_add_count`, `bpo_desc_add_option`, `bpo_desc_add_group`).
   - Supports Boost's compact `"output,o"` syntax or explicit `.short_name = 'o'`, boolean switches (`--flag`, `--no-flag`, `--flag=true/false`), repeatable counter flags (`-v -v` or `-vvv`), `int64`, `uint64`, `double`, `string`, and composing/multitoken `string_list` options.
   - Semantic modifiers: `BPO_OPT_REQUIRED`, `BPO_OPT_COMPOSING`, `BPO_OPT_MULTITOKEN`, `BPO_OPT_HIDDEN`, `BPO_OPT_NEGATABLE`, `default_val`, `implicit_val`, direct `bind_ptr` C variable targets, and `notify_fn` validation callbacks.
2. **Positional Arguments & Subcommands (`bpo_pos_t`, `bpo_desc_add_subcmd`)**
   - Exact Boost `positional_options_description` positional mapping (`bpo_pos_add(&pos, "input", 1)`, `bpo_pos_add(&pos, "files", -1)`).
   - Built-in subcommand routing with per-subcommand `bpo_desc_t` + `bpo_pos_t` and fallback lookup to global root options.
3. **Automatic Column-Aligned `--help` Generation (`bpo_desc_format_help`, `bpo_desc_print_help`)**
   - Calculates aligned columns across grouped option sections and subcommands, formats `[=ARG(=IMPLICIT)]`, `(=DEFAULT)`, `[required]`, and `(env: VAR)` metadata, word-wraps descriptions to `line_width`, and hides `BPO_OPT_HIDDEN` entries.
4. **`.ini` / `KEY=VALUE` Config & Environment Variable Parsers**
   - `bpo_parse_config_str` / `bpo_parse_config_file`: parses `[section]` headers (`section.key`, plus `[<subcommand>]` routing), `#`/`;` comments, single/double-quoted strings with escapes, and exact line-numbered syntax diagnostics.
   - `bpo_parse_env` / `bpo_parse_env_custom`: resolves declarative `.env_var` bindings, automatic prefix mapping (`MYAPP_LOG_LEVEL` -> `log-level` / `log_level` / `log.level`), and custom mapper callbacks.
5. **Layered `variables_map` & Shared Allocator (`bpo_vm_t`, `booster_alloc_t`)**
   - First-stored non-defaulted source wins (`CLI > Config > Env > Default`), with `bpo_vm_count`, `bpo_vm_defaulted`, `bpo_vm_source`, `bpo_notify`, and unrecognized option collection (`BPO_STYLE_ALLOW_UNREGISTERED`).
   - Shares the standalone `booster_alloc_t` callback signature so `c/container` PMR arenas plug directly into `bpo_*_init` with zero sibling `#include` dependencies.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bpo.h` (`#define BPO_HEADER_ONLY` or `#define BPO_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbpo.so` + `include/bpo.h`

## Building & Testing

```bash
make          # Builds build/libbpo.so and generates single_header/bpo.h
make test     # Runs test suite against both libbpo.so and single_header/bpo.h
make clean    # Removes build/
```
