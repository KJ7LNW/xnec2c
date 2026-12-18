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

#define _GNU_SOURCE
#include <ctype.h>
#include <dlfcn.h>
#include "main.h"
#include "shared.h"
#include "mathlib.h"

#define MKL_LOCKED_TOOLTIP \
  _("Linear algebra library selection.\n" \
    "Restart to change MKL threading library.")

void mathlib_mkl_set_threading_intel(mathlib_t *lib);
static void mathlib_resolve_set_threads(mathlib_t *lib);

// Legacy index mapping for backwards compatibility with integer-based configs.
// Maps old integer indices (0-11) to stable IDs.
//
// *** DO NOT MODIFY THIS MAPPING ***
//
// This mapping reflects the mathlibs[] array order at commit d67fd622
// when ID-based configuration was introduced. Integer configs written
// before this commit must map deterministically to the same libraries.
//
// New libraries added after d67fd622 are NOT included in this mapping.
// They receive IDs but have no legacy index equivalents.
//
// Modification would break backwards compatibility with existing configs.
static const char *legacy_index_to_id[] = {
	[0]  = "atlas-threaded",       // d67fd622: mathlibs[0]
	[1]  = "atlas-serial",          // d67fd622: mathlibs[1]
	[2]  = "openblas-serial",       // d67fd622: mathlibs[2]
	[3]  = "openblas-openmp",       // d67fd622: mathlibs[3]
	[4]  = "openblas-pthreads",     // d67fd622: mathlibs[4]
	[5]  = "lapacke-debian",        // d67fd622: mathlibs[5]
	[6]  = "atlas-debian",          // d67fd622: mathlibs[6]
	[7]  = "mkl-serial",            // d67fd622: mathlibs[7]
	[8]  = "mkl-tbb",               // d67fd622: mathlibs[8]
	[9]  = "mkl-intel",             // d67fd622: mathlibs[9]
	[10] = "mkl-gnu",               // d67fd622: mathlibs[10]
	[11] = "nec2-builtin",          // d67fd622: mathlibs[11]
};

#define NUM_LEGACY_INDICES \
	(sizeof(legacy_index_to_id) / sizeof(legacy_index_to_id[0]))

static mathlib_t mathlibs[] = {
	// In order of preference, xnec2c will use the first one that loads successfully by default:

	// CentOS 7: yum install atlas-devel

	// ATLAS on openSUSE is not officially supported, see https://software.opensuse.org/package/libatlas3
	// and it needs /etc/ld.so.conf.d/atlas-x86_64.conf updated to point at /usr/lib64/atlas-basic/.
	// but it was giving me an Illegal instruction error, so probably not compiled for my CPU.

	// CentOS 7 and openSUSE use the same library names:
	{.type = MATHLIB_ATLAS, .lib = "libtatlas.so.3", .name = "ATLAS, Threaded", .f_prefix = "clapack_",
		.id = "atlas-threaded"},
	{.type = MATHLIB_ATLAS, .lib = "libsatlas.so.3", .name = "ATLAS, Serial", .f_prefix = "clapack_",
		.id = "atlas-serial"},

	// CentOS 7: yum install openblas-devel # or openblas-{serial,threads,openmp}
	// openSUSE OpenBLAS: zypper install libopenblas_*0
	{.type = MATHLIB_OPENBLAS, .lib = "libopenblas.so.0,libopenblas.so,libopenblas_serial.so.0",
		.name = "OpenBLAS+LAPACKe, Serial", .f_prefix = "LAPACKE_",
		.id = "openblas-serial"},
	{.type = MATHLIB_OPENBLAS, .lib = "libopenblaso.so.0,libopenblaso.so,libopenblas_openmp.so.0",
		.name = "OpenBLAS+LAPACKe, OpenMP", .f_prefix = "LAPACKE_",
		.id = "openblas-openmp"},
	{.type = MATHLIB_OPENBLAS, .lib = "libopenblasp.so.0,libopenblasp.so,libopenblas_pthreads.so.0",
		.name = "OpenBLAS+LAPACKe, pthreads", .f_prefix = "LAPACKE_",
		.id = "openblas-pthreads"},

	// Ubuntu / Debian: apt-get install liblapacke libopenblas0-*
	// Tested Ubuntu 16.04, 18.04, 20.04, Debian 9, Debian 11
	//   Note that you may need to use `alternatives` to select your openblas implementation.
	//   Some combinations of BLAS/LAPACK may or may not work together:
	//     ~# update-alternatives --config libblas.so.3-x86_64-linux-gnu
	//     ~# update-alternatives --config liblapack.so.3-x86_64-linux-gnu
	{.type = MATHLIB_OPENBLAS, .lib = "liblapacke.so.3", .name = "Selected LAPACK+BLAS", .f_prefix = "LAPACKE_",
		.id = "lapacke-debian"},

	// MacOS 14+ MacPorts: sudo port install openblas-devel +lapack
	// Tested MacOS 26
	{.type = MATHLIB_OPENBLAS, .lib = "/opt/local/lib/libopenblas.0.3.dylib,libopenblas.dylib", .name = "OpenBLAS+LAPACKe, MacPorts", .f_prefix = "LAPACKE_",
		.id = "openblas-macos"},

	// Ubuntu / Debian: apt-get install libatlas3-base
	// Tested Ubuntu 16.04, 18.04, Debian 9, Debian 11)
	// Note: This requires the following in Debian 11 and Ubuntu 20.04:
	//   Note that you may need to use `alternatives` to select your openblas implementation:
	//     update-alternatives --config libblas.so.3-x86_64-linux-gnu
	//   Additionally, you may need to set this (or add the path to /etc/ld.so.conf.d/atlas.conf):
	//     LD_LIBRARY_PATH=/usr/lib/x86_64-linux-gnu/atlas/
	//   Without it, Ubuntu 20.04 crashes and Debian 11 gives "undefined symbol: clapack_zgetrf"
	{.type = MATHLIB_ATLAS, .lib = "liblapack_atlas.so.3", .name = "ATLAS", .f_prefix = "clapack_",
		.id = "atlas-debian"},

	// Intel
	{.type = MATHLIB_INTEL, .lib = "libmkl_rt.so", .name = "Intel MKL, Serial", .f_prefix = "LAPACKE_",
		.init = mathlib_mkl_set_threading_sequential,
		.id = "mkl-serial"},
	{.type = MATHLIB_INTEL, .lib = "libmkl_rt.so", .name = "Intel MKL, TBB Threads", .f_prefix = "LAPACKE_",
		.init = mathlib_mkl_set_threading_tbb,
		.id = "mkl-tbb"},
	{.type = MATHLIB_INTEL, .lib = "libmkl_rt.so", .name = "Intel MKL, Intel Threads", .f_prefix = "LAPACKE_",
		.init = mathlib_mkl_set_threading_intel,
		.id = "mkl-intel"},
	{.type = MATHLIB_INTEL, .lib = "libmkl_rt.so", .name = "Intel MKL, GNU Threads", .f_prefix = "LAPACKE_",
		.init = mathlib_mkl_set_threading_gnu,
		.id = "mkl-gnu"},

	// Default implementation if none of the newer libraries are found.
	{.type = MATHLIB_NEC2, .lib = "(builtin)", .name = "NEC2 Gaussian Elimination",
		.id = "nec2-builtin"},

};

mathlib_t *current_mathlib = NULL;

/**
 * mathlib_threading_t - How one family of libraries states its thread count
 * @setter: symbol of the runtime setter, NULL when the count is fixed at build
 * @env: variables the family honors, highest precedence first, NULL terminated
 */
typedef struct
{
	const char *setter;
	const char *env[4];
} mathlib_threading_t;

static const mathlib_threading_t mathlib_threading[] = {
	[MATHLIB_ATLAS] = { .setter = NULL },
	[MATHLIB_OPENBLAS] = {
		.setter = "openblas_set_num_threads",
		.env = { "OPENBLAS_NUM_THREADS", "GOTO_NUM_THREADS", "OMP_NUM_THREADS" } },
	[MATHLIB_INTEL] = {
		.setter = "MKL_Set_Num_Threads",
		.env = { "MKL_NUM_THREADS", "OMP_NUM_THREADS" } },
	[MATHLIB_NEC2] = {
		.env = { "OMP_NUM_THREADS" } },
};

_Static_assert(G_N_ELEMENTS(mathlib_threading) == MATHLIB_COUNT,
	"every library type states how its thread count is set");

// To add a new mathfunc:
//   * Update the enum in mathlib.h if the calling convention differs
//   * Add function pointer typedefs in mathlib.h
//   * Add a row here
//   * Implement the new func below to use current_mathlib.
//   * Add a prototype for the new func in mathlib.h
static char *mathfuncs[] = {
	[MATHLIB_ZGETRF] = "zgetrf",
	[MATHLIB_ZGETRS] = "zgetrs"
};

static int num_mathlibs = sizeof(mathlibs) / sizeof(mathlib_t);
static int num_mathfuncs = sizeof(mathfuncs) / sizeof(char *);

/* Engine count each benchmark progression walks, indexed by enum
 * MATHLIB_VARIED. */
static const mathlib_varied_t mathlib_varied[MATHLIB_VARIED_COUNT] = {
	[MATHLIB_VARIED_JOBS]    = { .value = &calc_data.num_jobs, .label = "-j" },
	[MATHLIB_VARIED_THREADS] = { .value = &calc_data.num_threads, .label = "--threads",
	                             .needs_setter = TRUE },
};

/* Count progression of each benchmark mode, indexed by enum MATHLIB_BENCHMARKS.
 * Each row states which count it walks, whether its first pass runs one job or
 * the -j count, and how the following passes advance the walked count. */
static const mathlib_benchmark_spec_t mathlib_benchmark_specs[MATHLIB_BENCHMARK_COUNT] = {
	[MATHLIB_BENCHMARK_PARALLEL] = { .varied = MATHLIB_VARIED_JOBS },
	[MATHLIB_BENCHMARK_SINGLE]   = { .varied = MATHLIB_VARIED_JOBS, .single_job = TRUE },
	[MATHLIB_BENCHMARK_NLOG2]    = { .varied = MATHLIB_VARIED_JOBS, .shift = 1 },
	[MATHLIB_BENCHMARK_NJ]       = { .varied = MATHLIB_VARIED_JOBS, .decrement = 1 },
	[MATHLIB_BENCHMARK_THREADS]  = { .varied = MATHLIB_VARIED_THREADS, .single_job = TRUE, .shift = 1 },
};

static const char *mathlib_benchmark_refusal(void);
static const char *mathlib_threads_benchmark_refusal(void);
static const char *mathlib_benchmark_jobs_hint(void);

/* Mathlib Benchmarks menu run items, each refused while no benchmark can run,
 * the job count walks advising while they run one job, ended by a row naming
 * no item */
static const menu_item_t mathlib_benchmark_items[] = {
	{ .item_id = "main_mathlib_benchmark_parallel", .refusal = mathlib_benchmark_refusal,
	  .hint = mathlib_benchmark_jobs_hint },
	{ .item_id = "main_mathlib_benchmark_single",   .refusal = mathlib_benchmark_refusal },
	{ .item_id = "main_mathlib_benchmark_nlog2",    .refusal = mathlib_benchmark_refusal,
	  .hint = mathlib_benchmark_jobs_hint },
	{ .item_id = "main_mathlib_benchmark_nj",       .refusal = mathlib_benchmark_refusal,
	  .hint = mathlib_benchmark_jobs_hint },
	{ .item_id = "main_mathlib_benchmark_threads",  .refusal = mathlib_threads_benchmark_refusal },
	{ .item_id = NULL,                              .refusal = NULL }
};

mathlib_t *get_mathlib_by_id(const char *id)
{
	int i;

	if (id == NULL)
		return NULL;

	for (i = 0; i < num_mathlibs; i++)
	{
		if (mathlibs[i].id != NULL && strcmp(mathlibs[i].id, id) == 0)
			return &mathlibs[i];
	}

	return NULL;
}

// Update mathlib selection: ID is authoritative.
// Copies ID string to static buffer.
// Returns 1 on success, 0 if ID not found or NULL.
static int update_mathlib_selection(char *id_field, const char *new_id)
{
	mathlib_t *lib;

	if (new_id == NULL)
		return 0;

	lib = get_mathlib_by_id(new_id);
	if (lib == NULL)
		return 0;

	strncpy(id_field, new_id, MATHLIB_ID_LEN - 1);
	id_field[MATHLIB_ID_LEN - 1] = '\0';

	return 1;
}

// Detects if string contains only digits (0-9).
// Used to identify legacy integer-based mathlib config values.
static int is_numeric(const char *str)
{
	if (str == NULL || *str == '\0')
		return 0;

	while (*str)
	{
		if (!isdigit(*str))
			return 0;
		str++;
	}
	return 1;
}

// Validates mathlib ID uniqueness and legacy mapping consistency.
// Called at startup before any mathlib operations.
// Aborts on:
//   - NULL ID in mathlibs[]
//   - Duplicate ID in mathlibs[]
//   - Legacy mapping references nonexistent ID
//   - Legacy mapping size != 12 (commit d67fd622 array size)
static void validate_mathlib_ids(void)
{
	int i, j, k;

	for (i = 0; i < num_mathlibs; i++)
	{
		if (mathlibs[i].id == NULL)
		{
			fprintf(stderr, "FATAL: mathlib[%d] has NULL id: %s\n",
				i, mathlibs[i].name);
			abort();
		}

		for (j = i + 1; j < num_mathlibs; j++)
		{
			if (strcmp(mathlibs[i].id, mathlibs[j].id) == 0)
			{
				fprintf(stderr,
					"FATAL: Duplicate mathlib ID '%s' at indices %d and %d\n"
					"  [%d]: %s\n"
					"  [%d]: %s\n",
					mathlibs[i].id, i, j,
					i, mathlibs[i].name,
					j, mathlibs[j].name);
				abort();
			}
		}
	}

	for (k = 0; k < NUM_LEGACY_INDICES; k++)
	{
		int found = 0;
		for (i = 0; i < num_mathlibs; i++)
		{
			if (strcmp(legacy_index_to_id[k], mathlibs[i].id) == 0)
			{
				found = 1;
				break;
			}
		}

		if (!found)
		{
			BUG("legacy index %d maps to '%s' but no mathlib has that ID\n",
				k, legacy_index_to_id[k]);
			exit(1);
		}
	}

	if (NUM_LEGACY_INDICES != 12)
	{
		BUG("legacy mapping has %zu entries, expected 12\n",
			(size_t)NUM_LEGACY_INDICES);
		exit(1);
	}
}

void close_mathlib(mathlib_t *lib)
{
	if (lib == NULL)
		return;

	mem_array_free(&lib->functions);

	if (lib->handle != NULL)
	{
		dlclose(lib->handle);
		lib->handle = NULL;
	}

	// The setter addresses code inside the handle just closed.
	lib->set_threads = NULL;
}

/**
 * mathlib_shutdown() - Release the active math-library handle and bindings
 */
void mathlib_shutdown(void)
{
	close_mathlib(current_mathlib);
	current_mathlib = NULL;
}

int open_mathlib(mathlib_t *lib)
{
	char *libfn0 = NULL, *libfn, *token;
	char fname[40];
	int fidx;

	if (lib == NULL)
	{
		BUG("lib is NULL\n");
		return 0;
	}

	// Builtin NEC2 Gaussian Elimination isn't a .so, just return success.
	if (lib->type == MATHLIB_NEC2)
		return 1;

	// Clear any error state
	dlerror();

	// Open the .so library, split on a comma (,):
	libfn0 = mem_strdup(lib->lib);
	libfn = libfn0;
	while ((token = strtok_r(libfn, ",", &libfn)) != NULL)
	{
		lib->handle = dlopen(token, RTLD_NOW);
		if (lib->handle == NULL)
		{
			pr_info("%s: %s\n", lib->name, dlerror());
			close_mathlib(lib);
		}
		else
		{
			pr_info("%s: opened %s\n", lib->name, token);
			break;
		}
	}
	mem_free(&libfn0);

	if (lib->handle == NULL)
	{
		pr_info("%s: library not found or nonfunctional, skipping: %s\n", lib->name, lib->lib);
		return 0;
	}

	// Call the init() function if configured
	if (lib->init != NULL)
		lib->init(lib);

	mem_array_alloc(&lib->functions, num_mathfuncs);
	for (fidx = 0; fidx < num_mathfuncs; fidx++)
	{
		// Clear any error state
		dlerror();

		// Resolve the function symbol
		snprintf(fname, sizeof(fname) - 1, "%s%s%s", 
			lib->f_prefix ? lib->f_prefix : "",
			mathfuncs[fidx],
			lib->f_suffix ? lib->f_suffix : "");
		lib->functions[fidx] = dlsym(lib->handle, fname);

		char *error = dlerror();

		if (error != NULL)
		{
			pr_warn("  %s: unable to bind %s: %s\n", lib->lib, mathfuncs[fidx], error);
			close_mathlib(lib);
			break;
		}
	}

	if (lib->handle != NULL)
	{
		mathlib_resolve_set_threads(lib);
		return 1;
	}
	else
		return 0;
}


void init_mathlib(void)
{
	int libidx;
	const char *env;

	validate_mathlib_ids();

	/* An exported variable states the thread count of every library that honors
	 * it, so the processors are no longer divided among the concurrent jobs. */
	env = mathlib_threads_env_conflict();

	if (!CHILD && env != NULL)
		pr_warn("%s=%s is set, so thread counts are not chosen per job, which affects performance\n",
			env, getenv(env));

	for (libidx = 0; libidx < num_mathlibs; libidx++)
	{
		// Initialization:
		mathlibs[libidx].functions = NULL;

		// Try to open each library:
		if (!open_mathlib(&mathlibs[libidx]))
		{
			close_mathlib(&mathlibs[libidx]);

			mathlibs[libidx].available = 0;
			continue;
		}
		else
			mathlibs[libidx].available = 1;

		// At this point the library load was successful, provide detail:
		pr_notice("%s: loaded\n", mathlibs[libidx].name);

		// Set the default to the first one we find:
		if (current_mathlib == NULL)
			current_mathlib = &mathlibs[libidx];
		else
			// Otherwise close it for now and re-open on use.
			close_mathlib(&mathlibs[libidx]);
	}

	mathlib_t *lib = get_mathlib_by_id(rc_config.mathlib_id);
	if (lib == NULL || !lib->available)
		for (libidx = 0; libidx < num_mathlibs; libidx++)
			if (mathlibs[libidx].available)
			{
				set_mathlib_interactive(NULL, &mathlibs[libidx]);
				break;
			}

	lib = get_mathlib_by_id(rc_config.mathlib_batch_id);
	if (lib == NULL || !lib->available)
		for (libidx = 0; libidx < num_mathlibs; libidx++)
			if (mathlibs[libidx].available)
			{
				strncpy(rc_config.mathlib_batch_id, mathlibs[libidx].id, MATHLIB_ID_LEN - 1);
				rc_config.mathlib_batch_id[MATHLIB_ID_LEN - 1] = '\0';
				break;
			}

}


/////////////////////////////////////////////////////////////////////
//                                 SAVE/RESTORE FUNCTIONS (rc_config)

// Select first available mathlib and update ID field.
// Returns 1 if mathlib found, 0 if none available.
static int select_first_available_mathlib(char *id_field, int is_interactive)
{
	int i;

	for (i = 0; i < num_mathlibs; i++)
	{
		if (mathlibs[i].available)
		{
			if (is_interactive)
				set_mathlib_interactive(NULL, &mathlibs[i]);

			update_mathlib_selection(id_field, mathlibs[i].id);
			return 1;
		}
	}

	return 0;
}

// Migrate legacy numeric index to ID string.
// Returns const pointer to ID string from legacy_index_to_id[] or NULL if out of range.
// Caller must copy to destination buffer.
static const char *migrate_legacy_index(const char *id_str)
{
	int legacy_idx;

	if (id_str == NULL || !is_numeric(id_str))
		return id_str;

	legacy_idx = atoi(id_str);

	if (legacy_idx >= 0 && legacy_idx < NUM_LEGACY_INDICES)
	{
		pr_notice("Migrated legacy mathlib index %d to ID '%s'\n",
			legacy_idx, legacy_index_to_id[legacy_idx]);
		return legacy_index_to_id[legacy_idx];
	}

	pr_warn("Legacy mathlib index %d out of range [0-%d], triggering first-run scan\n",
		legacy_idx, NUM_LEGACY_INDICES - 1);
	return NULL;
}

/**
 * migrate_mathlib_id() - replace a legacy index stored in a mathlib id field
 * @id_field: stored selection, MATHLIB_ID_LEN bytes
 *
 * A legacy index in range becomes the id it names.  An id, or a legacy index
 * out of range, stays as stored for the lookup after it to accept or reject.
 */
static void migrate_mathlib_id(char *id_field)
{
	const char *migrated_id = migrate_legacy_index(id_field);

	if ((migrated_id != NULL) && (migrated_id != id_field))
	{
		strncpy(id_field, migrated_id, MATHLIB_ID_LEN - 1);
		id_field[MATHLIB_ID_LEN - 1] = '\0';
	}
	// else the field holds an id, or a legacy index out of range
}

/**
 * mathlib_config_init() - restore the interactive library selection on open
 * @_v:    config entry restored, unused: its field is rc_config.mathlib_id
 * @_line: value line parsed, unused: the parse stored it in that field
 *
 * Migrates a legacy index, then loads a stored library that is available and
 * otherwise the first available one.
 */
void mathlib_config_init(rc_config_vars_t *_v, char *_line)
{
	mathlib_t *lib;

	migrate_mathlib_id(rc_config.mathlib_id);

	if (rc_config.mathlib_id[0] != '\0')
	{
		lib = get_mathlib_by_id(rc_config.mathlib_id);
		if (lib && lib->available)
		{
			set_mathlib_interactive(NULL, lib);
		}
		else
		{
			if (lib == NULL)
				pr_notice("Mathlib ID '%s' not found in available libraries.\n", rc_config.mathlib_id);
			else if (!lib->available)
				pr_notice("Mathlib '%s' is not available.\n", lib->name);

			select_first_available_mathlib(rc_config.mathlib_id, 1);

			if (!rc_config.first_run && rc_config.mathlib_id[0] != '\0')
				pr_notice("Selected first available mathlib: %s\n",
					get_mathlib_by_id(rc_config.mathlib_id)->name);
		}
	}
	else
	{
		select_first_available_mathlib(rc_config.mathlib_id, 1);
	}
}

/**
 * mathlib_config_batch_init() - restore the batch library selection on open
 * @_v:    config entry restored, unused: its field is rc_config.mathlib_batch_id
 * @_line: value line parsed, unused: the parse stored it in that field
 *
 * Migrates a legacy index, then keeps a stored id naming an available library
 * and otherwise takes the first available one.  Child processes load the batch
 * library, so the parent records its id and opens none.
 */
void mathlib_config_batch_init(rc_config_vars_t *_v, char *_line)
{
	mathlib_t *lib;

	migrate_mathlib_id(rc_config.mathlib_batch_id);

	lib = get_mathlib_by_id(rc_config.mathlib_batch_id);
	if ((lib == NULL) || !lib->available)
		select_first_available_mathlib(rc_config.mathlib_batch_id, 0);
	// else the stored id names an available library and stands as loaded
}

int mathlib_config_benchmark_parse(rc_config_vars_t *v, char *line)
{
	int i, len;
	char *token, *saveptr, *line_copy;

	if (strchr(line, ',') || strchr(line, '-'))
	{
		line_copy = strdup(line);
		for (token = strtok_r(line_copy, ",", &saveptr);
		     token;
		     token = strtok_r(NULL, ",", &saveptr))
		{
			mathlib_t *lib = get_mathlib_by_id(token);
			if (lib && lib->available)
				lib->benchmark = 1;
		}
		free(line_copy);
		return 1;
	}

	len = strlen(line);
	for (i = 0; i < num_mathlibs && i < len; i++)
		if (line[i] == '1' && mathlibs[i].available)
			mathlibs[i].benchmark = 1;

	return 1;
}

int mathlib_config_benchmark_save(rc_config_vars_t *v, FILE *fp)
{
	int i, first = 1;

	for (i = 0; i < num_mathlibs; i++)
	{
		if (mathlibs[i].benchmark)
		{
			fprintf(fp, "%s%s", first ? "" : ",", mathlibs[i].id);
			first = 0;
		}
	}

	return 1;
}



/**
 * mathlib_load() - Adopt a library as the one this process computes with
 * @lib: library to adopt
 *
 * Closes the library in use, takes @lib in its place, and opens it.  Child
 * processes load this way; set_mathlib_interactive() adds the menu and
 * configuration bookkeeping the parent keeps.
 *
 * Returns: 1 when @lib is the library in use on return, 0 when it is not
 */
int mathlib_load(mathlib_t *lib)
{
	if (lib == NULL)
	{
		BUG("lib == NULL\n");
		return 0;
	}

	if (current_mathlib == lib)
		return 1;

	if (!lib->available)
	{
		pr_err("[%d]: mathlib.available=0, skipping: %s\n",
		        getpid(), lib->name);
		return 0;
	}

	close_mathlib(current_mathlib);
	current_mathlib = lib;

	open_mathlib(lib);

	return 1;
}

/////////////////////////////////////////////////////////////////////
//                                                      GTK FUNCTIONS

void set_mathlib_interactive(GtkWidget *widget, mathlib_t *lib)
{
	if (widget != NULL && !gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(widget)))
		return;

	if (!mathlib_load(lib))
	{
		// The selection did not take, so clear the item just set and restore
		// the one naming the library still in use:
		if (widget != NULL && !CHILD)
		{
			gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(widget), FALSE);
			gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(current_mathlib->interactive_widget), TRUE);
		}
		return;
	}

	update_mathlib_selection(rc_config.mathlib_id, lib->id);
}

/**
 * mathlib_batch_hint() - Advise that a batch library choice waits for forked jobs
 *
 * Return: the translated advice while xnec2c runs no forked jobs, NULL otherwise
 */
static const char *mathlib_batch_hint(void)
{
	const char *hint;

	if (FORKED)
		// forked jobs compute with the batch library chosen
		hint = NULL;
	else
		hint = _("Selecting a batched math library has no effect unless -j is specified on the command line. "
			"(However, this selection will be saved for next time xnec2c is opened.)\n");

	return hint;
}

// Set batch mathlib, this will only be used by child processes so
// don't close and reopen the mathlib:
void set_mathlib_batch(GtkWidget *widget, mathlib_t *lib)
{
	if (widget != NULL && !gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(widget)))
		return;

	if (lib == NULL)
	{
		BUG("lib == NULL\n");
		return;
	}

	if (!FORKED)
		Notice(GTK_BUTTONS_OK, _("Batch Math Library"), "%s", mathlib_batch_hint());

	update_mathlib_selection(rc_config.mathlib_batch_id, lib->id);
}

void set_mathlib_benchmark(GtkWidget *widget, mathlib_t *lib)
{
	int i, state = gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(widget));

	// If lib==NULL then this is a select-all/select-none request:
	// Clear any checkboxes that have widgets even if they are disabled (like Intel)
	// but only set benchmark=1 if available.
	if (lib == NULL)
	{
		for (i = 0; i < num_mathlibs; i++)
			if (mathlibs[i].benchmark_widget != NULL &&
				(!state || mathlibs[i].available))
			{
				gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(mathlibs[i].benchmark_widget), state);
				mathlibs[i].benchmark = state;
			}
	}
	// Otherwise set the state:
	else
	{
		lib->benchmark = state;

		// Only allow one Intel mathlib to be set, clear all but the selected if activating:
		if (state && lib->type == MATHLIB_INTEL)
			for (i = 0; i < num_mathlibs; i++)
			{
				if (mathlibs[i].available &&
					mathlibs[i].benchmark_widget != NULL &&
					mathlibs[i].type == MATHLIB_INTEL &&
					&mathlibs[i] != lib)
						gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(mathlibs[i].benchmark_widget), FALSE);
			}

		pr_info("%s: benchmark=%d\n", lib->name, lib->benchmark);
	}
}

GSList *add_mathlib_menu(mathlib_t *lib, GtkWidget *menu, GtkWidget *item, int state, void (*callback)(void))
{
		GSList *group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(item));

		gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item), state);

		// Add the menu item and pass the mathlib_t structure to the callback:
		g_signal_connect(GTK_MENU_ITEM(item), "toggled", G_CALLBACK(callback), lib);
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);

		return group;
}

void init_mathlib_menu(void)
{
	GSList *interactive_radio_group = NULL;
	GSList *batch_radio_group = NULL;
	GtkWidget *interactive_menu = Builder_Get_Object(main_window_builder, "main_mathlib_interactive_menu_menu");
	GtkWidget *batch_menu = Builder_Get_Object(main_window_builder, "main_mathlib_batch_menu_menu");
	GtkWidget *benchmark_menu = Builder_Get_Object(main_window_builder, "main_mathlib_benchmark_select_menu_menu");

	/* The Batch submenu advises on its choice beside it */
	gtk_widget_set_tooltip_text(Builder_Get_Object(main_window_builder, "main_mathlib_batch_menu"),
		mathlib_batch_hint());

	int libidx;
	for (libidx = 0; libidx < num_mathlibs; libidx++)
	{
		// Skip .so mathlibs that aren't available on the system:
		if (!mathlibs[libidx].available)
			continue;

		// Create the interactive menu item widget:
		mathlibs[libidx].interactive_widget =
			gtk_radio_menu_item_new_with_label(interactive_radio_group, mathlibs[libidx].name);

		interactive_radio_group = add_mathlib_menu(&mathlibs[libidx],
			interactive_menu,
			mathlibs[libidx].interactive_widget,
			current_mathlib == &mathlibs[libidx],
			G_CALLBACK(set_mathlib_interactive));

		// Create the batch menu item widget:
		mathlibs[libidx].batch_widget =
			gtk_radio_menu_item_new_with_label(batch_radio_group, mathlibs[libidx].name);

		batch_radio_group = add_mathlib_menu(&mathlibs[libidx],
			batch_menu,
			mathlibs[libidx].batch_widget,
			strcmp(mathlibs[libidx].id, rc_config.mathlib_batch_id) == 0,
			G_CALLBACK(set_mathlib_batch)
			);

		// Create the benchmark select widget:
		mathlibs[libidx].benchmark_widget = gtk_check_menu_item_new_with_label(mathlibs[libidx].name);
		gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(mathlibs[libidx].benchmark_widget),
			mathlibs[libidx].benchmark);
		g_signal_connect(GTK_MENU_ITEM(mathlibs[libidx].benchmark_widget),
			"toggled",
			G_CALLBACK(set_mathlib_benchmark),
			(gpointer)&mathlibs[libidx]);
		gtk_menu_shell_append(GTK_MENU_SHELL(benchmark_menu), mathlibs[libidx].benchmark_widget);
	}

	gtk_widget_show_all(interactive_menu);
	gtk_widget_show_all(batch_menu);
	gtk_widget_show_all(benchmark_menu);
}

void mathlib_help(void)
{
	notice_show(_("Mathlib Help"), "%s",
		_("Accelerated math libraries such as ATLAS, OpenBLAS and Intel MKL can speed up xnec2c EM simulations "
		"if available on your platform. Library detection details are available in the terminal.\n"
		"\n"
		"* The selected \"Interactive\" math library is used when the frequency is "
		"changed in the UI by changing a Frequency MHz +/- widget or (right-)clicking on the frequency plot\n"
		"\n"
		"* The selected \"Batch\" math library is used when -j is specified on the command line to fork "
		"multiple jobs to run in parallel.\n"
		"\n"
		"For Intel libraries, only one library can be selected at a time.  Once one of the Intel MKL "
		"math libraries has been used for EM calculations the other Intel library options will be locked "
		"until restart.  Since xnec2c remembers the previously selected library it may activate when a "
		".NEC file is opened and lock other options.  To avoid this, close xnec2c and re-open it without "
		"opening a .NEC file (and without specifying a .NEC file on the command line) so you can change "
		"the option.\n"
		"\n"
		"\n"
		"== Math Libraries by Distribution ==\n"
		"* CentOS: yum install atlas-devel openblas-devel\n"
		"\n"
		"* Debian/Ubuntu: apt-get install liblapacke libopenblas*-* libatlas3-base\n"
		"    Note that you may need to use `alternatives` to select your\n"
		"    openblas implementation. Some combinations of BLAS/LAPACK may\n"
		"    or may not work together:\n"
		"      ~# update-alternatives --config libblas.so.3-x86_64-linux-gnu\n"
		"      ~# update-alternatives --config liblapack.so.3-x86_64-linux-gnu\n"
		"\n"
		"* openSUSE: zypper install libopenblas_*0\n"
		"  ATLAS is not officially supported by openSUSE so build from source\n"
		"\n"
		"This text is available in the terminal so you can copy-paste.\n"));
}

void mathlib_benchmark_help(void)
{
	notice_show(_("Mathlib Benchmark Help"),
		_(
		"Jobs are forked and run in parallel by xnec2c, "
		"whereas threads are used by the mathlib implementation to parallelize the linear "
		"algebra calculation of one job.  Each job receives an equal share of the processors as its "
		"thread count, and the --threads N option states a count of its own instead.  An exported "
		"thread-count variable states the count itself and overrides both; xnec2c names "
		"that variable at startup and refuses --threads while one is set.\n"
		"\n"
		"Each benchmark specifies a complexity to indicate approximately how long it will take "
		"to run.  For example, O(N) means the time will scale with N and O(N*J) means it will "
		"scale with N*J:\n"
		"  * N is the number of mathlibs selected here:\n"
		"      File->Mathlib Benchmarks->Selected Mathlibs\n"
		"  * J is the number of jobs specified on the command line with -j (eg, -j 8)\n"
		"  * T is the number of threads one job gives the linear algebra library\n"
		"\n"
		"Higher complexity options run more benchmarks to provide additional information about how you "
		"might optimize your xnec2c runtime.  The benchmark menu options are as follows:  \n"
		"\n"
		"* Parallel (-j N): O(N/J) time: Benchmark each mathlib in parallel with the number of jobs "
		"specified on the command line with -j.\n"
		"\n"
		"* Single Job (-j 1): O(N) time: Benchmark each mathlib with a single job even if -j was "
		"specified on the command line. This is useful to find the fastest interactive "
		"mathlib that is used when the frequency is changed in the UI by changing a "
		"Frequency MHz +/- widget or (right-)clicking on the frequency plot\n"
		"\n"
		"* Iterate -j N/=2: O(N*log2(J)) time: Benchmark each mathlib in parallel initially with the number of jobs "
		"specified on the command line with -j, and then reduce the number jobs by half for each "
		"subsequent iteration until only one job remains.  This is useful to find a balance between "
		"the number of parallel jobs specified by -j and the number of threads used by the linear algebra "
		"library as modified by the environment variables listed above.\n"
		"\n"
		"* Iterate -j N-=2: O(N*J) time: Same as -j N/=2 above, but instead decrement the number of jobs "
		"by 1.  This takes the longest to run.\n"
		"\n"
		"* Threads (-j 1, --threads N/=2): O(N*log2(T)) time: Benchmark each mathlib with a single job, "
		"starting with every processor given to the linear algebra library and halving the thread count "
		"for each subsequent iteration until one thread remains.  This finds the thread count beyond "
		"which one matrix solve stops gaining, which is the count that matters when a sweep has fewer "
		"frequencies left to compute than you have processors.\n"));
}

/**
 * bench_append() - append formatted text to the benchmark summary
 * @text: address of the managed summary buffer, NULL before the first append
 * @fmt:  printf-style format string
 *
 * Grows the buffer to hold the text already present plus the new fragment.
 */
__attribute__((format(printf, 2, 3)))
static void bench_append(char **text, const char *fmt, ...)
{
	size_t len = (*text != NULL ? strlen(*text) : 0);
	va_list args;
	int add;

	va_start(args, fmt);
	add = vsnprintf(NULL, 0, fmt, args);
	va_end(args);

	if (add < 0)
	{
		BUG("vsnprintf failed for \"%s\"\n", fmt);
		return;
	}

	mem_realloc(text, len + (size_t)add + 1);

	va_start(args, fmt);
	vsnprintf(*text + len, (size_t)add + 1, fmt, args);
	va_end(args);
}

/**
 * mathlib_benchmark_refusal() - Name why no benchmark can run
 *
 * A benchmark needs no optimization holding the sweep, a loaded deck, and a
 * library selected for benchmarking.
 *
 * Returns: the translated reason, NULL while a benchmark can run
 */
static const char *mathlib_benchmark_refusal(void)
{
	const char *refusal;
	gboolean selected = FALSE;
	int i;

	for (i = 0; !selected && (i < num_mathlibs); i++)
		selected = (mathlibs[i].benchmark != 0);

	if (intermediate_redraws_suppressed())
		refusal = _("Benchmarks are disabled while optimization is activated.");
	else if (calc_data.freq_loop_data == NULL)
		refusal = _("You must load a NEC2 input file before running benchmarks.");
	else if (!selected)
		refusal = _("You must select at least one math library to benchmark");
	else
		// nothing holds the benchmark back
		refusal = NULL;

	return refusal;
}

/**
 * mathlib_threads_benchmark_refusal() - Name why no thread count benchmark can run
 *
 * An exported thread-count variable states the count of every library that
 * honors it, so each pass would measure the same count.  xnec2c never changes
 * its environment, so the reason naming the variable is interned once.
 *
 * Returns: the translated reason, NULL while a thread count benchmark can run
 */
static const char *mathlib_threads_benchmark_refusal(void)
{
	const char *threads_env = mathlib_threads_env_conflict();
	const char *refusal;
	char *text = NULL;

	if (threads_env != NULL)
	{
		bench_append(&text,
			_("%s=%s states the thread count of every library that honors it, "
			  "so a thread benchmark measures the same count on every pass.  "
			  "Unset it and restart to benchmark thread counts."),
			threads_env, getenv(threads_env));
		refusal = g_intern_string(text);
		mem_free(&text);
	}
	else
		// no exported count holds the walk back
		refusal = mathlib_benchmark_refusal();

	return refusal;
}

/**
 * mathlib_benchmark_jobs_hint() - Advise that a job count walk runs one job
 *
 * Returns: the translated advice while xnec2c runs one job, NULL otherwise
 */
static const char *mathlib_benchmark_jobs_hint(void)
{
	const char *hint;

	if (calc_data.num_jobs == 1)
		hint = _("Choosing a benchmark other than \"Single Job\" has no effect "
			 "unless -j is specified on the command line.");
	else
		// the walk's passes vary the forked job count
		hint = NULL;

	return hint;
}

void mathlib_benchmark(int slow)
{
	struct timespec start, end;
	mathlib_t *mathlib_before_benchmark = current_mathlib;
	mathlib_t *mathlib_batch_before_benchmark = get_mathlib_by_id(rc_config.mathlib_batch_id);
	mathlib_t *best_mathlib = NULL, *active_mathlib = NULL;
	const mathlib_benchmark_spec_t *spec;
	const mathlib_varied_t *varied;
	const char *refusal;
	int response;
	char *m = NULL;
	int i, best_count = 0;
	double best_elapsed = 0;

	if (slow < 0 || slow >= MATHLIB_BENCHMARK_COUNT)
	{
		BUG("invalid mode=%d\n", slow);
		return;
	}

	spec = &mathlib_benchmark_specs[slow];
	varied = &mathlib_varied[spec->varied];
	/* A walked thread count reaches a library only while no exported count
	 * states it */
	if (varied->needs_setter)
		refusal = mathlib_threads_benchmark_refusal();
	else
		refusal = mathlib_benchmark_refusal();

	if (refusal != NULL)
	{
		Notice(GTK_BUTTONS_OK, _("Mathlib Benchmark"), "%s", refusal);
		return;
	}

	response = Notice_Question(GTK_BUTTONS_YES_NO, _("Mathlib Benchmark"),
		 _("Run the benchmark now?"),
		 _("This will run a frequency loop benchmark for each detected linear algebra library and then provide a summary.  It "
		 "may take some time to complete depending on how big and how many frequencies your NEC2 will use. "
		 "Detailed timing will be provided in the terminal.\n"
		 "\n"
		 "Notes:\n"
		 "* Only one Intel MKL library can be tested without restarting xnec2c, so select which one you wish "
		 "to benchmark before proceeding or it will choose the first in the list and skip the rest.\n\n"
		 "* Thread congestion will occur for multi-threaded libraries when using the -j N option if there are not enough "
		 "CPUs available to accommodate the forked processes in combination with library threads.  Consider reducing the value of -j N for "
		 "benchmarking to find what library works best with a mix of forking and threading; you can use `top` to monitor your CPU usage"
		 "and if it reaches 0%% idle then you might consider reducing -j N.\n"
		 "\n"
		 "Consider experimenting with the --threads N option, which states the thread count of "
		 "each job in place of the equal share of the processors it receives otherwise.  An "
		 "exported thread-count variable states that count itself and overrides both, and "
		 "--threads is refused while one is set.\n"
		 "\n"
		 "This dialog will close when the benchmark completes."));

	if (response != GTK_RESPONSE_YES)
		return;

	
	int orig_jobs = calc_data.num_jobs;
	int orig_threads = calc_data.num_threads;

	for (i = 0; i < num_mathlibs; i++)
	{
		if (!mathlibs[i].benchmark)
			continue;

		if (FORKED)
			set_mathlib_batch(NULL, &mathlibs[i]);
		else
			set_mathlib_interactive(NULL, &mathlibs[i]);

		active_mathlib = &mathlibs[i];

		// Sleep to let the threads settle before the next test:
		usleep(100000);

		bench_append(&m, "%s:\n", mathlibs[i].name);

		double elapsed_prev = 0;

		calc_data.num_jobs = spec->single_job ? 1 : orig_jobs;

		/* A library family exposing no runtime setter computes with the thread
		 * count it was built with, so a walked budget never reaches it. */
		gboolean count_fixed = varied->needs_setter &&
			(mathlib_threading[active_mathlib->type].setter == NULL);

		/* A thread count of zero divides the processors among the concurrent
		 * jobs, so a single-job walk starts at every processor. */
		int count = (*varied->value > 0 ? *varied->value : xnec2c_num_procs());

		while (count >= 1)
		{
			*varied->value = count;

			pr_info("Starting %s benchmark (%s %d)\n",
				active_mathlib->name, varied->label, count);

			calc_data.fmhz_save = 0;

			clock_gettime(CLOCK_MONOTONIC, &start);
			gboolean swept = freq_loop_run_sync();
			clock_gettime(CLOCK_MONOTONIC, &end);

			if (!swept)
				pr_err("Benchmark sweep did not run: FR_cards=%d steps_total=%d sweep=%s\n",
					calc_data.FR_cards, calc_data.steps_total, freq_sweep_state_name());
			else
			{
				// the benchmark sweep ran to completion
			}

			double elapsed = (end.tv_sec + (double)end.tv_nsec/1e9) - (start.tv_sec + (double)start.tv_nsec/1e9);

			bench_append(&m, _("   %f seconds (%s %2d) %c\n"),
				elapsed,
				varied->label,
				count,
				(dl_fgt(elapsed, elapsed_prev) ? ' ' : '<')
				);

			if (best_mathlib == NULL || dl_flt(elapsed, best_elapsed))
			{
				best_mathlib = active_mathlib;
				best_elapsed = elapsed;
				best_count = count;
			}

			elapsed_prev = elapsed;

			/* End the progression once one pass has measured all this library
			 * offers: a mode that advances no count, or a library that computes
			 * the same way at every rung of the walked count. */
			if ((spec->shift == 0 && spec->decrement == 0) || count_fixed)
				count = 0;

			// Step multi-pass modes toward the loop's lower bound:
			else
				count = (count >> spec->shift) - spec->decrement;
		}

		if (count_fixed)
			bench_append(&m, "   %s\n",
				_("measured once: this library keeps the thread count it was built with"));
	}

	if (FORKED)
		set_mathlib_batch(NULL, mathlib_batch_before_benchmark);
	else
		set_mathlib_interactive(NULL, mathlib_before_benchmark);

	calc_data.num_jobs = orig_jobs;
	calc_data.num_threads = orig_threads;

	if (best_mathlib != NULL)
		bench_append(&m, _("\nBest Mathlib: %s (%s %d): %f seconds\n"),
			best_mathlib->name, varied->label, best_count, best_elapsed);
	else
		bench_append(&m, _("\nNo result found?  This is a bug."));

	notice_show(_("Mathlib Benchmark"), "%s", m);

	mem_free(&m);
}

void mathlib_benchmark_parallel(void)
{
	mathlib_benchmark(MATHLIB_BENCHMARK_PARALLEL);
}

void mathlib_benchmark_single(void)
{
	mathlib_benchmark(MATHLIB_BENCHMARK_SINGLE);
}

void mathlib_benchmark_nlog2(void)
{
	mathlib_benchmark(MATHLIB_BENCHMARK_NLOG2);
}

void mathlib_benchmark_nj(void)
{
	mathlib_benchmark(MATHLIB_BENCHMARK_NJ);
}

void mathlib_benchmark_threads(void)
{
	mathlib_benchmark(MATHLIB_BENCHMARK_THREADS);
}

/* GTK's show signal passes the opening menu and no data; the benchmark run
 * items follow current state as the menu opens */
void mathlib_benchmark_menu_show(GtkWidget *_menu, gpointer _user_data)
{
	menu_items_sync(main_window_builder, mathlib_benchmark_items);
}

void mathlib_lock_intel(const char *locked_id, int batch)
{
	static int warned = 0;

	mathlib_t *locked_lib;
	int i;

	locked_lib = get_mathlib_by_id(locked_id);
	if (locked_lib == NULL)
	{
		BUG("Cannot find library for mathlib ID='%s'\n",
		        locked_id);
		return;
	}

	if (locked_lib->type != MATHLIB_INTEL)
		return;

	if (!warned && !CHILD)
	{
		warned = 1;
		pr_notice("\n"
		        "* Notice: \"%s\" was selected, but you can only change to a\n"
		        "* different Intel MKL threading library by restarting xnec2c.\n"
		        "* \n"
		        "* However, you may continue to select any other Linear Algebra library\n"
		        "* without restart, including this same Intel MKL library.  All other\n"
		        "* Intel MKL threading libraries are disabled until restart because of an \n"
		        "* MKL limitation where the MKL threading library can only be dynamically\n"
		        "* linked only once per runtime.\n"
				"* \n"
		        "* See Intel's documentation on mkl_set_threading_layer() for more detail.\n",
		        locked_lib->name);
	}

	// Disable the other MKL threading options.
	for (i = 0; i < num_mathlibs; i++)
		if (mathlibs[i].type == MATHLIB_INTEL && locked_lib != &mathlibs[i])
		{
			mathlibs[i].available = 0;

			if (!CHILD)
			{
				if (mathlibs[i].interactive_widget != NULL && !batch)
				{
					gtk_widget_set_sensitive(GTK_WIDGET(mathlibs[i].interactive_widget), FALSE);
					gtk_widget_set_tooltip_text(GTK_WIDGET(mathlibs[i].interactive_widget), MKL_LOCKED_TOOLTIP);
				}

				if (mathlibs[i].batch_widget != NULL && batch)
				{
					gtk_widget_set_sensitive(GTK_WIDGET(mathlibs[i].batch_widget), FALSE);
					gtk_widget_set_tooltip_text(GTK_WIDGET(mathlibs[i].batch_widget), MKL_LOCKED_TOOLTIP);
				}

				if (mathlibs[i].benchmark_widget != NULL &&
					((FORKED && batch) || !FORKED))
				{
					gtk_widget_set_sensitive(GTK_WIDGET(mathlibs[i].benchmark_widget), FALSE);
					gtk_widget_set_tooltip_text(GTK_WIDGET(mathlibs[i].benchmark_widget), MKL_LOCKED_TOOLTIP);
					gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(mathlibs[i].benchmark_widget), FALSE);
				}
			}

		}
}

void mathlib_lock_intel_interactive(const char *locked_id)
{
	mathlib_lock_intel(locked_id, 0);
}

void mathlib_lock_intel_batch(const char *locked_id)
{
	mathlib_lock_intel(locked_id, 1);
}

void *mathlib_get_func(int f_idx)
{
	// Intel libraries can only be set once, so lock it:
	if (current_mathlib->type == MATHLIB_INTEL)
		mathlib_lock_intel_interactive(current_mathlib->id);

	if (current_mathlib->functions == NULL)
		return NULL;

	return current_mathlib->functions[f_idx];
}


int32_t zgetrf(int32_t order, int32_t m, int32_t n, complex double *a, int32_t ndim, int32_t *ip)
{
	void *f_ptr = mathlib_get_func(MATHLIB_ZGETRF);

	if (current_mathlib == NULL)
	{
		BUG("current_mathlib is NULL, this should never happen.\n");
		return 1;
	}

	if (current_mathlib->type == MATHLIB_ATLAS)
	{
		zgetrf_atlas_t *f;

		// This is an ugly cast, but see `man dlopen` for why.
		*(void**)(&f) = f_ptr;
		return f(order, m, n, a, ndim, (int32_t*)ip);
	}
	else if (current_mathlib->type == MATHLIB_OPENBLAS || current_mathlib->type == MATHLIB_INTEL)
	{
		zgetrf_openblas_t *f;
		*(void**)(&f) = f_ptr;
		return f(order, m, n, a, ndim, (int32_t*)ip);
	}
	else if (current_mathlib->type == MATHLIB_NEC2)
	{
		// use the original NEC2 function
		return factr_gauss_elim(n, a, (int32_t*)ip, ndim);
	}
	else
		BUG("unsupported mathlib type %d\n",
			current_mathlib->type);

	return 1;
}

int32_t zgetrs(int32_t order, int32_t trans, int32_t lda, int32_t nrhs,
	complex double *a, int32_t ndim, int32_t *ip, complex double *b, int32_t ldb)
{
	void *f_ptr = mathlib_get_func(MATHLIB_ZGETRS);

	if (current_mathlib == NULL)
	{
		BUG("current_mathlib is NULL, this should never happen.\n");
		return 1;
	}

	//pr_debug("%s: type=%d typename=%s\n", mathfuncs[f_idx], current_mathlib->type, current_mathlib->name);

	if (current_mathlib->type == MATHLIB_ATLAS)
	{
		zgetrs_atlas_t *f;

		*(void**)(&f) = f_ptr;
		return f(order, trans, lda, nrhs, a, ndim, (int32_t*)ip, b, ldb);
	}
	else if (current_mathlib->type == MATHLIB_OPENBLAS || current_mathlib->type == MATHLIB_INTEL)
	{
		zgetrs_openblas_t *f;

		*(void**)(&f) = f_ptr;
		return f(order,
			(trans) == CblasConjTrans ? 'C' : ((trans) == CblasTrans ? 'T' : 'N'),
			lda, nrhs, a, ndim, (int32_t*)ip, b, ldb);
	}
	else if (current_mathlib->type == MATHLIB_NEC2)
	{
		if (lda != ldb)
			BUG("warning: lda(%d) != ldb(%d)\n", lda,
				ldb);

		// use the original NEC2 function
		return solve_gauss_elim(lda, a, (int32_t*)ip, b, ndim);
	}
	else
		BUG("unsupported mathlib type %d\n",
			current_mathlib->type);

	return 1;
}

/* Single Dynamic library threading
 * https://software.intel.com/content/www/us/en/develop/documentation/onemkl-linux-developer-guide/top/linking-your-application-with-the-intel-oneapi-math-kernel-library/linking-in-detail/dynamically-selecting-the-interface-and-threading-layer.html
 */

#define MKL_THREADING_INTEL         0
#define MKL_THREADING_SEQUENTIAL    1
#define MKL_THREADING_PGI           2 // Only for PGI compiler, not implemented here.
#define MKL_THREADING_GNU           3
#define MKL_THREADING_TBB           4

/**
 * threads_env_scan() - Find the first exported variable of one list
 * @env: NULL terminated variable names in precedence order
 *
 * Return: name of the highest precedence variable found set, NULL when none is.
 */
static const char *threads_env_scan(const char *const *env)
{
	const char *found = NULL;
	int idx;

	for (idx = 0; found == NULL && env[idx] != NULL; idx++)
		if (getenv(env[idx]) != NULL)
			found = env[idx];

	return found;
}

/**
 * mathlib_threads_env() - Report the variable governing one library's threads
 * @lib: library whose family names the variables
 *
 * Return: name of the variable in force, NULL when the count is xnec2c's to set.
 */
static const char *mathlib_threads_env(const mathlib_t *lib)
{
	if (lib == NULL)
	{
		BUG("lib is NULL\n");
		return NULL;
	}

	return threads_env_scan(mathlib_threading[lib->type].env);
}

/**
 * mathlib_threads_env_conflict() - Report any exported thread-count variable
 *
 * Every family is scanned rather than the active one alone, because the library
 * in use is selected long after the command line states a thread count.
 *
 * Return: name of the first variable found set, NULL when none is.
 */
const char *mathlib_threads_env_conflict(void)
{
	const char *found = NULL;
	size_t type;

	for (type = 0; found == NULL && type < G_N_ELEMENTS(mathlib_threading); type++)
		found = threads_env_scan(mathlib_threading[type].env);

	return found;
}

/**
 * mathlib_resolve_set_threads() - Bind the runtime thread-count setter
 * @lib: library holding the handle opened by open_mathlib()
 *
 * A family that states a setter symbol expects to find it, so a failure to
 * bind is reported: the library runs its own thread count while xnec2c forks
 * jobs against the same processors.
 */
static void mathlib_resolve_set_threads(mathlib_t *lib)
{
	const char *sym = mathlib_threading[lib->type].setter;

	if (sym == NULL)
		return;

	dlerror();
	*(void **) (&lib->set_threads) = dlsym(lib->handle, sym);

	if (lib->set_threads == NULL)
		pr_err("%s: thread count cannot be bounded, dlsym(%s): %s\n",
			lib->name, sym, dlerror());
}

/**
 * mathlib_set_num_threads() - Tell a library how many threads it is entitled to
 * @lib:     library holding the setter bound by open_mathlib()
 * @threads: thread budget of the process making the call
 *
 * Applies the budget to the OpenMP runtime that OpenMP-linked libraries draw
 * from, then to the library's own thread pool.  An exported variable overrides
 * the budget for the library that honors it, so that library keeps the count
 * the user stated.
 */
void mathlib_set_num_threads(mathlib_t *lib, int threads)
{
	if (lib == NULL)
	{
		BUG("lib is NULL\n");
		return;
	}

	if (threads < 1)
	{
		BUG("thread count is %d\n", threads);
		threads = 1;
	}

	xnec2c_set_omp_threads(threads);

	/* An exported variable states the count of the library that honors it, and
	 * a library whose count is fixed when it is built has no setter to call. */
	if (mathlib_threads_env(lib) == NULL && lib->set_threads != NULL)
		lib->set_threads(threads);
}

void mathlib_mkl_set_threading(mathlib_t *lib, int code)
{
	int (*mkl_set_threading_layer)(int) = NULL;

	// Skip this if not yet initialized:
	if (!lib->available)
		return;

	dlerror();
	*(void **) (&mkl_set_threading_layer) = dlsym(lib->handle, "MKL_Set_Threading_Layer");
	if (mkl_set_threading_layer == NULL)
	{
		pr_err("dlsym(mkl_set_threading_layer): %s\n", dlerror());
		return;
	}

	mkl_set_threading_layer(code);
}

void mathlib_mkl_set_threading_intel(mathlib_t *lib)
{
	mathlib_mkl_set_threading(lib, MKL_THREADING_INTEL);
}

void mathlib_mkl_set_threading_sequential(mathlib_t *lib)
{
	mathlib_mkl_set_threading(lib, MKL_THREADING_SEQUENTIAL);
}

void mathlib_mkl_set_threading_gnu(mathlib_t *lib)
{
	mathlib_mkl_set_threading(lib, MKL_THREADING_GNU);
}

void mathlib_mkl_set_threading_tbb(mathlib_t *lib)
{
	mathlib_mkl_set_threading(lib, MKL_THREADING_TBB);
}
