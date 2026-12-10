/*
  Copyright (C) 2026  Sutou Kouhei <kou@clear-code.com>

  This library is free software; you can redistribute it and/or
  modify it under the terms of the GNU Lesser General Public
  License as published by the Free Software Foundation; either
  version 2.1 of the License, or (at your option) any later version.

  This library is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
  Lesser General Public License for more details.

  You should have received a copy of the GNU Lesser General Public
  License along with this library; if not, write to the Free Software
  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/

/*
  This measures grn_column_index_update() in multiple threads. Each
  thread has its own context and temporary database, and updates the
  same number of records. So the elapsed time should not depend on
  the number of threads if threads don't block each other.

  Environment variables:

  * GROONGA_BENCH_N: The number of runs for each case. (default: 1)
  * GROONGA_BENCH_N_RECORDS: The number of records per thread.
    (default: 10000)
  * GROONGA_BENCH_MAX_N_THREADS: The max number of threads. Cases are
    1, 2, 4, ... threads up to this. (default: the number of
    processors)

  Groonga: 0c9dd9d78 (main)
  CMAKE_BUILD_TYPE: RelWithDebInfo
  CPU: Intel(R) Core(TM) Ultra 7 265K (20 processors)

  Before alloc_count is sharded:

  $ GROONGA_BENCH_N=3 benchmark/bench-index-column-update
                (total)    (average)  (median)
      1 thread: (0.2407s)  (0.0802s)  (0.0813s)
     2 threads: (0.4599s)  (0.1533s)  (0.1559s)
     4 threads: (1.0623s)  (0.3541s)  (0.3546s)
     8 threads: (2.1957s)  (0.7319s)  (0.7324s)
    16 threads: (4.2498s)  (1.4166s)  (1.4144s)

  After alloc_count is sharded:

  $ GROONGA_BENCH_N=3 benchmark/bench-index-column-update
                (total)    (average)  (median)
      1 thread: (0.2354s)  (0.0785s)  (0.0773s)
     2 threads: (0.2391s)  (0.0797s)  (0.0797s)
     4 threads: (0.2452s)  (0.0817s)  (0.0820s)
     8 threads: (0.2718s)  (0.0906s)  (0.0920s)
    16 threads: (0.3696s)  (0.1232s)  (0.0948s)
*/

#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include <groonga.h>

#include "lib/benchmark.h"

typedef struct _ThreadData {
  grn_ctx *context;
  grn_obj *database;
  grn_obj *documents;
  grn_obj *index;
  guint n_records;
  guint offset;
  grn_rc rc;
  gchar *error_message;
} ThreadData;

typedef struct _BenchmarkData {
  guint n_threads;
  guint n_records;
  ThreadData *threads;
} BenchmarkData;

static void
set_module(grn_ctx *context,
           grn_obj *table,
           grn_info_type type,
           const gchar *module)
{
  grn_obj value;
  GRN_TEXT_INIT(&value, 0);
  GRN_TEXT_PUTS(context, &value, module);
  grn_obj_set_info(context, table, type, &value);
  GRN_OBJ_FIN(context, &value);
}

static void
check_error(grn_ctx *context, const gchar *tag)
{
  if (context->rc == GRN_SUCCESS) {
    return;
  }
  g_printerr("%s: <%d>: %s\n", tag, context->rc, context->errbuf);
  exit(EXIT_FAILURE);
}

static void
thread_data_setup(ThreadData *data, guint n_records, guint offset)
{
  grn_ctx *context;
  grn_obj *lexicon;

  data->n_records = n_records;
  data->offset = offset;
  data->rc = GRN_SUCCESS;
  data->error_message = NULL;
  data->context = context = grn_ctx_open(0);
  context->encoding = GRN_ENC_UTF8;
  data->database = grn_db_create(context, NULL, NULL);
  check_error(context, "[setup][database]");
  data->documents =
    grn_table_create(context, NULL, 0, NULL, GRN_OBJ_TABLE_NO_KEY, NULL, NULL);
  check_error(context, "[setup][documents]");
  lexicon = grn_table_create(context,
                             NULL,
                             0,
                             NULL,
                             GRN_OBJ_TABLE_PAT_KEY,
                             grn_ctx_at(context, GRN_DB_SHORT_TEXT),
                             NULL);
  check_error(context, "[setup][lexicon]");
  set_module(context,
             lexicon,
             GRN_INFO_DEFAULT_TOKENIZER,
             "TokenNgram(\"unify_alphabet\", false)");
  check_error(context, "[setup][tokenizer]");
  set_module(context,
             lexicon,
             GRN_INFO_NORMALIZER,
             "NormalizerNFKC(\"version\", \"17.0.0\")");
  check_error(context, "[setup][normalizer]");
  data->index = grn_column_create(context,
                                  lexicon,
                                  "index",
                                  strlen("index"),
                                  NULL,
                                  GRN_OBJ_COLUMN_INDEX | GRN_OBJ_WITH_POSITION,
                                  data->documents);
  check_error(context, "[setup][index]");
}

static void
thread_data_teardown(ThreadData *data)
{
  grn_obj_close(data->context, data->database);
  grn_ctx_close(data->context);
  g_free(data->error_message);
}

static gpointer
update_index(gpointer user_data)
{
  ThreadData *data = user_data;
  grn_ctx *context = data->context;
  grn_obj value;
  guint i;

  GRN_TEXT_INIT(&value, 0);
  for (i = 0; i < data->n_records; i++) {
    guint n = data->offset + i;
    grn_id id = grn_table_add(context, data->documents, NULL, 0, NULL);
    if (context->rc != GRN_SUCCESS) {
      break;
    }
    GRN_BULK_REWIND(&value);
    grn_text_printf(context,
                    &value,
                    "log %u Connection timeout occurred at host-%u%s",
                    n,
                    n % 1000,
                    n % 7 == 0 ? " service outage" : "");
    grn_column_index_update(context, data->index, id, 1, NULL, &value);
    if (context->rc != GRN_SUCCESS) {
      break;
    }
  }
  data->rc = context->rc;
  if (data->rc != GRN_SUCCESS) {
    data->error_message = g_strdup(context->errbuf);
  }
  GRN_OBJ_FIN(context, &value);
  return NULL;
}

static void
bench_setup(gpointer user_data)
{
  BenchmarkData *data = user_data;
  guint i;

  data->threads = g_new0(ThreadData, data->n_threads);
  for (i = 0; i < data->n_threads; i++) {
    thread_data_setup(&(data->threads[i]),
                      data->n_records,
                      i * data->n_records);
  }
}

static void
bench_update(gpointer user_data)
{
  BenchmarkData *data = user_data;
  GThread **threads;
  guint i;

  threads = g_new(GThread *, data->n_threads);
  for (i = 0; i < data->n_threads; i++) {
    threads[i] = g_thread_new("update", update_index, &(data->threads[i]));
  }
  for (i = 0; i < data->n_threads; i++) {
    g_thread_join(threads[i]);
  }
  g_free(threads);
}

static void
bench_teardown(gpointer user_data)
{
  BenchmarkData *data = user_data;
  guint i;

  for (i = 0; i < data->n_threads; i++) {
    ThreadData *thread_data = &(data->threads[i]);
    if (thread_data->rc != GRN_SUCCESS) {
      g_printerr("[update][%u] <%d>: %s\n",
                 i,
                 thread_data->rc,
                 thread_data->error_message);
      exit(EXIT_FAILURE);
    }
    thread_data_teardown(thread_data);
  }
  g_free(data->threads);
  data->threads = NULL;
}

static guint
get_env_uint(const gchar *name, guint default_value)
{
  const gchar *value = g_getenv(name);
  if (!value) {
    return default_value;
  }
  return atoi(value);
}

int
main(int argc, gchar **argv)
{
  grn_rc rc;
  BenchReporter *reporter;
  GPtrArray *data_set;
  GPtrArray *labels;
  gint n;
  guint n_records;
  guint max_n_threads;
  guint n_threads;

  rc = grn_init();
  if (rc != GRN_SUCCESS) {
    g_print("failed to initialize Groonga: <%d>: %s\n",
            rc,
            grn_get_global_error_message());
    return EXIT_FAILURE;
  }
  bench_init(&argc, &argv);

  n = get_env_uint("GROONGA_BENCH_N", 1);
  n_records = get_env_uint("GROONGA_BENCH_N_RECORDS", 10000);
  max_n_threads =
    get_env_uint("GROONGA_BENCH_MAX_N_THREADS", g_get_num_processors());

  reporter = bench_reporter_new();
  data_set = g_ptr_array_new_with_free_func(g_free);
  labels = g_ptr_array_new_with_free_func(g_free);
  for (n_threads = 1; n_threads <= max_n_threads; n_threads *= 2) {
    BenchmarkData *data = g_new0(BenchmarkData, 1);
    gchar *label;
    data->n_threads = n_threads;
    data->n_records = n_records;
    g_ptr_array_add(data_set, data);
    label = g_strdup_printf("%2u %s",
                            n_threads,
                            n_threads == 1 ? "thread" : "threads");
    g_ptr_array_add(labels, label);
    bench_reporter_register(reporter,
                            label,
                            n,
                            bench_setup,
                            bench_update,
                            bench_teardown,
                            data);
  }
  bench_reporter_run(reporter);
  g_object_unref(reporter);
  g_ptr_array_unref(labels);
  g_ptr_array_unref(data_set);

  bench_quit();
  grn_fin();

  return EXIT_SUCCESS;
}
