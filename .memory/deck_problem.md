# Deck problems

Apply each line when adding or changing a deck check, repair, clamp, or problem report.

## User-given

- Parse as much of a deck as possible: list each problem and keep parsing past it instead of failing at the first
- Insert missing CE, GE and EN cards automatically; such structural corrections never block a load or count as problems
- Clamp a value that needs clamping automatically and report it as a warning, never a stop; the user may fix it or leave it
- Offer no quick-fix action: a fix with one answer is an automatic repair or a clamp warning
- Suppress error dialogs by the program state that makes them inappropriate, never by detecting whether the user started the action
- Model each deck surface on its counterpart in well-known IDEs, the NEC2 deck being the program under development

## Model-derived

- Grade severity as IDE diagnostics do: a lossless structural repair is logged through `deck_repair_log()` and never listed; a lossy repair or dropped content is a warning; a value NEC2 semantics default is information; a repair needing a choice is an error
- Let a clamp change what is computed, never the deck text; its warning stays listed until the card is edited
- Land structural repairs in the deck file on each editor save, auto-apply saves included
- Run every per-card check from the one check table in `src/deck/deck_check.c`, shared by the parser and the card editors' Apply
- Route deck problems to the load's problem list, never a dialog; keep `Stop()` for errors outside the deck: file I/O, computation, internal
- Check a card before its first write to global model state, so a skipped card leaves nothing behind
- Name the card holding the fault: a segment or patch problem names the card that created that element, a look-ahead failure names the card that looked ahead, and a problem naming no element names GE
- Mutate the load's problem list only on the parsing thread; never call `deck_report()` from computation-time code
- Open `input_fp` only through `deck_text_open()`, so its card table describes the current stream
