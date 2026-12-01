# Test suite for xnec2c
# Defines unit tests for symbol expression evaluation

check_PROGRAMS = bin/sy_expr_test bin/sy_expr_extended_test bin/sy_fixture_test bin/sy_input_integration_test bin/sy_value_test bin/sy_load_overrides_test bin/pso_test bin/simplex_test bin/opt_simple_test bin/opt_fitness_test bin/touchstone_test bin/geometry_verify_test
TESTS = bin/sy_expr_test bin/sy_expr_extended_test bin/sy_fixture_test bin/sy_input_integration_test bin/sy_value_test bin/sy_load_overrides_test bin/pso_test bin/simplex_test bin/opt_simple_test bin/opt_fitness_test bin/touchstone_test bin/geometry_verify_test mem_array_void_test.sh

bin_sy_expr_test_SOURCES = src/sy_expr_test.c \
	src/test_stubs.c \
	$(top_srcdir)/src/sy_expr.c \
	$(top_srcdir)/src/sy_expr.h \
	$(top_srcdir)/src/console.c
bin_sy_expr_test_CPPFLAGS = -I$(top_srcdir)/src $(GTK_CFLAGS)
bin_sy_expr_test_LDADD = $(GTK_LIBS) -lm

bin_sy_expr_extended_test_SOURCES = src/sy_expr_extended_test.c \
	src/test_stubs.c \
	$(top_srcdir)/src/sy_expr.c \
	$(top_srcdir)/src/sy_expr.h \
	$(top_srcdir)/src/console.c
bin_sy_expr_extended_test_CPPFLAGS = -I$(top_srcdir)/src $(GTK_CFLAGS)
bin_sy_expr_extended_test_LDADD = $(GTK_LIBS) -lm

bin_sy_fixture_test_SOURCES = src/sy_fixture_test.c \
	src/test_stubs.c \
	$(top_srcdir)/src/sy_expr.c \
	$(top_srcdir)/src/sy_expr.h \
	$(top_srcdir)/src/console.c
bin_sy_fixture_test_CPPFLAGS = -I$(top_srcdir)/src $(GTK_CFLAGS)
bin_sy_fixture_test_LDADD = $(GTK_LIBS) -lm

bin_sy_value_test_SOURCES = src/sy_value_test.c \
	src/test_stubs.c \
	$(top_srcdir)/src/sy_expr.c \
	$(top_srcdir)/src/sy_expr.h \
	$(top_srcdir)/src/console.c
bin_sy_value_test_CPPFLAGS = -I$(top_srcdir)/src $(GTK_CFLAGS)
bin_sy_value_test_LDADD = $(GTK_LIBS) -lm

bin_sy_load_overrides_test_SOURCES = src/sy_load_overrides_test.c \
	src/test_stubs.c \
	$(top_srcdir)/src/sy_expr.c \
	$(top_srcdir)/src/sy_expr.h \
	$(top_srcdir)/src/console.c
bin_sy_load_overrides_test_CPPFLAGS = -I$(top_srcdir)/src $(GTK_CFLAGS)
bin_sy_load_overrides_test_LDADD = $(GTK_LIBS) -lm

# Integration test calls Read_Geometry/Read_Commands from input.c to verify full file loading with SY cards
# Links against actual input.c and all dependencies to test real file parsing
# Stubs provide minimal implementations for GUI/runtime functions not needed by parsing
# utils.c excluded due to Stop/Notice conflict with stubs
bin_sy_input_integration_test_SOURCES = src/sy_input_integration_test.c \
	src/integration_test_stubs.c \
	$(top_srcdir)/src/sy_expr.c \
	$(top_srcdir)/src/input.c \
	$(top_srcdir)/src/deck/deck_check.c \
	$(top_srcdir)/src/deck/deck_mnemonic.c \
	$(top_srcdir)/src/deck/deck_problem.c \
	$(top_srcdir)/src/deck/deck_text.c \
	$(top_srcdir)/src/shared.c \
	$(top_srcdir)/src/console.c \
	$(top_srcdir)/src/geometry.c \
	$(top_srcdir)/src/mathlib.c \
	$(top_srcdir)/src/matrix.c \
	$(top_srcdir)/src/calculations.c \
	$(top_srcdir)/src/network.c \
	$(top_srcdir)/src/ground.c \
	$(top_srcdir)/src/somnec.c \
	$(top_srcdir)/src/radiation.c \
	$(top_srcdir)/src/fields.c \
	$(top_srcdir)/src/mem/mem.c \
	$(top_srcdir)/src/mem/mem_track.c
bin_sy_input_integration_test_CPPFLAGS = -I$(top_srcdir)/src $(GTK_CFLAGS) $(GMODULE_CFLAGS)
bin_sy_input_integration_test_LDADD = $(GTK_LIBS) $(GMODULE_LIBS) -lm

bin_pso_test_SOURCES = src/pso_test.c \
	src/optimizer_test_stubs.c \
	$(top_srcdir)/src/optimizers/particleswarm.c \
	$(top_srcdir)/src/optimizers/particleswarm_engine.c \
	$(top_srcdir)/src/console.c \
	$(top_srcdir)/src/mem/mem.c \
	$(top_srcdir)/src/mem/mem_track.c
bin_pso_test_CPPFLAGS = -I$(top_srcdir)/src -I$(top_srcdir)/src/optimizers $(GTK_CFLAGS) $(GSL_CFLAGS)
bin_pso_test_LDADD = $(GTK_LIBS) $(GSL_LIBS) -lm

bin_simplex_test_SOURCES = src/simplex_test.c \
	src/optimizer_test_stubs.c \
	$(top_srcdir)/src/optimizers/simplex.c \
	$(top_srcdir)/src/optimizers/simplex_engine.c \
	$(top_srcdir)/src/console.c \
	$(top_srcdir)/src/mem/mem.c \
	$(top_srcdir)/src/mem/mem_track.c
bin_simplex_test_CPPFLAGS = -I$(top_srcdir)/src -I$(top_srcdir)/src/optimizers $(GTK_CFLAGS) $(GSL_CFLAGS)
bin_simplex_test_LDADD = $(GTK_LIBS) $(GSL_LIBS) -lm

bin_opt_simple_test_SOURCES = src/opt_simple_test.c \
	src/optimizer_test_stubs.c \
	$(top_srcdir)/src/optimizers/opt_simple.c \
	$(top_srcdir)/src/optimizers/opt_simple_var.c \
	$(top_srcdir)/src/optimizers/opt_simple_engine.c \
	$(top_srcdir)/src/optimizers/optimizer.c \
	$(top_srcdir)/src/optimizers/simplex.c \
	$(top_srcdir)/src/optimizers/simplex_engine.c \
	$(top_srcdir)/src/optimizers/particleswarm.c \
	$(top_srcdir)/src/optimizers/particleswarm_engine.c \
	$(top_srcdir)/src/console.c \
	$(top_srcdir)/src/mem/mem.c \
	$(top_srcdir)/src/mem/mem_track.c
bin_opt_simple_test_CPPFLAGS = -I$(top_srcdir)/src -I$(top_srcdir)/src/optimizers $(GTK_CFLAGS) $(GSL_CFLAGS)
bin_opt_simple_test_LDADD = $(GTK_LIBS) $(GSL_LIBS) -lm

bin_opt_fitness_test_SOURCES = src/opt_fitness_test.c \
	src/optimizer_test_stubs.c \
	$(top_srcdir)/src/optimizers/opt_fitness.c \
	$(top_srcdir)/src/console.c \
	$(top_srcdir)/src/mem/mem.c \
	$(top_srcdir)/src/mem/mem_track.c
bin_opt_fitness_test_CPPFLAGS = -I$(top_srcdir)/src -I$(top_srcdir)/src/optimizers $(GTK_CFLAGS)
bin_opt_fitness_test_LDADD = $(GTK_LIBS) -lm

# Touchstone export test drives meas_calc() and meas_write_format() against
# synthetic NEC results, then decodes the emitted columns per the Touchstone
# spec.  Links the real measurement and layout sources so the test and the
# export share one definition of every column.
bin_touchstone_test_SOURCES = src/touchstone_test.c \
	src/touchstone_test_stubs.c \
	src/touchstone_test_stubs.h \
	$(top_srcdir)/src/touchstone.c \
	$(top_srcdir)/src/touchstone.h \
	$(top_srcdir)/src/measurements.c \
	$(top_srcdir)/src/measurements.h \
	$(top_srcdir)/src/shared.c \
	$(top_srcdir)/src/console.c \
	$(top_srcdir)/src/mem/mem.c \
	$(top_srcdir)/src/mem/mem_track.c
bin_touchstone_test_CPPFLAGS = -I$(top_srcdir)/src $(GTK_CFLAGS) $(GMODULE_CFLAGS)
bin_touchstone_test_LDADD = $(GTK_LIBS) $(GMODULE_LIBS) -lm

# Geometry verification test drives verify_segments() over two-wire layouts
# whose end gap straddles the connection threshold and the near-miss window.
# Links geometry.c with only the globals, console, and memory sources it
# uses; the integration stubs supply Stop() and the backtrace hooks.
bin_geometry_verify_test_SOURCES = src/geometry_verify_test.c \
	src/integration_test_stubs.c \
	$(top_srcdir)/src/geometry.c \
	$(top_srcdir)/src/geometry.h \
	$(top_srcdir)/src/deck/deck_mnemonic.c \
	$(top_srcdir)/src/deck/deck_problem.c \
	$(top_srcdir)/src/deck/deck_text.c \
	$(top_srcdir)/src/shared.c \
	$(top_srcdir)/src/console.c \
	$(top_srcdir)/src/mem/mem.c \
	$(top_srcdir)/src/mem/mem_track.c
bin_geometry_verify_test_CPPFLAGS = -I$(top_srcdir)/src $(GTK_CFLAGS) $(GMODULE_CFLAGS)
bin_geometry_verify_test_LDADD = $(GTK_LIBS) $(GMODULE_LIBS) -lm

AM_TESTS_ENVIRONMENT = CC='$(CC)'; export CC;

dist_check_SCRIPTS = mem_array_void_test.sh

EXTRA_DIST = fixtures src

CLEANFILES = *.log logs/*.log
