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

/*
 * window_lifecycle: Window liveness and the order its resources release.
 *
 * One descriptor per window_t member relates the window to the builder
 * owning its widgets, the canvas presenting its frames, and the main-window
 * menu item tracking it.  The builder pointer carries the liveness: it holds
 * from creation until release, and every widget lookup resolves through it.
 */
#include "window_lifecycle.h"
#include "callbacks.h"
#include "shared.h"
#include "config/widget/config_widget.h"
#include "render/render_canvas.h"
#include "gdk_scroll.h"
#include "rdpattern_ui.h"
#include "structure_view.h"
#include "view/view_core.h"

/* Signature of the main-window check menu item handler a window is tracked
 * by, held so the programmatic deactivation blocks that exact handler. */
typedef void (*window_menu_handler_t)(GtkMenuItem *menuitem, gpointer user_data);

/* The rc_config fields persisting one window's placement and size. */
typedef struct
{
  int *x;
  int *y;
  int *width;
  int *height;

} window_geom_ref_t;

/* Where a window sits when it opens without a stored origin.  A window
 * placed by its own stored origin alone names no placement. */
typedef enum
{
  WINDOW_PLACE_NONE = 0,
  WINDOW_PLACE_RIGHT,
  WINDOW_PLACE_BELOW

} window_place_t;

/* One spin button a window's view borrows: its builder id, the global
 * holding the widget, and the value-changed handler the view blocks while
 * it writes the spin. */
typedef struct
{
  const char     *name;
  GtkSpinButton **spin;
  GCallback       handler;

} window_spin_ref_t;

/* How a window's view is built: its drawing-area identity, the rotate,
 * incline and zoom spin buttons it borrows, and the callback it fires on
 * each state change. */
typedef struct
{
  view_type_t       type;
  window_spin_ref_t rotate;
  window_spin_ref_t incline;
  window_spin_ref_t zoom;
  view_observer_fn  changed_cb;

} window_view_spec_t;

/* Resources one window owns.  A window carrying no main-window menu item
 * leaves both menu members null, and a window presenting no rotatable view
 * leaves the view member null and its view_spec zeroed.  The main window,
 * which main() constructs, leaves the build member null.  Every window names
 * the menu item opening the NEC2 editor in its nec2_edit_item member. */
typedef struct
{
  GtkWidget     **window;
  GtkBuilder    **builder;
  canvas_id_t     canvas;
  view_t        **view;
  window_view_spec_t view_spec;
  const char     *menu_item;
  window_menu_handler_t menu_handler;
  const char     *nec2_edit_item;
  void          (*build)(void);
  window_geom_ref_t geom;
  window_place_t  place;

} window_desc_t;

static const window_desc_t window_desc[WINDOW_COUNT] =
{
  /* window_row() rejects WINDOW_NONE, so its row holds no resources. */
  [WINDOW_NONE] = { 0 },

  [MAIN_WINDOW] =
    { .window = &main_window, .builder = &main_window_builder,
      .canvas = CANVAS_STRUCTURE, .view = &structure_view,
      .view_spec =
        { .type = VIEW_STRUCTURE,
          .rotate = { .name = "main_rotate_spinbutton",
            .spin = &rotate_structure,
            .handler =
              G_CALLBACK(on_main_rotate_spinbutton_value_changed) },
          .incline = { .name = "main_incline_spinbutton",
            .spin = &incline_structure,
            .handler =
              G_CALLBACK(on_main_incline_spinbutton_value_changed) },
          .zoom = { .name = "main_zoom_spinbutton",
            .spin = &structure_zoom,
            .handler =
              G_CALLBACK(on_main_zoom_spinbutton_value_changed) },
          .changed_cb = structure_view_changed_cb },
      .nec2_edit_item = "nec2_edit",
      .geom = { .x = &rc_config.main_x, .y = &rc_config.main_y,
                .width = &rc_config.main_width,
                .height = &rc_config.main_height } },
  [FREQPLOTS_WINDOW] =
    { .window = &freqplots_window, .builder = &freqplots_window_builder,
      .canvas = CANVAS_FREQPLOTS, .menu_item = "main_freqplots",
      .menu_handler = on_main_freqplots_activate,
      .nec2_edit_item = "freqplots_nec2_edit",
      .build = freqplots_window_build,
      .geom = { .x = &rc_config.freqplots_x, .y = &rc_config.freqplots_y,
                .width = &rc_config.freqplots_width,
                .height = &rc_config.freqplots_height },
      .place = WINDOW_PLACE_RIGHT },
  [RDPATTERN_WINDOW] =
    { .window = &rdpattern_window, .builder = &rdpattern_window_builder,
      .canvas = CANVAS_RDPATTERN, .view = &rdpattern_view,
      .view_spec =
        { .type = VIEW_RDPATTERN,
          .rotate = { .name = "rdpattern_rotate_spinbutton",
            .spin = &rotate_rdpattern,
            .handler =
              G_CALLBACK(on_rdpattern_rotate_spinbutton_value_changed) },
          .incline = { .name = "rdpattern_incline_spinbutton",
            .spin = &incline_rdpattern,
            .handler =
              G_CALLBACK(on_rdpattern_incline_spinbutton_value_changed) },
          .zoom = { .name = "rdpattern_zoom_spinbutton",
            .spin = &rdpattern_zoom,
            .handler =
              G_CALLBACK(on_rdpattern_zoom_spinbutton_value_changed) },
          .changed_cb = rdpattern_view_changed_cb },
      .menu_item = "main_rdpattern",
      .menu_handler = on_main_rdpattern_activate,
      .nec2_edit_item = "rdpattern_nec2_edit",
      .build = rdpattern_window_build,
      .geom = { .x = &rc_config.rdpattern_x, .y = &rc_config.rdpattern_y,
                .width = &rc_config.rdpattern_width,
                .height = &rc_config.rdpattern_height },
      .place = WINDOW_PLACE_BELOW },
};

/*-----------------------------------------------------------------------*/

/**
 * window_row() - Resolve the descriptor of a window
 * @type: window whose resources are named
 *
 * Return: the descriptor, or NULL when @type names no window.
 */
static const window_desc_t *
window_row(window_t type)
{
  if( unlikely(type < MAIN_WINDOW || type >= WINDOW_COUNT) )
  {
    BUG("window type %d names no window\n", (int)type);
    return NULL;
  }

  return( &window_desc[type] );

} /* window_row() */

/*-----------------------------------------------------------------------*/

/**
 * window_deactivate_menu() - Clear the menu item tracking a window
 * @row: descriptor of the window being released
 *
 * Writes the item programmatically, so its handler is blocked across the
 * write and the destroy arm it carries serves operator interaction alone.
 */
static void
window_deactivate_menu(const window_desc_t *row)
{
  GtkWidget *item;

  if( row->menu_item == NULL )
    return;

  item = Builder_Get_Object( main_window_builder, row->menu_item );

  SIGNAL_BLOCK( item, row->menu_handler );
  gtk_check_menu_item_set_active( GTK_CHECK_MENU_ITEM(item), FALSE );
  SIGNAL_UNBLOCK( item, row->menu_handler );

} /* window_deactivate_menu() */

/*-----------------------------------------------------------------------*/

/**
 * window_is_open() - Whether a window holds its widgets
 * @type: window to test
 *
 * Return: TRUE from the moment the builder is created until release.
 */
gboolean
window_is_open(window_t type)
{
  const window_desc_t *row = window_row( type );

  if( row == NULL )
    return FALSE;

  return( *row->builder != NULL );

} /* window_is_open() */

/*-----------------------------------------------------------------------*/

/**
 * window_build() - Construct a window without presenting it
 * @type: window to construct
 *
 * Runs the build function of a window holding no widgets and leaves the
 * window unmapped.  main() constructs the main window, whose row carries no
 * build function.
 *
 * Return: TRUE when the window holds its widgets and its canvas presents a
 * surface.
 */
gboolean
window_build(window_t type)
{
  const window_desc_t *row = window_row( type );

  if( row == NULL )
    return FALSE;

  /* An open window already holds its widgets */
  if( window_is_open(type) )
    return( canvas_bound(row->canvas) );

  if( unlikely(row->build == NULL) )
  {
    BUG("window %d holds no widgets and names no build function\n", (int)type);
    return FALSE;
  }

  row->build();

  return( window_is_open(type) && canvas_bound(row->canvas) );

} /* window_build() */

/*-----------------------------------------------------------------------*/

/**
 * window_builder() - Name the builder owning a window's widgets
 * @type: window whose widget lookups are resolved
 *
 * Return: the builder, or NULL while the window holds none.
 */
GtkBuilder *
window_builder(window_t type)
{
  const window_desc_t *row = window_row( type );

  if( row == NULL )
    return NULL;

  return( *row->builder );

} /* window_builder() */

/*-----------------------------------------------------------------------*/

/**
 * window_nec2_edit_item() - Name the menu item opening the NEC2 editor
 * @type: window whose menu item is addressed
 *
 * Return: the menu item, or NULL while the window holds no builder.
 */
GtkWidget *
window_nec2_edit_item(window_t type)
{
  const window_desc_t *row = window_row( type );

  if( (row == NULL) || (*row->builder == NULL) )
    return NULL;

  return( Builder_Get_Object(*row->builder, row->nec2_edit_item) );

} /* window_nec2_edit_item() */

/*-----------------------------------------------------------------------*/

/**
 * window_view() - Name the view a window rotates
 * @type: window whose view is addressed
 *
 * Return: the view, or NULL when the window presents none or holds no
 * view while closed.
 */
view_t *
window_view(window_t type)
{
  const window_desc_t *row = window_row( type );

  if( row == NULL || row->view == NULL )
    return NULL;

  return( *row->view );

} /* window_view() */

/*-----------------------------------------------------------------------*/

/**
 * window_view_row() - Resolve the descriptor of a window presenting a view
 * @type: window whose view is set up
 *
 * Return: the descriptor, or NULL when @type names no window or a window
 * presenting no rotatable view.
 */
static const window_desc_t *
window_view_row(window_t type)
{
  const window_desc_t *row = window_row( type );

  if( row == NULL )
    return NULL;

  if( unlikely(row->view == NULL) )
  {
    BUG("window %d presents no rotatable view\n", (int)type);
    return NULL;
  }

  return( row );

} /* window_view_row() */

/*-----------------------------------------------------------------------*/

/**
 * window_view_spin_resolve() - Resolve one spin button a window's view borrows
 * @builder: builder owning the window's widgets
 * @ref:     builder id of the spin button and the global receiving it
 */
static void
window_view_spin_resolve(GtkBuilder *builder, const window_spin_ref_t *ref)
{
  *ref->spin = GTK_SPIN_BUTTON( Builder_Get_Object(builder, ref->name) );

} /* window_view_spin_resolve() */

/*-----------------------------------------------------------------------*/

/**
 * window_view_spins_bind() - Bind the spin buttons a window's view borrows
 * @type: window whose spin buttons are bound
 *
 * Resolves the rotate, incline and zoom spin buttons from the window's
 * builder into the globals its descriptor names, and installs the angle
 * scroll notches on the rotate and incline spins.
 */
void
window_view_spins_bind(window_t type)
{
  const window_desc_t *row = window_view_row( type );
  const window_view_spec_t *spec;

  if( row == NULL )
    return;

  spec = &row->view_spec;
  window_view_spin_resolve( *row->builder, &spec->rotate );
  window_view_spin_resolve( *row->builder, &spec->incline );
  window_view_spin_resolve( *row->builder, &spec->zoom );

  /* Override the swept controllers on the rotation and incline spins so a
   * wheel notch moves five degrees while a trackpad frame still floors at
   * the one-degree quantum. */
  scroll_install_spin_notches( *spec->rotate.spin,  SCROLL_ANGLE_INCREMENT );
  scroll_install_spin_notches( *spec->incline.spin, SCROLL_ANGLE_INCREMENT );

} /* window_view_spins_bind() */

/*-----------------------------------------------------------------------*/

/**
 * window_view_create() - Create the view a window rotates
 * @type: window whose view is created
 *
 * Creates the view over the spin buttons window_view_spins_bind() resolved,
 * with the descriptor's change callback, binds the spin handlers the view
 * blocks while it writes its spins, and selects the configured drag mode.
 */
void
window_view_create(window_t type)
{
  const window_desc_t *row = window_view_row( type );
  const window_view_spec_t *spec;

  if( row == NULL )
    return;

  spec = &row->view_spec;
  *row->view = view_new( spec->type,
      *spec->rotate.spin, *spec->incline.spin, *spec->zoom.spin,
      spec->changed_cb, NULL );
  view_set_spin_handlers( *row->view,
      spec->rotate.handler, spec->incline.handler, spec->zoom.handler );
  view_set_drag_mode( *row->view,
      rc_config.view_drag_constrained
          ? VIEW_DRAG_CONSTRAINED : VIEW_DRAG_FREE );

} /* window_view_create() */

/*-----------------------------------------------------------------------*/

/**
 * window_canvas() - Name the canvas a window presents
 * @type: window whose canvas is named
 *
 * Return: the canvas, or CANVAS_NONE when @type names no window.
 */
canvas_id_t
window_canvas(window_t type)
{
  const window_desc_t *row = window_row( type );

  if( row == NULL )
    return CANVAS_NONE;

  return( row->canvas );

} /* window_canvas() */

/*-----------------------------------------------------------------------*/

/**
 * window_geom_size() - Read the stored size of a window
 * @type: window whose persisted size is read
 *
 * Return: the size the config fields hold, or zero dimensions when @type
 * names no window.
 */
GtkRequisition
window_geom_size(window_t type)
{
  const window_desc_t *row = window_row( type );
  GtkRequisition size = {0};

  if( row == NULL )
    return size;

  size.width = *row->geom.width;
  size.height = *row->geom.height;

  return( size );

} /* window_geom_size() */

/*-----------------------------------------------------------------------*/

/**
 * window_row_of_toplevel() - Resolve the descriptor holding a toplevel
 * @toplevel: toplevel widget matched against the descriptor table
 *
 * Matches by widget identity, so a window entering that table is
 * recognized here without a further edit.
 *
 * Return: the descriptor whose window holds @toplevel, or NULL when no
 * described window holds it.
 */
static const window_desc_t *
window_row_of_toplevel(GtkWidget *toplevel)
{
  const window_desc_t *match = NULL;

  /* A released window holds a null toplevel, as does every row of a closed
   * window, so only a live widget is matched against the table. */
  if( toplevel == NULL )
    return NULL;

  /* The scan stops at the row holding this toplevel; a row holding another
   * leaves the search running to the next. */
  for( window_t type = MAIN_WINDOW;
       (match == NULL) && (type < WINDOW_COUNT); type++ )
    match = ( *window_desc[type].window == toplevel )
      ? &window_desc[type] : NULL;

  return( match );

} /* window_row_of_toplevel() */

/*-----------------------------------------------------------------------*/

/**
 * window_from_widget() - Name the window presenting a widget
 * @widget: widget belonging to one of the described windows
 *
 * Return: the window presenting @widget, or MAIN_WINDOW when its toplevel
 * matches no row, the structure window being the one always present.
 */
window_t
window_from_widget(GtkWidget *widget)
{
  const window_desc_t *row =
      window_row_of_toplevel( gtk_widget_get_toplevel(widget) );

  if( row == NULL )
    return MAIN_WINDOW;

  return( (window_t)(row - window_desc) );

} /* window_from_widget() */

/*-----------------------------------------------------------------------*/

/**
 * window_capture_geometry() - Commit a window's placement and size
 * @toplevel: toplevel whose geometry is persisted
 *
 * Resolves the row by widget identity, so geometry arriving before the
 * window global is assigned, or from a window holding no row, writes no
 * other window's fields.  A closed window matches no row and keeps the
 * geometry it last reported.
 */
void
window_capture_geometry(GtkWidget *toplevel)
{
  const window_desc_t *row = window_row_of_toplevel( toplevel );

  if( row == NULL )
    return;

  Get_Window_Geometry( toplevel, row->geom.x, row->geom.y,
      row->geom.width, row->geom.height );

} /* window_capture_geometry() */

/*-----------------------------------------------------------------------*/

/**
 * window_default_origin() - Place a window that holds no stored origin
 * @type: window whose placement is read
 * @x: receives the horizontal origin
 * @y: receives the vertical origin
 *
 * Reads the main window as it stands rather than as it was last persisted,
 * so a window opening for the first time lands beside the main window the
 * operator sees.  An absent main window anchors nothing and leaves both
 * origins as the caller holds them.
 */
void
window_default_origin(window_t type, gint *x, gint *y)
{
  const window_desc_t *row = window_row( type );
  gint main_x, main_y, main_width, main_height;

  if( row == NULL )
    return;

  if( !Get_Window_Geometry( main_window,
        &main_x, &main_y, &main_width, &main_height ) )
    return;

  switch( row->place )
  {
    case WINDOW_PLACE_RIGHT:
      *x = main_x + main_width;
      *y = main_y;
      break;

    case WINDOW_PLACE_BELOW:
      *x = main_x;
      *y = main_y + main_height;
      break;

    case WINDOW_PLACE_NONE:
      BUG("window type %d names no default placement\n", (int)type);
      break;
  }

} /* window_default_origin() */

/*-----------------------------------------------------------------------*/

/**
 * window_present() - Map a built window at its stored geometry
 * @type: window to present
 *
 * Takes the default origin from the main window placement when the window
 * holds no stored origin, then shows the window and refreshes the window
 * titles.
 */
void
window_present(window_t type)
{
  const window_desc_t *row = window_row( type );

  if( row == NULL )
    return;

  if( *row->geom.x < 0 || *row->geom.y < 0 )
    window_default_origin( type, row->geom.x, row->geom.y );

  /* Show whether the NEC2 editor can open on the current deck */
  nec2_editor_item_sync( type );

  /* Request geometry and show after all structural mutations and
   * widget state restorations so sizing is the last layout operation */
  Set_Window_Geometry( *row->window,
      *row->geom.x, *row->geom.y, *row->geom.width, *row->geom.height );
  gtk_widget_show( *row->window );
  Update_Window_Titles();

} /* window_present() */

/*-----------------------------------------------------------------------*/

/**
 * window_release() - Release the resources a destroyed window owned
 * @type: window whose toplevel is being destroyed
 *
 * Reports the window closed before releasing anything, so a callback or
 * destructor reached during release finds the builder, the toplevel and the
 * canvas all reporting closed and refreshes no freed presentation.
 */
void
window_release(window_t type)
{
  const window_desc_t *row = window_row( type );
  GtkBuilder *builder;

  if( row == NULL )
    return;

  builder = *row->builder;
  *row->builder = NULL;
  *row->window  = NULL;
  canvas_clear( row->canvas );
  kill_window   = NULL;

  /* Both verbs absorb a second release: a released window unrefs nothing
   * and its menu item already reads inactive. */
  g_clear_object( &builder );
  window_deactivate_menu( row );

} /* window_release() */

/*-----------------------------------------------------------------------*/
