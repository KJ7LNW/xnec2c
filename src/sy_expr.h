/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU Library General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 *  The official website and doumentation for xnec2c is available here:
 *    https://www.xnec2c.org/
 */

#ifndef SY_EXPR_H
#define SY_EXPR_H    1

#include <glib.h>

/* Size of a buffer holding a symbol table key, its terminator included */
#define SY_NAME_LEN 64

/* Get bounds for a symbol
 * name: symbol name
 * min: pointer to store minimum value
 * max: pointer to store maximum value
 * Returns: TRUE on success, FALSE if symbol not found or parameters NULL
 */
gboolean sy_get_bounds(const gchar *name, gdouble *min, gdouble *max);

/* Initialize symbol table and expression evaluator */
gboolean sy_init(void);

/* Cleanup symbol table and free resources */
void sy_cleanup(void);

/* Define or update a symbol with given value or expression
 * name: symbol name (will be normalized to uppercase for case-insensitive lookup)
 * value_or_expr: numeric string or expression to evaluate and store
 * Returns: TRUE on success, FALSE on error
 */
gboolean sy_define(const gchar *name, const gchar *value_or_expr);

/* Evaluate an expression and return result
 * expr: expression string (e.g., "H+fp*2", "sin(45)", "2*PI")
 * result: pointer to store evaluated result
 * Returns: TRUE on success, FALSE on error (undefined symbol, syntax error, etc.)
 */
gboolean sy_evaluate(const gchar *expr, gdouble *result);

/* Check if a field contains an expression rather than a plain number
 * field: string to check
 * Returns: TRUE if field contains expression syntax, FALSE if plain number
 */
gboolean sy_is_expression(const gchar *field);

/* Load symbol overrides from .sy file
 * filename: path to .sy file (e.g., "model.sy")
 * Returns: TRUE if file loaded, FALSE if file missing or empty
 * Silently returns FALSE if file does not exist
 * Uses pr_err for malformed lines, continues processing
 */
gboolean sy_load_overrides(const gchar *filename);

/* Callback function type for sy_foreach iteration */
typedef void (*sy_foreach_func)(const gchar *name, gdouble value,
    gboolean is_calculated, const gchar *expression,
    gdouble min_value, gdouble max_value,
    gdouble override_value, gboolean override_active,
    gboolean opt_active,
    gpointer user_data);

/* Iterate over all symbols in the symbol table
 * func: callback function called for each symbol
 * user_data: passed to callback
 */
void sy_foreach(sy_foreach_func func, gpointer user_data);

/* Set override value and active state for a symbol
 * name: symbol name
 * override_value: new override value
 * active: whether override is active
 * Returns: TRUE on success, FALSE if symbol not found
 */
gboolean sy_set_override(const gchar *name, gdouble override_value, gboolean active);

/* Read the active override superseding a symbol's definition
 * name: symbol name
 * override_value: pointer to store the value computed in place of the definition
 * defined_value: pointer to store the value the symbol's definition gives
 * Returns: TRUE when an active override supersedes the definition, FALSE when
 * none does or the symbol is not found
 */
gboolean sy_get_override(const gchar *name, gdouble *override_value,
    gdouble *defined_value);

/* Normalize a symbol name to the uppercase key the symbol table holds it by
 * name: symbol name as written
 * upper_name: buffer receiving the key, truncated to its size
 * size: size of upper_name, SY_NAME_LEN holding any key the table stores
 */
void sy_normalize_name(const gchar *name, gchar *upper_name, gsize size);

/* Set bounds for a symbol
 * name: symbol name
 * min: new minimum value
 * max: new maximum value
 * Returns: TRUE on success, FALSE if symbol not found
 */
gboolean sy_set_bounds(const gchar *name, gdouble min, gdouble max);

/* Set optimization flag for a symbol
 * name: symbol name
 * active: whether symbol is flagged for optimization
 * Returns: TRUE on success, FALSE if symbol not found
 */
gboolean sy_set_opt(const gchar *name, gboolean active);

/* Save symbol overrides to .sy file
 * filename: path to .sy file
 * Returns: TRUE on success, FALSE on error
 */
gboolean sy_save_overrides(const gchar *filename);

/* Get count of symbols in symbol table */
guint sy_get_count(void);

/* Begin accumulating expression errors instead of showing individual dialogs.
 * Nested calls increment a depth counter; errors accumulate until the
 * outermost sy_errors_discard() ends the accumulation.
 */
void sy_errors_begin(void);

/* End the accumulation sy_errors_begin() opened, discarding the errors it
 * holds; its owner reads them first through sy_errors_text().
 */
void sy_errors_discard(void);

/* Read the messages the open accumulation holds, each ending in a newline,
 * or "" when none.  The text stays valid until the accumulation ends.
 */
const char *sy_errors_text(void);

/* Evaluate an expression inside its own error accumulation.  Returns NULL
 * once it evaluates, else a newly allocated string holding the evaluator's
 * messages a newline apart, which the caller frees.
 */
gchar *sy_evaluate_collect(const gchar *expr, gdouble *result);

#endif
