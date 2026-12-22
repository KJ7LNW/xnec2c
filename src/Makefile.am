## Process this file with automake to produce Makefile.in

CLEANFILES =
DISTCLEANFILES =


bin_PROGRAMS = xnec2c

xnec2c_SOURCES = \
    main.c          main.h \
    signal_handler.c signal_handler.h \
    args.c          args.h \
    branch_hints.h \
    location.h \
    mem/mem.c           mem/mem.h \
    mem/mem_track.c     mem/mem_track.h \
    mathlib.c       mathlib.h \
    measurements.c  measurements.h \
    interface.c     interface.h \
    gdk_scroll.c    gdk_scroll.h \
    callbacks.c     callbacks.h \
    console.c       console.h \
    callback_func.c callback_func.h \
    quit.c \
    calculations.c  calculations.h \
    cmnd_edit.c     cmnd_edit.h \
    geom_edit.c     geom_edit.h \
    gnuplot.c       gnuplot.h \
    touchstone.c    touchstone.h \
    rdpattern_noise_menu.c rdpattern_noise_menu.h \
    rdpattern_ui.c   rdpattern_ui.h \
    structure_canvas.c structure_canvas.h \
    structure_crnt.c structure_crnt.h \
    structure_ui.c   structure_ui.h \
    structure_view.c structure_view.h \
    window_lifecycle.c window_lifecycle.h \
    fields.c        fields.h \
    fork.c          fork.h \
    fork_teardown.c \
    geometry.c      geometry.h \
    ground.c        ground.h \
    xnec2c.c        xnec2c.h \
    freq_sweep_controls.c \
    freq_sweep_state.c \
    input.c         input.h \
    input_open.c \
    deck/deck_check.c deck/deck_check.h \
    deck/deck_mnemonic.c deck/deck_mnemonic.h \
    deck/deck_problem.c deck/deck_problem.h \
    deck/deck_problem_ui.c deck/deck_problem_ui.h \
    deck/deck_problem_ui_card_rows.c deck/deck_problem_ui_clicks.c \
    deck/deck_problem_ui_internal.h deck/deck_problem_ui_marks.c \
    deck/deck_problem_ui_pane.c \
    deck/deck_step_diag.c deck/deck_step_diag.h \
    deck/deck_text.c deck/deck_text.h \
    matrix.c        matrix.h \
    ui_style.c      ui_style.h \
    utils.c         utils.h \
    validation_dump.c validation_dump.h \
    nec2_model.c    nec2_model.h \
    network.c       network.h \
    optimize.c      optimize.h \
    plot_freqdata.h \
    freqplots/freqplots_internal.h \
    freqplots/freqplots_locus.c    freqplots/freqplots_locus.h \
    freqplots/freqplots_render.c   freqplots/freqplots_render.h \
    freqplots/freqplots_scale.c \
    freqplots/freqplots_graph.c \
    freqplots/freqplots_xy.c \
    freqplots/graphs/smith_graph.c \
    freqplots/graphs/gain_graph.c \
    freqplots/graphs/viewer_graph.c \
    freqplots/graphs/vswr_graph.c \
    freqplots/graphs/impedance_graph.c \
    freqplots/graphs/anttemp_graph.c \
    freqplots/graphs/cond_graph.c \
    freqplots/graphs/agt_graph.c \
    freqplots/freqplots_action.c \
    freqplots/freqplots_core.c \
    freqplots/freqplots_input.c \
    freqplots/freqplots_theme_menu.c \
    freqplots/freqplots_config_hooks.c \
    radiation.c     radiation.h \
    rc_config.c     rc_config.h \
    shared.c        shared.h \
    themes/theme.c  themes/theme.h \
    somnec.c        somnec.h \
    sy_expr.c       sy_expr.h \
    sy_overrides.c  sy_overrides.h \
    settings/render_settings.c settings/render_settings.h \
    settings/render_settings_common.c settings/render_settings_common.h \
    settings/render_settings_internal.h \
    settings/render_settings_general.c \
    settings/render_settings_cairo.c \
    config/widget/config_widget.c config/widget/config_widget.h \
    config/config_refresh.h \
    config/config_frequency.c config/config_frequency.h \
    config/config_preview.c config/config_preview.h \
    config/config_preview_row.c config/config_preview_row.h \
    config/widget/config_widget_field.h \
    config/widget/config_widget_priv.h \
    config/widget/config_widget_element.c config/widget/config_widget_element.h \
    config/widget/config_widget_element_sync.c \
    config/widget/config_widget_row.c config/widget/config_widget_row.h \
    config/widget/config_widget_scope.h \
    config/widget/config_widget_label.c \
    config/widget/config_widget_sync.c \
    config/widget/config_widget_walk.c \
    config/widget/config_widget_ops.c config/widget/config_widget_ops.h \
    config/widget/config_widget_ops_target.c config/widget/config_widget_ops_target.h \
    config_hooks.c config_hooks.h \
    expr_edit.c     expr_edit.h \
    opt_ui.c        opt_ui.h \
    opt_ui_internal.h \
    opt_ui_goals.c \
    opt_ui_formula.c \
    opt_ui_session.c \
    opt_file.c        opt_file.h \
    optimizers/opt_fitness.c   optimizers/opt_fitness.h \
    optimizers/opt_nec2_eval.c optimizers/opt_nec2_eval.h \
    optimizers/opt_session.c   optimizers/opt_session.h \
    optimizers/opt_simple.c    optimizers/opt_simple.h \
    optimizers/opt_simple_internal.h \
    optimizers/opt_simple_var.c \
    optimizers/opt_simple_engine.c \
    optimizers/optimizer.c     optimizers/optimizer.h \
    optimizers/optimizer_bounds.h \
    optimizers/simplex.c       optimizers/simplex.h \
    optimizers/simplex_internal.h \
    optimizers/simplex_engine.c \
    optimizers/particleswarm.c optimizers/particleswarm.h \
    optimizers/particleswarm_internal.h \
    optimizers/particleswarm_engine.c \
    view/view_core.c view/view_core.h \
    view/view_angles.c \
    view/view_drag.c \
    view/view_gtk.c \
    view/view_presets.h \
    color/color_srgb.h \
    color/color_edge.h \
    color/color_ramp.c     color/color_ramp.h \
    color/color_palette.c  color/color_palette.h \
    color/color_tone.c     color/color_tone.h \
    color/color_config_hooks.c \
    chroma/chroma_source.c   chroma/chroma_source.h \
    chroma/chroma_glyph.c    chroma/chroma_glyph.h \
    chroma/chroma.c          chroma/chroma.h \
    chroma/chroma_field.h \
    chroma/chroma_nearfield.c chroma/chroma_nearfield.h \
    chroma/chroma_farfield.c  chroma/chroma_farfield.h \
    chroma/chroma_farfield_polarization.c chroma/chroma_farfield_polarization.h \
    prerender/prerender_state.c     prerender/prerender_state.h \
    prerender/prerender_aggregate.c prerender/prerender_aggregate.h \
    prerender/prerender_rdpattern.c prerender/prerender_rdpattern.h \
    prerender/prerender_color.c     prerender/prerender_color.h \
    prerender/prerender_farfield.c  prerender/prerender_farfield.h \
    prerender/presentation_cache_key.c prerender/presentation_cache_key.h \
    prerender/prerender_patch_arrow.c prerender/prerender_patch_arrow.h \
    render/render_dispatch.c        render/render_dispatch.h \
    render/render_geometry.c        render/render_geometry.h \
    render/render_message.c         render/render_message.h \
    render/render_message_paint.c   render/render_message_paint.h \
    render/render_fit.c             render/render_fit.h \
    render/render_canvas.c          render/render_canvas.h \
    render/render_canvas_lifetime.c render/render_canvas_lifetime.h \
    render/render_canvas_surface.c  render/render_canvas_surface.h \
    render/render_redraw.c          render/render_redraw.h \
    render/render_engine.h \
    render/render_surface.h \
    render/render_surface_input.c   render/render_surface_input.h \
    render/gradient_cache.c         render/gradient_cache.h \
    render/render_image.h \
    render/render_check.c           render/render_check.h \
    render/render_structure_frame.c render/render_structure_frame.h \
    render/render_wire_radius.c     render/render_wire_radius.h \
    render/render_patch_flow.c      render/render_patch_flow.h \
    render/render_patch_flow_resolve.c render/render_patch_flow_resolve.h \
    anim/anim_phase.c        anim/anim_phase.h \
    anim/anim_class.c        anim/anim_class.h \
    anim/anim_dialog.c       anim/anim_dialog.h \
    anim/anim_phase_control.c anim/anim_phase_control.h \
    anim/structure_segment_anim.c anim/structure_segment_anim.h \
    anim/structure_patch_anim.c   anim/structure_patch_anim.h \
    anim/near_field_anim.c   anim/near_field_anim.h \
    anim/far_field_anim.c    anim/far_field_anim.h \
    cairo/cairo_draw.h \
    cairo/cairo_axes.c \
    cairo/cairo_project.c \
    cairo/cairo_farfield.c \
    cairo/cairo_scenebuffer.c cairo/cairo_scenebuffer_flush.c \
    cairo/cairo_scenebuffer.h \
    cairo/cairo_fit.c         cairo/cairo_fit.h \
    cairo/cairo_frame.c       cairo/cairo_frame.h \
    cairo/cairo_field_vectors.c \
    cairo/cairo_structure.c \
    cairo/cairo_patch_flow.c    cairo/cairo_patch_flow.h \
    common.h        editors.h \
    i18n.h

xnec2c_CPPFLAGS  =
xnec2c_CFLAGS    =
xnec2c_LDFLAGS   =
xnec2c_LDADD     =

if OSX
xnec2c_LDFLAGS += -Wl,-export_dynamic
else
xnec2c_LDFLAGS += -Wl,--export-dynamic -Wl,--as-needed
endif

# Disable warnings for overlength-strings, nothing we can do about that for GTK resources.
# Maybe some compilers can't handle the length, but gcc and clang take it fine.
# See this bug reference: https://gitlab.gnome.org/GNOME/glib/-/merge_requests/763
xnec2c_CFLAGS   += --pedantic
xnec2c_CFLAGS   +=  -Wall
xnec2c_CFLAGS   += -std=gnu11
xnec2c_CFLAGS   += -g
xnec2c_CFLAGS   += -Wformat
xnec2c_CFLAGS   += -Werror=format-security
xnec2c_CFLAGS   += -fPIC
xnec2c_CFLAGS   += -Wno-overlength-strings
xnec2c_CFLAGS   += -DGTK_DISABLE_SINGLE_INCLUDES
xnec2c_CFLAGS   += -DGDK_DISABLE_DEPRECATED
xnec2c_CFLAGS   += -DGTK_DISABLE_DEPRECATED
xnec2c_CFLAGS   += -DGSEAL_ENABLE
xnec2c_CFLAGS   += -DGDK_PIXBUF_DISABLE_DEPRECATED
xnec2c_CFLAGS   += -DG_DISABLE_DEPRECATED

xnec2c_CPPFLAGS += -DPROGRAMNAME_LOCALEDIR="\"$(PROGRAMNAME_LOCALEDIR)\""
xnec2c_CPPFLAGS += -DPACKAGE_DATA_DIR="\"$(pkgdata)\""
xnec2c_CPPFLAGS += -DPACKAGE_LOCALE_DIR="\"$(prefix)/$(DATADIRNAME)/locale\""

xnec2c_CPPFLAGS += $(GMODULE_CFLAGS)
xnec2c_LDADD    += $(GMODULE_LIBS)

xnec2c_CPPFLAGS += $(GTK_CFLAGS)
xnec2c_LDADD    += $(GTK_LIBS)

xnec2c_LDADD    += $(INTLLIBS)

xnec2c_CPPFLAGS += $(GSL_CFLAGS)
xnec2c_LDADD    += $(GSL_LIBS)
if HAVE_OPENGL
xnec2c_SOURCES += \
  opengl-engine/opengl_view_program.c opengl-engine/opengl_view_program.h \
  opengl/opengl_patch_flow.c opengl/opengl_patch_flow.h \
  opengl/opengl_state.c opengl/opengl_state.h \
  opengl/opengl_ops.c \
  settings/render_settings_opengl.c \
  opengl-engine/opengl_renderer.c opengl-engine/opengl_renderer.h \
  opengl-engine/opengl_view.c opengl-engine/opengl_view.h \
  opengl-engine/opengl_view_render.c opengl-engine/opengl_view_render.h \
  opengl-engine/opengl_view_fit.c opengl-engine/opengl_view_fit.h \
  opengl-engine/opengl_view_fit_geometry.c opengl-engine/opengl_view_fit_geometry.h \
  opengl-engine/opengl_view_scene.c opengl-engine/opengl_view_scene.h \
  opengl-engine/opengl_view_overlay.c opengl-engine/opengl_view_overlay.h \
  opengl-engine/opengl_view_msaa.c opengl-engine/opengl_view_msaa.h \
  opengl-engine/opengl_view_peel.c opengl-engine/opengl_view_peel.h \
  opengl-engine/opengl_axes.c opengl-engine/opengl_axes.h \
  opengl-engine/opengl_ground_plane.c opengl-engine/opengl_ground_plane.h \
  opengl-engine/opengl_cairo_overlay.c opengl-engine/opengl_cairo_overlay.h \
  opengl-engine/opengl_image_overlay.c opengl-engine/opengl_image_overlay.h \
  opengl-engine/opengl_cylinder.c opengl-engine/opengl_cylinder.h \
  opengl-engine/opengl_math.h \
  opengl/opengl_rdpattern.c opengl/opengl_rdpattern.h \
  opengl/opengl_rdpattern_geometry.c opengl/opengl_rdpattern_geometry.h \
  opengl/opengl_structure.c opengl/opengl_structure.h \
  opengl/opengl_structure_geometry.c opengl/opengl_structure_geometry.h \
  opengl/opengl_msaa.c opengl/opengl_msaa.h

xnec2c_CPPFLAGS += $(EPOXY_CFLAGS)
xnec2c_LDADD    += $(EPOXY_LIBS)
xnec2c_LDADD    += $(GL_LIBS)
else
xnec2c_SOURCES += \
  settings/render_settings_stubs.c
endif


########################################################################
# Build xnec2c-resources.c from xnec2c.gresource.xml and other
# resource files, including automatic dependency tracking.
########################################################################
#
# A few remarks on this, as it is neither very obvious method nor is
# it well documented on the Automake side, even though there is a nice
# writeup on Auto-Dependecy Generation on the GNU make website[1].
#
#   * We follow the Automake system of unconditionally "include"ing
#     the dependency file into the Makefile, and then providing a make
#     recipe to create the dependency file.
#
#     Unlike Automake's dependency files, which compilation writes as
#     a side effect, this one has its own rule writing the member list
#     from the manifest.  The rule depends on the manifest and on
#     Makefile.am, whose recipe sets the file's format, so GNU make
#     remakes the file and restarts after a source change to either,
#     eg a pull or branch switch changing how the file is written.
#
#   * Automake places dependency files into .deps aka $(DEPDIR).  We
#     use the same principle, but use our own XNEC2C_DEPDIR variable
#     and .xnec2c-deps directory for that. Using a subdirectory and
#     a make variable are actually required for Automake to copy the
#     "include ..." line to Makefile.in verbatim so that it can end
#     up in Makefile verbatim as well.
#
#   * Automake uses extensions like *.Po for the dependency files for
#     generating a *.o file, so using something like *.Pc for the
#     dependency file creating a *.c file is logical.
#
#     If we were using Automake's $(DEPDIR), we would need to worry
#     about name collisions of dep files, but as we are using our own
#     $(XNEC2C_DEPDIR), we can use any name and follow the Automake
#     convention.
#
#   * As xnec2c-resources.c is explicitly listed in the
#     xnec2c_SOURCES, we do not need to list it in BUILT_SOURCES.
#
#   * By default, Automake distributes the generated *.c source
#     file. However, we want builds to use the glib-compile-resources
#     which came with the glib we build against, so that the APIs/ABIs
#     are guaranteed to be compatible. The dist-hook removes the *.c
#     source file from $(distdir) before it ends up in the dist
#     tarball.
#
#     The Automake option no-dist-built-sources would change that
#     Automake behaviour for the whole package, but it was only
#     introduced in automake-1.16.4 which xnec2c cannot affort to
#     require yet, and perhaps the change should not happen for the
#     whole package.
#
# [1] https://make.mad-scientist.net/papers/advanced-auto-dependency-generation/
#
########################################################################

XNEC2C_DEPDIR = .xnec2c-deps

DISTCLEANFILES += ./$(XNEC2C_DEPDIR)/xnec2c-resources.Pc
include ./$(XNEC2C_DEPDIR)/xnec2c-resources.Pc

xnec2c_SOURCES += xnec2c-resources.c
CLEANFILES     += xnec2c-resources.c
# Name the resource source directory and the manifest listing its members.
XNEC2C_RESOURCE_DIR = $(top_srcdir)/resources
XNEC2C_RESOURCE_MANIFEST = $(XNEC2C_RESOURCE_DIR)/xnec2c.gresource.xml

# List the path of every member the manifest names, under $(XNEC2C_RESOURCE_DIR).
XNEC2C_RESOURCE_MEMBERS = $(GLIB_COMPILE_RESOURCES) --sourcedir=$(XNEC2C_RESOURCE_DIR) --generate-dependencies $(XNEC2C_RESOURCE_MANIFEST)

# Validate every XML member before it becomes resource bytes. The resource
# compiler copies each member verbatim, so a malformed member survives the
# build and fails inside gtk_builder_add_from_resource() at runtime. The
# manifest owns membership, so --generate-dependencies supplies the member
# list and the manifest heads it, being XML that ships as a member too. A
# member whose first line opens a tag is XML; the ini, css and glsl members
# open with their own comment or section syntax.
XNEC2C_RESOURCE_XML_LINT = \
	if test "x$(XMLLINT)" = xno; then \
	  echo "warning: xmllint not found, resource XML not validated"; \
	else \
	  for f in $(XNEC2C_RESOURCE_MANIFEST) \
	      `$(XNEC2C_RESOURCE_MEMBERS)`; do \
	    if $(SED) 1q $$f | grep -q '^[[:space:]]*<'; then \
	      $(XMLLINT) --noout $$f || exit 1; \
	    fi; \
	  done; \
	fi

# Reach the same validation from make check, which compiles no resources.
check-local: check-resource-xml
check-resource-xml:
	@$(XNEC2C_RESOURCE_XML_LINT)
.PHONY: check-resource-xml

# Prove every manifest member is a prerequisite of xnec2c-resources.c. make
# --what-if treats the member as just modified without touching it, and make
# --question exits 1 when that leaves xnec2c-resources.c out of date.
check-local: check-resource-deps
check-resource-deps: xnec2c-resources.c
	@members=`$(XNEC2C_RESOURCE_MEMBERS)` || exit 1; \
	failed=0; \
	for f in $$members; do \
	  $(MAKE) --no-print-directory --question --what-if=$$f xnec2c-resources.c; \
	  status=$$?; \
	  case $$status in \
	  1) : the member edit rebuilds xnec2c-resources.c ;; \
	  0) echo "check-resource-deps: err: $$f: edit leaves xnec2c-resources.c up to date (not a prerequisite)"; \
	     failed=1 ;; \
	  *) echo "check-resource-deps: err: $$f: make --question failed (status $$status)"; \
	     failed=1 ;; \
	  esac; \
	done; \
	exit $$failed
.PHONY: check-resource-deps

# Write the dependency file from the manifest's member list, naming
# xnec2c-resources.c as the rule target. The resource compiler's
# --dependency-file names the manifest, not xnec2c-resources.c, as the target.
# An empty rule per member lets a member leave the manifest without a
# missing-prerequisite error. The manifest sets the member list and
# Makefile.am sets the file's format, so a change to either rewrites it.
./$(XNEC2C_DEPDIR)/xnec2c-resources.Pc: $(XNEC2C_RESOURCE_MANIFEST) $(srcdir)/Makefile.am
	@$(MKDIR_P) $(@D)
	@members=`$(XNEC2C_RESOURCE_MEMBERS)` || exit 1; \
	{ echo xnec2c-resources.c: $$members; \
	  for f in $$members; do echo; echo "$$f:"; done; \
	} >$@-t && \
	mv -f $@-t $@

# Regenerate the resources when the manifest or any member the dependency
# file lists changes.
xnec2c-resources.c: $(XNEC2C_RESOURCE_MANIFEST)
	@$(XNEC2C_RESOURCE_XML_LINT)
	$(AM_V_GEN)$(GLIB_COMPILE_RESOURCES) --sourcedir=$(XNEC2C_RESOURCE_DIR) --target=xnec2c-resources.c --generate-source $(XNEC2C_RESOURCE_MANIFEST)

# Do not dist the generated source file so that building from tarball
# will use glib-compile-resources together with compatible libraries.
dist-hook:
	rm -f $(distdir)/xnec2c-resources.c
	@$(XNEC2C_RESOURCE_DIST)

# Copy the manifest and every member it names into the dist tree, so tarball
# builds compile the same resources a git checkout does.
XNEC2C_RESOURCE_DIST = \
	members=`$(XNEC2C_RESOURCE_MEMBERS)` || exit 1; \
	for f in $(XNEC2C_RESOURCE_MANIFEST) $$members; do \
	  case $$f in \
	  $(top_srcdir)/*) member=$${f\#$(top_srcdir)/} ;; \
	  *) echo "error: resource member $$f lies outside $(top_srcdir)" >&2; exit 1 ;; \
	  esac; \
	  $(MKDIR_P) $(top_distdir)/`dirname $$member` || exit 1; \
	  cp -p $$f $(top_distdir)/$$member || exit 1; \
	done
