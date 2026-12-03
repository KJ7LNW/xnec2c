# PO catalog tooling

Apply each line when changing xgettext flags or keywords, refreshing catalogs, or running format gates.

## User-given

- Leave newly marked msgids untranslated for the single translation pass.
- Hold tests of the po scripts under `scripts/po/t/` and run them from `make check-po`; `make check` runs no `scripts/po` program.
- Leave the choice of which strings carry a quantity to the translating model; the po scripts detect no quantity strings.
- State count and plural guidance in the shared translation guide generically, deferring to each language's own count grammar.

## Model-derived

- Write doubles as `%f` in extracted format strings.
- Register a message function whose callers wrap every argument in `_()` through `--flag` alone.
- Prove a catalog change by a passing format check, an unchanged `c-format` count, and intact msgstrs.
- Extract templates with their charset header.
- Compare template statistics only against a template holding the theme descriptions.
- One classifier owns po entry state classification, `exempt` included; the po scripts filter its records by state.
- Refresh catalogs through `make -s po-refresh`.
- While new source files are untracked, build with `make -s -o potfiles-sync` and refresh with `make -s -o check-potfiles-list po-refresh`, since `potfiles-sync` rewrites `po/POTFILES.in` from tracked files; commit the new files together with `po/POTFILES.in`.
