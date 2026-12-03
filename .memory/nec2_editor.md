# NEC2 editor card rows

Apply each line when changing how card editors or the NEC2 editor write, insert, delete, or save card rows.

## Model-derived

- Let a card editor's change reach the card lists only through Apply, OK, New's apply, or Delete Card; New creates no row, and an accepted save inserts its missing row after the selected row
- Write card rows through the shared row writers, which check the card through `deck_problem_ui_check_row()` and refuse the write on any error, removing a row they inserted; a refused OK keeps its editor open with the failing fields outlined
- Mark every card-list change that alters the deck through `nec2_editor_mark_dirty()`, the one owner of the unsaved mark and the queued auto-apply
- Close every open card editor through `card_editors_close()` before removing rows it can hold
- Treat a failed deck save as failed: reload nothing, and keep the editor's rows, its unsaved state, and the session's deck path
