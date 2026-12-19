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

#include "sy_expr.h"
#include "shared.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>

#define DEG2RAD (M_PI / 180.0)
#define RAD2DEG (180.0 / M_PI)

/* Token types for expression parsing */
typedef enum
{
  SY_TOKEN_NUMBER = 0,
  SY_TOKEN_SYMBOL,
  SY_TOKEN_OPERATOR,
  SY_TOKEN_FUNCTION,
  SY_TOKEN_LPAREN,
  SY_TOKEN_RPAREN,
  SY_TOKEN_COMMA,
  SY_TOKEN_END
} sy_token_type_t;

/* Token structure */
typedef struct
{
  sy_token_type_t type;
  union
  {
    gdouble number;
    gchar name[32];
    gchar op;
  } value;
  gint precedence;
} sy_token_t;

/* Function dispatch entry */
typedef struct
{
  const gchar *name;
  gint arity;
  gdouble (*func1)(gdouble);
  gdouble (*func2)(gdouble, gdouble);
} sy_function_t;

/* Predefined constant entry */
typedef struct
{
  const gchar *name;
  gdouble value;
} sy_constant_t;

/* Symbol value structure
 * Stores numeric value with metadata for validation and override support
 *
 * value:           Active value used in expression evaluation
 * is_calculated:   TRUE if derived from calculation, FALSE if terminal (sy_define)
 * min_value:       Minimum allowed value (default: value * 0.5)
 * max_value:       Maximum allowed value (default: value * 2.0)
 * override_value:  Temporary override value (NaN when not active)
 *                  When not NaN, this value replaces value during evaluation
 * expression:      Source expression string for calculated symbols (empty if terminal)
 */
typedef struct
{
  gdouble value;
  gboolean is_calculated;
  gdouble min_value;
  gdouble max_value;
  gdouble override_value;
  gboolean override_active;
  gboolean opt_active;
  gchar expression[128];
} sy_value_t;

/* Symbol table stores user-defined variables */
static GHashTable *symbol_table = NULL;

/* Error accumulation state for batch expression evaluation.
 * When sy_error_depth > 0, errors append to sy_error_buf instead
 * of showing individual Stop() dialogs.
 */
static gint sy_error_depth = 0;
static GString *sy_error_buf = NULL;
static gint sy_error_count = 0;

/* sy_error_record()
 *
 * Records an expression error.  When accumulating (sy_error_depth > 0),
 * appends to the buffer its accumulation's owner reads through
 * sy_errors_text() or discards.  Otherwise calls Stop() immediately.
 */
static void
sy_error_record(const char *format, ...)
{
  char mesg[256];
  va_list args;

  va_start(args, format);
  vsnprintf(mesg, sizeof(mesg), format, args);
  va_end(args);

  if( sy_error_depth > 0 )
  {
    sy_error_count++;

    /* Cap accumulated messages to prevent unbounded growth */
    if( sy_error_count <= 10 )
    {
      g_string_append(sy_error_buf, mesg);
      g_string_append_c(sy_error_buf, '\n');
    }
    else if( sy_error_count == 11 )
    {
      g_string_append(sy_error_buf,
          _("(further errors suppressed)\n"));
    }
  }
  else
  {
    Stop(ERR_OK, "%s", mesg);
  }
}

void
sy_errors_begin(void)
{
  if( sy_error_depth == 0 )
  {
    sy_error_buf = g_string_new(NULL);
    sy_error_count = 0;
  }
  sy_error_depth++;
}

void
sy_errors_discard(void)
{
  if( sy_error_depth <= 0 )
    return;

  sy_error_depth--;

  if( sy_error_depth == 0 )
  {
    g_string_free(sy_error_buf, TRUE);
    sy_error_buf = NULL;
    sy_error_count = 0;
  }
}

/**
 * sy_errors_text() - read the messages the open accumulation holds
 *
 * Return: the messages recorded since the outermost sy_errors_begin(), each
 * ending in a newline, or "" when none; valid until the accumulation ends
 */
const char *
sy_errors_text(void)
{
  if( sy_error_depth <= 0 )
  {
    BUG("sy_errors_text() read with no accumulation open\n");
    return "";
  }

  return sy_error_buf->str;
}

/**
 * sy_evaluate_collect() - evaluate an expression inside its own error
 * accumulation, so its messages reach the caller instead of a dialog
 * @expr: expression text
 * @result: the expression's value once it evaluates
 *
 * Return: NULL once @expr evaluates, else a newly allocated string holding
 * the evaluator's messages a newline apart, which the caller frees
 */
gchar *
sy_evaluate_collect(const gchar *expr, gdouble *result)
{
  gchar *messages = NULL;

  sy_errors_begin();
  if( !sy_evaluate(expr, result) )
    messages = g_strchomp( g_strdup(sy_errors_text()) );
  else
  {
    /* The expression evaluated, recording no message */
  }
  sy_errors_discard();

  return messages;
}

/* Mathematical function implementations */
static gdouble sy_func_sin(gdouble a) { return sin(a * DEG2RAD); }
static gdouble sy_func_cos(gdouble a) { return cos(a * DEG2RAD); }
static gdouble sy_func_tan(gdouble a) { return tan(a * DEG2RAD); }
static gdouble sy_func_atn(gdouble a) { return atan(a) * RAD2DEG; }
static gdouble sy_func_sqr(gdouble a) { return sqrt(a); }
static gdouble sy_func_exp(gdouble a) { return exp(a); }
static gdouble sy_func_log(gdouble a) { return log(a); }
static gdouble sy_func_log10(gdouble a) { return log10(a); }
static gdouble sy_func_abs(gdouble a) { return fabs(a); }
static gdouble sy_func_sgn(gdouble a) { return (a > 0.0) - (a < 0.0); }
static gdouble sy_func_int(gdouble a) { return round(a); }
static gdouble sy_func_fix(gdouble a) { return trunc(a); }
static gdouble sy_func_mod(gdouble a, gdouble b) { return fmod(a, b); }
static gdouble sy_func_max(gdouble a, gdouble b) { return fmax(a, b); }
static gdouble sy_func_min(gdouble a, gdouble b) { return fmin(a, b); }

/* Function dispatch table at file top after includes */
static const sy_function_t sy_functions[] =
{
  { "SIN",   1, sy_func_sin,   NULL },
  { "COS",   1, sy_func_cos,   NULL },
  { "TAN",   1, sy_func_tan,   NULL },
  { "ATN",   1, sy_func_atn,   NULL },
  { "SQR",   1, sy_func_sqr,   NULL },
  { "EXP",   1, sy_func_exp,   NULL },
  { "LOG",   1, sy_func_log,   NULL },
  { "LOG10", 1, sy_func_log10, NULL },
  { "ABS",   1, sy_func_abs,   NULL },
  { "SGN",   1, sy_func_sgn,   NULL },
  { "INT",   1, sy_func_int,   NULL },
  { "FIX",   1, sy_func_fix,   NULL },
  { "MOD",   2, NULL, sy_func_mod },
  { "MAX",   2, NULL, sy_func_max },
  { "MIN",   2, NULL, sy_func_min },
  { NULL,    0, NULL, NULL }
};

/* Predefined constants table at file top */
static const sy_constant_t sy_constants[] =
{
  { "PI",     3.14159265358979323846 },
  { "MM",     1.0E-3 },
  { "CM",     1.0E-2 },
  { "IN",     2.54E-2 },
  { "FT",     0.3048 },
  { "PF",     1.0E-12 },
  { "NF",     1.0E-9 },
  { "UF",     1.0E-6 },
  { "NH",     1.0E-9 },
  { "UH",     1.0E-6 },
  { "AWG_0",  0.00412623 },
  { "AWG_1",  0.00367411 },
  { "AWG_2",  0.00327152 },
  { "AWG_3",  0.00291338 },
  { "AWG_4",  0.00259461 },
  { "AWG_5",  0.00231013 },
  { "AWG_6",  0.00205740 },
  { "AWG_7",  0.00183261 },
  { "AWG_8",  0.00163195 },
  { "AWG_9",  0.00145288 },
  { "AWG_10", 0.00129413 },
  { "AWG_11", 0.00115189 },
  { "AWG_12", 0.00102616 },
  { "AWG_13", 0.00091440 },
  { "AWG_14", 0.00081407 },
  { "AWG_15", 0.00072517 },
  { "AWG_16", 0.00064516 },
  { "AWG_17", 0.00057531 },
  { "AWG_18", 0.00051308 },
  { "AWG_19", 0.00045720 },
  { "AWG_20", 0.00040640 },
  { NULL,     0.0 }
};

/* Operator table - single source of truth for operator properties
 * Defines precedence, associativity, and evaluation for all operators
 * Precedence hierarchy: add/sub (10), mult/div (20), unary (25), power (30)
 */
typedef struct
{
  gchar op;
  gint precedence;
  gboolean right_assoc;
  gdouble (*eval)(gdouble, gdouble);
} sy_operator_t;

static gdouble sy_op_add(gdouble a, gdouble b) { return a + b; }
static gdouble sy_op_sub(gdouble a, gdouble b) { return a - b; }
static gdouble sy_op_mul(gdouble a, gdouble b) { return a * b; }
static gdouble sy_op_div(gdouble a, gdouble b) { return a / b; }
static gdouble sy_op_pow(gdouble a, gdouble b) { return pow(a, b); }

static const sy_operator_t sy_operators[] =
{
  { '+', 10, FALSE, sy_op_add },
  { '-', 10, FALSE, sy_op_sub },
  { '*', 20, FALSE, sy_op_mul },
  { '/', 20, FALSE, sy_op_div },
  { '^', 30, TRUE,  sy_op_pow },
  { '\0', 0, FALSE, NULL }
};

/* Lookup operator in table */
static const sy_operator_t *
sy_lookup_operator(gchar op)
{
  gint i;

  for( i = 0; sy_operators[i].op != '\0'; i++ )
  {
    if( sy_operators[i].op == op )
      return &sy_operators[i];
  }

  return NULL;
}

/* Get operator precedence from table */
static gint
sy_get_precedence(gchar op)
{
  const sy_operator_t *entry;

  entry = sy_lookup_operator(op);
  if( entry != NULL )
    return entry->precedence;
  else
    return 0;
}

/* Check if operator is right-associative from table */
static gboolean
sy_is_right_assoc(gchar op)
{
  const sy_operator_t *entry;

  entry = sy_lookup_operator(op);
  if( entry != NULL )
    return entry->right_assoc;
  else
    return FALSE;
}

/* Character class helper functions for expression parsing and validation
 * These replace open-coded character checks with named, readable functions
 */

/* Operator characters in expressions */
static inline gboolean is_sy_operator(gchar c) {
  return strchr("+-*/^", c) != NULL;
}

/* Characters that start a number */
static inline gboolean is_sy_number_start(gchar c) {
  return g_ascii_isdigit(c) || c == '.';
}

/* Characters that start an identifier */
static inline gboolean is_sy_ident_start(gchar c) {
  return g_ascii_isalpha(c) || c == '_';
}

/* Characters within an identifier */
static inline gboolean is_sy_ident_char(gchar c) {
  return g_ascii_isalnum(c) || c == '_';
}

/* Scientific notation exponent marker */
static inline gboolean is_sy_exponent_marker(gchar c) {
  return c == 'E' || c == 'e';
}

/* Whitespace for field separation */
static inline gboolean is_sy_whitespace(gchar c) {
  return c == ' ' || c == '\t';
}

/* Expression-only operators (not valid in plain numbers) */
static inline gboolean is_sy_expr_only_char(gchar c) {
  return strchr("*/^()", c) != NULL;
}

/* Sign characters (context-dependent: unary or binary) */
static inline gboolean is_sy_sign(gchar c) {
  return c == '+' || c == '-';
}

/* Normalize name to uppercase for case-insensitive lookup
 * Rationale: 4nec2 specification requires case-insensitive symbol and function names
 * for compatibility with existing antenna modeling files
 */
void
sy_normalize_name(const gchar *name, gchar *upper_name, gsize size)
{
  gchar *temp;

  temp = g_ascii_strup(name, -1);
  g_strlcpy(upper_name, temp, size);
  g_free(temp);
}

/* Lookup constant by name (case-insensitive) */
static gboolean
sy_lookup_constant(const gchar *name, gdouble *value)
{
  gchar upper_name[32];
  gint i;

  sy_normalize_name(name, upper_name, sizeof(upper_name));

  for( i = 0; sy_constants[i].name != NULL; i++ )
  {
    if( strcmp(upper_name, sy_constants[i].name) == 0 )
    {
      *value = sy_constants[i].value;
      return TRUE;
    }
  }

  return FALSE;
}

/* Lookup function by name (case-insensitive) */
static const sy_function_t *
sy_lookup_function(const gchar *name)
{
  gchar upper_name[32];
  gint j;

  sy_normalize_name(name, upper_name, sizeof(upper_name));

  for( j = 0; sy_functions[j].name != NULL; j++ )
  {
    if( strcmp(upper_name, sy_functions[j].name) == 0 )
      return &sy_functions[j];
  }

  return NULL;
}

/* Tokenize expression string into array of tokens
 * Recognizes: numbers, identifiers, operators, parentheses, commas
 * Numbers support scientific notation (e.g., 1.5E-3)
 * Uses else-if chain for mutual exclusivity and compiler optimization
 */
static GArray *
sy_tokenize(const gchar *expr)
{
  GArray *tokens;
  sy_token_t token;
  const gchar *p;
  gchar *endptr;
  gchar buf[32];
  gint buf_idx;

  tokens = g_array_new(FALSE, FALSE, sizeof(sy_token_t));
  p = expr;

  while( *p != '\0' )
  {
    if( is_sy_whitespace(*p) )
    {
      p++;
    }
    else if( is_sy_number_start(*p) )
    {
      token.type = SY_TOKEN_NUMBER;
      token.value.number = Strtod((gchar *)p, &endptr);
      token.precedence = 0;
      g_array_append_val(tokens, token);
      p = endptr;
    }
    else if( is_sy_ident_start(*p) )
    {
      buf_idx = 0;
      while( is_sy_ident_char(*p) && buf_idx < 31 )
      {
        buf[buf_idx++] = *p++;
      }
      buf[buf_idx] = '\0';

      if( sy_lookup_function(buf) != NULL )
      {
        token.type = SY_TOKEN_FUNCTION;
        g_strlcpy(token.value.name, buf, sizeof(token.value.name));
        token.precedence = 0;
        g_array_append_val(tokens, token);
      }
      else
      {
        token.type = SY_TOKEN_SYMBOL;
        g_strlcpy(token.value.name, buf, sizeof(token.value.name));
        token.precedence = 0;
        g_array_append_val(tokens, token);
      }
    }
    else if( is_sy_operator(*p) )
    {
      /* Operator handling with unary minus/plus transformation
       *
       * Unary minus transformed to (-1) * operand with context-dependent precedence
       * Context determines precedence:
       *   - At start/after '('/after ',': 25 (between mult and power) for -2^2 = -(2^2) = -4
       *   - After binary operator: 35 (above power) for 2^-3 = 2^((-1)*3) = 0.125
       * Unary context: at start, after operators, after '(', after ','
       */
      gboolean is_unary = FALSE;
      gboolean after_operator = FALSE;
      sy_token_t *prev;

      if( tokens->len == 0 )
      {
        is_unary = TRUE;
      }
      else
      {
        prev = &g_array_index(tokens, sy_token_t, tokens->len - 1);
        if( prev->type == SY_TOKEN_OPERATOR ||
            prev->type == SY_TOKEN_LPAREN ||
            prev->type == SY_TOKEN_COMMA )
        {
          is_unary = TRUE;
          if( prev->type == SY_TOKEN_OPERATOR )
            after_operator = TRUE;
        }
      }

      if( is_unary && is_sy_sign(*p) )
      {
        if( *p == '-' )
        {
          gint unary_prec;

          if( after_operator )
            unary_prec = 35;
          else
            unary_prec = 25;

          token.type = SY_TOKEN_NUMBER;
          token.value.number = -1.0;
          token.precedence = 0;
          g_array_append_val(tokens, token);

          token.type = SY_TOKEN_OPERATOR;
          token.value.op = '*';
          token.precedence = unary_prec;
          g_array_append_val(tokens, token);
        }

        p++;
      }
      else
      {
        token.type = SY_TOKEN_OPERATOR;
        token.value.op = *p;
        token.precedence = sy_get_precedence(*p);
        g_array_append_val(tokens, token);
        p++;
      }
    }
    else if( *p == '(' )
    {
      token.type = SY_TOKEN_LPAREN;
      token.precedence = 0;
      g_array_append_val(tokens, token);
      p++;
    }
    else if( *p == ')' )
    {
      token.type = SY_TOKEN_RPAREN;
      token.precedence = 0;
      g_array_append_val(tokens, token);
      p++;
    }
    else if( *p == ',' )
    {
      token.type = SY_TOKEN_COMMA;
      token.precedence = 0;
      g_array_append_val(tokens, token);
      p++;
    }
    else
    {
      sy_error_record(_("Expression syntax error: unexpected character"));
      g_array_free(tokens, TRUE);
      return NULL;
    }
  }

  token.type = SY_TOKEN_END;
  token.precedence = 0;
  g_array_append_val(tokens, token);

  return tokens;
}

/* Convert infix token array to RPN using Shunting-yard algorithm
 * Dijkstra's algorithm for parsing mathematical expressions
 * Handles operator precedence and right-associativity of exponentiation
 * Allocates copies of tokens for output queue since input array will be freed
 */
static GQueue *
sy_infix_to_rpn(GArray *tokens)
{
  GQueue *output;
  GQueue *operators;
  sy_token_t *token;
  sy_token_t *op_token;
  sy_token_t *token_copy;
  guint i;

  output = g_queue_new();
  operators = g_queue_new();

  for( i = 0; i < tokens->len; i++ )
  {
    token = &g_array_index(tokens, sy_token_t, i);

    if( token->type == SY_TOKEN_NUMBER || token->type == SY_TOKEN_SYMBOL )
    {
      token_copy = g_new(sy_token_t, 1);
      *token_copy = *token;
      g_queue_push_tail(output, token_copy);
    }
    else if( token->type == SY_TOKEN_FUNCTION )
    {
      token_copy = g_new(sy_token_t, 1);
      *token_copy = *token;
      g_queue_push_head(operators, token_copy);
    }
    else if( token->type == SY_TOKEN_COMMA )
    {
      while( !g_queue_is_empty(operators) )
      {
        op_token = (sy_token_t *)g_queue_peek_head(operators);
        if( op_token->type == SY_TOKEN_LPAREN )
          break;
        else
        {
          g_queue_pop_head(operators);
          g_queue_push_tail(output, op_token);
        }
      }
    }
    else if( token->type == SY_TOKEN_OPERATOR )
    {
      while( !g_queue_is_empty(operators) )
      {
        op_token = (sy_token_t *)g_queue_peek_head(operators);
        if( op_token->type != SY_TOKEN_OPERATOR )
          break;
        else
        {
          if( sy_is_right_assoc(token->value.op) )
          {
            if( op_token->precedence > token->precedence )
            {
              g_queue_pop_head(operators);
              g_queue_push_tail(output, op_token);
            }
            else
              break;
          }
          else
          {
            if( op_token->precedence >= token->precedence )
            {
              g_queue_pop_head(operators);
              g_queue_push_tail(output, op_token);
            }
            else
              break;
          }
        }
      }

      token_copy = g_new(sy_token_t, 1);
      *token_copy = *token;
      g_queue_push_head(operators, token_copy);
    }
    else if( token->type == SY_TOKEN_LPAREN )
    {
      token_copy = g_new(sy_token_t, 1);
      *token_copy = *token;
      g_queue_push_head(operators, token_copy);
    }
    else if( token->type == SY_TOKEN_RPAREN )
    {
      while( !g_queue_is_empty(operators) )
      {
        op_token = (sy_token_t *)g_queue_peek_head(operators);
        if( op_token->type == SY_TOKEN_LPAREN )
        {
          g_queue_pop_head(operators);
          g_free(op_token);
          break;
        }
        else
        {
          g_queue_pop_head(operators);
          g_queue_push_tail(output, op_token);
        }
      }

      if( !g_queue_is_empty(operators) )
      {
        op_token = (sy_token_t *)g_queue_peek_head(operators);
        if( op_token->type == SY_TOKEN_FUNCTION )
        {
          g_queue_pop_head(operators);
          g_queue_push_tail(output, op_token);
        }
      }
    }
    else if( token->type == SY_TOKEN_END )
    {
      break;
    }
    else
    {
      sy_error_record(_("Expression parsing error: unexpected token"));
      g_queue_free(output);
      g_queue_free(operators);
      return NULL;
    }
  }

  while( !g_queue_is_empty(operators) )
  {
    op_token = (sy_token_t *)g_queue_pop_head(operators);
    if( op_token->type == SY_TOKEN_LPAREN || op_token->type == SY_TOKEN_RPAREN )
    {
      sy_error_record(_("Expression error: mismatched parentheses"));
      g_free(op_token);
      g_queue_free_full(output, g_free);
      g_queue_free_full(operators, g_free);
      return NULL;
    }
    else
      g_queue_push_tail(output, op_token);
  }

  g_queue_free(operators);
  return output;
}

/* Get effective value from symbol structure
 * Returns override_value if override_active, otherwise value
 */
static gdouble
sy_get_value(const sy_value_t *val)
{
  return val->override_active ? val->override_value : val->value;
}

/* Evaluate RPN expression from queue
 * Uses value stack to process numbers, operators, and functions
 * Looks up symbols from symbol table and constants from constant table
 */
static gboolean
sy_evaluate_rpn(GQueue *rpn, gdouble *result)
{
  GQueue *stack;
  sy_token_t *token;
  gdouble *val1;
  gdouble *val2;
  gdouble *res;
  gdouble tmp;
  const sy_function_t *func;
  gchar upper_name[32];

  stack = g_queue_new();

  while( !g_queue_is_empty(rpn) )
  {
    token = (sy_token_t *)g_queue_pop_head(rpn);

    if( token->type == SY_TOKEN_NUMBER )
    {
      res = g_new(gdouble, 1);
      *res = token->value.number;
      g_queue_push_head(stack, res);
      g_free(token);
      continue;
    }

    if( token->type == SY_TOKEN_SYMBOL )
    {
      sy_normalize_name(token->value.name, upper_name, sizeof(upper_name));

      if( sy_lookup_constant(upper_name, &tmp) )
      {
        res = g_new(gdouble, 1);
        *res = tmp;
        g_queue_push_head(stack, res);
      }
      else
      {
        if( symbol_table == NULL )
        {
          /* NULL table is an environmental state, not a per-expression
           * error; return silently so callers handle FALSE */
          g_free(token);
          g_queue_free_full(stack, g_free);
          return FALSE;
        }
        else
        {
          sy_value_t *val_struct;

          val_struct = (sy_value_t *)g_hash_table_lookup(symbol_table, upper_name);
          if( val_struct == NULL )
          {
            gchar err_msg[128];
            snprintf(err_msg, sizeof(err_msg), _("Undefined symbol: %s"), upper_name);
            sy_error_record("%s", err_msg);
            g_free(token);
            g_queue_free_full(stack, g_free);
            return FALSE;
          }
          else
          {
            res = g_new(gdouble, 1);
            *res = sy_get_value(val_struct);
            g_queue_push_head(stack, res);
          }
        }
      }

      g_free(token);
      continue;
    }

    if( token->type == SY_TOKEN_OPERATOR )
    {
      const sy_operator_t *op_entry;

      if( g_queue_is_empty(stack) )
      {
        sy_error_record(_("Expression error: missing operand"));
        g_free(token);
        g_queue_free_full(stack, g_free);
        return FALSE;
      }

      val2 = (gdouble *)g_queue_pop_head(stack);

      if( g_queue_is_empty(stack) )
      {
        sy_error_record(_("Expression error: missing operand"));
        g_free(token);
        g_free(val2);
        g_queue_free_full(stack, g_free);
        return FALSE;
      }

      val1 = (gdouble *)g_queue_pop_head(stack);

      op_entry = sy_lookup_operator(token->value.op);
      if( op_entry == NULL )
      {
        sy_error_record(_("Unknown operator"));
        g_free(token);
        g_free(val1);
        g_free(val2);
        g_queue_free_full(stack, g_free);
        return FALSE;
      }

      res = g_new(gdouble, 1);

      if( token->value.op == '/' && *val2 == 0.0 )
      {
        sy_error_record(_("Division by zero"));
        g_free(token);
        g_free(val1);
        g_free(val2);
        g_free(res);
        g_queue_free_full(stack, g_free);
        return FALSE;
      }

      *res = op_entry->eval(*val1, *val2);
      g_free(val1);
      g_free(val2);
      g_queue_push_head(stack, res);

      g_free(token);
      continue;
    }
    else if( token->type == SY_TOKEN_FUNCTION )
    {
      func = sy_lookup_function(token->value.name);
      if( func == NULL )
      {
        gchar err_msg[128];
        snprintf(err_msg, sizeof(err_msg), _("Unknown function: %s"), token->value.name);
        sy_error_record("%s", err_msg);
        g_free(token);
        g_queue_free_full(stack, g_free);
        return FALSE;
      }
      else
      {
        if( func->arity == 1 )
        {
          if( g_queue_is_empty(stack) )
          {
            sy_error_record(_("Function error: missing argument"));
            g_free(token);
            g_queue_free_full(stack, g_free);
            return FALSE;
          }
          else
          {
            val1 = (gdouble *)g_queue_pop_head(stack);
            res = g_new(gdouble, 1);
            *res = func->func1(*val1);
            g_free(val1);
            g_queue_push_head(stack, res);
          }
        }
        else if( func->arity == 2 )
        {
          if( g_queue_is_empty(stack) )
          {
            sy_error_record(_("Function error: missing argument"));
            g_free(token);
            g_queue_free_full(stack, g_free);
            return FALSE;
          }
          else
            val2 = (gdouble *)g_queue_pop_head(stack);

          if( g_queue_is_empty(stack) )
          {
            sy_error_record(_("Function error: missing argument"));
            g_free(token);
            g_free(val2);
            g_queue_free_full(stack, g_free);
            return FALSE;
          }
          else
            val1 = (gdouble *)g_queue_pop_head(stack);

          res = g_new(gdouble, 1);
          *res = func->func2(*val1, *val2);
          g_free(val1);
          g_free(val2);
          g_queue_push_head(stack, res);
        }
        else
        {
          sy_error_record(_("Function error: invalid arity"));
          g_free(token);
          g_queue_free_full(stack, g_free);
          return FALSE;
        }
      }

      g_free(token);
      continue;
    }

    /* Totality enforcement: handle unexpected token types in RPN queue
     * Parentheses and commas should never appear in RPN output
     */
    sy_error_record(_("Expression error: unexpected token type in RPN"));
    g_free(token);
    g_queue_free_full(stack, g_free);
    return FALSE;
  }

  if( g_queue_get_length(stack) != 1 )
  {
    sy_error_record(_("Expression error: invalid result"));
    g_queue_free_full(stack, g_free);
    return FALSE;
  }
  else
  {
    val1 = (gdouble *)g_queue_pop_head(stack);
    *result = *val1;
    g_free(val1);
  }

  g_queue_free(stack);
  return TRUE;
}

/* Public interface implementations */

gboolean
sy_get_bounds(const gchar *name, gdouble *min, gdouble *max)
{
  gchar upper_name[32];
  sy_value_t *val;

  if( symbol_table == NULL )
    return FALSE;

  if( name == NULL || min == NULL || max == NULL )
    return FALSE;

  sy_normalize_name(name, upper_name, sizeof(upper_name));
  val = (sy_value_t *)g_hash_table_lookup(symbol_table, upper_name);

  if( val == NULL )
    return FALSE;

  *min = val->min_value;
  *max = val->max_value;
  return TRUE;
}

gboolean
sy_init(void)
{
  if( symbol_table != NULL )
    sy_cleanup();

  symbol_table = g_hash_table_new_full(
    g_str_hash,
    g_str_equal,
    g_free,
    g_free);

  if( symbol_table == NULL )
    return FALSE;
  else
    return TRUE;
}

void
sy_cleanup(void)
{
  if( symbol_table != NULL )
  {
    g_hash_table_destroy(symbol_table);
    symbol_table = NULL;
  }
}

gboolean
sy_define(const gchar *name, const gchar *value_or_expr)
{
  gchar *upper_name;
  gchar temp_name[64];
  sy_value_t *val_ptr;
  gdouble value;
  gboolean is_expr;

  if( symbol_table == NULL )
    return FALSE;

  sy_normalize_name(name, temp_name, sizeof(temp_name));
  is_expr = sy_is_expression(value_or_expr);

  if( is_expr )
  {
    if( !sy_evaluate(value_or_expr, &value) )
      return FALSE;
  }
  else
  {
    value = Strtod((gchar *)value_or_expr, NULL);
  }

  /* Check for existing symbol (from .sy file override load) */
  val_ptr = (sy_value_t *)g_hash_table_lookup(symbol_table, temp_name);

  if( val_ptr != NULL )
  {
    /* Symbol exists: preserve override fields, update value fields */
    val_ptr->value = value;
    val_ptr->is_calculated = is_expr;

    if( is_expr )
      g_strlcpy(val_ptr->expression, value_or_expr, sizeof(val_ptr->expression));
    else
      val_ptr->expression[0] = '\0';

    /* Apply value-based defaults if not set in .sy file */
    if( isnan(val_ptr->min_value) )
      val_ptr->min_value = value * 0.5;

    if( isnan(val_ptr->max_value) )
      val_ptr->max_value = value * 2.0;

    return TRUE;
  }

  /* New symbol: create with defaults */
  upper_name = g_strdup(temp_name);
  val_ptr = g_new(sy_value_t, 1);

  val_ptr->value = value;
  val_ptr->is_calculated = is_expr;

  if( is_expr )
    g_strlcpy(val_ptr->expression, value_or_expr, sizeof(val_ptr->expression));
  else
    val_ptr->expression[0] = '\0';

  val_ptr->min_value = value * 0.5;
  val_ptr->max_value = value * 2.0;
  val_ptr->override_value = NAN;
  val_ptr->override_active = FALSE;
  val_ptr->opt_active = FALSE;

  g_hash_table_insert(symbol_table, upper_name, val_ptr);
  return TRUE;
}

gboolean
sy_evaluate(const gchar *expr, gdouble *result)
{
  GArray *tokens;
  GQueue *rpn;
  gboolean success;

  if( expr == NULL || result == NULL )
  {
    sy_error_record(_("Invalid arguments to sy_evaluate"));
    return FALSE;
  }
  else
  {
    tokens = sy_tokenize(expr);
    if( tokens == NULL )
      return FALSE;
    else
    {
      rpn = sy_infix_to_rpn(tokens);
      g_array_free(tokens, TRUE);

      if( rpn == NULL )
        return FALSE;
      else
      {
        success = sy_evaluate_rpn(rpn, result);
        g_queue_free_full(rpn, g_free);
        return success;
      }
    }
  }
}

gboolean
sy_is_expression(const gchar *field)
{
  const gchar *p;
  gboolean in_exponent;

  if( field == NULL )
    return FALSE;
  else
  {
    p = field;
    in_exponent = FALSE;

    while( *p != '\0' )
    {
      if( is_sy_whitespace(*p) )
      {
        p++;
        continue;
      }

      if( is_sy_exponent_marker(*p) )
      {
        in_exponent = TRUE;
        p++;
        continue;
      }

      if( in_exponent && is_sy_sign(*p) )
      {
        in_exponent = FALSE;
        p++;
        continue;
      }

      if( g_ascii_isalpha((gint)*p) || *p == '_' )
        return TRUE;
      else
      {
        if( is_sy_expr_only_char(*p) )
          return TRUE;
        else
        {
          p++;
          in_exponent = FALSE;
        }
      }
    }

    return FALSE;
  }
}

/* sy_load_overrides()
 *
 * Load symbol override values from .sy file
 * Format: VARNAME: min_value=X max_value=Y override_value=Z override_active=N
 * Creates partial sy_value_t entries with value=NAN for later sy_define() merge
 */
gboolean
sy_load_overrides(const gchar *filename)
{
  FILE *fp;
  char line[512];
  char name[64];
  char upper_name[64];
  char *colon, *p, *eq;
  sy_value_t *val_ptr;
  gchar *key_name;
  int count = 0;

  if( filename == NULL )
    return FALSE;

  fp = fopen(filename, "r");
  if( fp == NULL )
    return FALSE;

  if( symbol_table == NULL )
  {
    fclose(fp);
    return FALSE;
  }

  while( fgets(line, sizeof(line), fp) != NULL )
  {
    /* Skip empty lines and comments */
    p = line;
    while( isspace((int)*p) )
      p++;

    if( *p == '\0' || *p == '#' )
      continue;

    /* Find colon separating name from key=value pairs */
    colon = strchr(p, ':');
    if( colon == NULL )
    {
      pr_err("malformed line (no colon): %s", line);
      continue;
    }

    /* Extract symbol name */
    size_t name_len = (size_t)(colon - p);
    if( name_len >= sizeof(name) )
      name_len = sizeof(name) - 1;

    memcpy(name, p, name_len);
    name[name_len] = '\0';

    /* Trim trailing whitespace from name */
    while( name_len > 0 && isspace((int)name[name_len - 1]) )
      name[--name_len] = '\0';

    sy_normalize_name(name, upper_name, sizeof(upper_name));

    /* Create partial sy_value_t with NAN sentinels for unset fields */
    val_ptr = g_new(sy_value_t, 1);
    val_ptr->value = NAN;
    val_ptr->is_calculated = FALSE;
    val_ptr->expression[0] = '\0';
    val_ptr->min_value = NAN;
    val_ptr->max_value = NAN;
    val_ptr->override_value = NAN;
    val_ptr->override_active = FALSE;
    val_ptr->opt_active = FALSE;

    /* Parse key=value pairs after colon */
    p = colon + 1;

    while( *p != '\0' )
    {
      while( isspace((int)*p) )
        p++;

      if( *p == '\0' )
        break;

      eq = strchr(p, '=');
      if( eq == NULL )
        break;

      /* Extract key */
      size_t key_len = (size_t)(eq - p);
      char key[32];
      if( key_len >= sizeof(key) )
        key_len = sizeof(key) - 1;

      memcpy(key, p, key_len);
      key[key_len] = '\0';

      /* Extract value */
      p = eq + 1;
      char *val_end = p;

      while( *val_end != '\0' && !isspace((int)*val_end) )
        val_end++;

      char val_str[64];
      size_t val_len = (size_t)(val_end - p);
      if( val_len >= sizeof(val_str) )
        val_len = sizeof(val_str) - 1;

      memcpy(val_str, p, val_len);
      val_str[val_len] = '\0';
      p = val_end;

      /* Assign to appropriate field */
      if( strcmp(key, "min_value") == 0 )
        val_ptr->min_value = Strtod(val_str, NULL);
      else if( strcmp(key, "max_value") == 0 )
        val_ptr->max_value = Strtod(val_str, NULL);
      else if( strcmp(key, "override_value") == 0 )
        val_ptr->override_value = Strtod(val_str, NULL);
      else if( strcmp(key, "override_active") == 0 )
        val_ptr->override_active = (atoi(val_str) != 0);
      else if( strcmp(key, "opt_active") == 0 )
        val_ptr->opt_active = (atoi(val_str) != 0);
    }

    key_name = g_strdup(upper_name);
    g_hash_table_insert(symbol_table, key_name, val_ptr);
    count++;
  }

  fclose(fp);

  if( count > 0 )
    pr_info("Loaded %d symbol overrides from %s\n", count, filename);

  return (count > 0);
}

/* Helper struct for sy_foreach iteration */
typedef struct
{
  sy_foreach_func func;
  gpointer user_data;
} sy_foreach_data_t;

/* Hash table foreach callback wrapper */
static void
sy_foreach_wrapper(gpointer key, gpointer value, gpointer user_data)
{
  const gchar *name = (const gchar *)key;
  sy_value_t *val = (sy_value_t *)value;
  sy_foreach_data_t *data = (sy_foreach_data_t *)user_data;

  data->func(name, val->value, val->is_calculated, val->expression,
      val->min_value, val->max_value,
      val->override_value, val->override_active,
      val->opt_active,
      data->user_data);
}

void
sy_foreach(sy_foreach_func func, gpointer user_data)
{
  sy_foreach_data_t data;

  if( symbol_table == NULL || func == NULL )
    return;

  data.func = func;
  data.user_data = user_data;
  g_hash_table_foreach(symbol_table, sy_foreach_wrapper, &data);
}

gboolean
sy_set_override(const gchar *name, gdouble override_value, gboolean active)
{
  gchar upper_name[64];
  sy_value_t *val;

  if( symbol_table == NULL || name == NULL )
    return FALSE;

  sy_normalize_name(name, upper_name, sizeof(upper_name));
  val = (sy_value_t *)g_hash_table_lookup(symbol_table, upper_name);

  if( val == NULL )
    return FALSE;

  val->override_value = override_value;
  val->override_active = active;
  return TRUE;
}

/**
 * sy_get_override() - read the active override superseding a symbol's
 * definition
 * @name: symbol name, matched case-insensitively
 * @override_value: receives the value computed in place of the definition
 * @defined_value: receives the value the symbol's definition gives
 *
 * Return: TRUE when an active override supersedes the definition; FALSE when
 * none does or the table holds no @name, leaving both values unwritten
 */
gboolean
sy_get_override(const gchar *name, gdouble *override_value,
    gdouble *defined_value)
{
  gchar upper_name[SY_NAME_LEN];
  const sy_value_t *val;
  gboolean active;

  if( symbol_table == NULL || name == NULL )
    return FALSE;

  sy_normalize_name(name, upper_name, sizeof(upper_name));
  val = (const sy_value_t *)g_hash_table_lookup(symbol_table, upper_name);

  if( (val != NULL) && val->override_active )
  {
    *override_value = val->override_value;
    *defined_value = val->value;
    active = TRUE;
  }
  else
  {
    // Leave both values unwritten: no override supersedes the definition
    active = FALSE;
  }

  return active;
}

gboolean
sy_set_bounds(const gchar *name, gdouble min, gdouble max)
{
  gchar upper_name[64];
  sy_value_t *val;

  if( symbol_table == NULL || name == NULL )
    return FALSE;

  sy_normalize_name(name, upper_name, sizeof(upper_name));
  val = (sy_value_t *)g_hash_table_lookup(symbol_table, upper_name);

  if( val == NULL )
    return FALSE;

  val->min_value = min;
  val->max_value = max;
  return TRUE;
}

gboolean
sy_set_opt(const gchar *name, gboolean active)
{
  gchar upper_name[64];
  sy_value_t *val;

  if( symbol_table == NULL || name == NULL )
  {
    return FALSE;
  }

  sy_normalize_name(name, upper_name, sizeof(upper_name));
  val = (sy_value_t *)g_hash_table_lookup(symbol_table, upper_name);

  if( val == NULL )
  {
    return FALSE;
  }

  val->opt_active = active;
  return TRUE;
}

gboolean
sy_save_overrides(const gchar *filename)
{
  FILE *fp;
  GHashTableIter iter;
  gpointer key, value;
  int count = 0;

  if( filename == NULL || symbol_table == NULL )
    return FALSE;

  fp = fopen(filename, "w");
  if( fp == NULL )
  {
    pr_err("cannot open %s for writing: %s\n",
           filename, strerror(errno));
    return FALSE;
  }

  fprintf(fp, "# Symbol overrides file\n");
  fprintf(fp, "# Format: VARNAME: min_value=X max_value=Y override_value=Z override_active=N opt_active=N\n\n");

  g_hash_table_iter_init(&iter, symbol_table);
  while( g_hash_table_iter_next(&iter, &key, &value) )
  {
    const gchar *name = (const gchar *)key;
    sy_value_t *val = (sy_value_t *)value;

    fprintf(fp, "%s: min_value=%g max_value=%g override_value=%g override_active=%d opt_active=%d\n",
        name, val->min_value, val->max_value,
        val->override_value, val->override_active ? 1 : 0,
        val->opt_active ? 1 : 0);
    count++;
  }

  fclose(fp);
  pr_info("Saved %d symbol overrides to %s\n", count, filename);
  return TRUE;
}

guint
sy_get_count(void)
{
  if( symbol_table == NULL )
    return 0;

  return g_hash_table_size(symbol_table);
}
