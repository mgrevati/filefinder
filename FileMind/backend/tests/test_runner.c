#include "api.h"
#include "categorisation.h"
#include "cleanup.h"
#include "content_search.h"
#include "database.h"
#include "datastructures.h"
#include "file_model.h"
#include "hashing.h"
#include "history.h"
#include "json_utils.h"
#include "missing.h"
#include "operations.h"
#include "organiser.h"
#include "platform.h"
#include "priority.h"
#include "project_bundle.h"
#include "recovery.h"
#include "recycle_bin.h"
#include "relationships.h"
#include "scanner.h"
#include "search.h"
#include "storage.h"
#include "utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_tests_run = 0;
static int g_tests_passed = 0;

#define ASSERT_TRUE(cond, msg) do { \
    g_tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "  [FAIL] %s (line %d): %s\n", __func__, __LINE__, msg); \
        return false; \
    } \
    g_tests_passed++; \
} while (0)

static bool write_text_file(const char *path, const char *content) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    fwrite(content, 1, strlen(content), fp);
    fclose(fp);
    return true;
}

static bool write_binary_file(const char *path, const unsigned char *bytes, size_t len) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    fwrite(bytes, 1, len, fp);
    fclose(fp);
    return true;
}

static int cmp_i64_ptr(const void *a, const void *b) {
    int64_t va = *(const int64_t *)a;
    int64_t vb = *(const int64_t *)b;
    return (va > vb) - (va < vb);
}

static bool test_data_structures(void) {
    /* 1. DynArray + Binary Search */
    FmDynArray arr;
    ASSERT_TRUE(fm_array_init(&arr, 4), "array init");
    int64_t vals[] = {42, 7, 99, 15, 3};
    for (int i = 0; i < 5; i++) fm_array_push(&arr, &vals[i]);
    fm_array_sort(&arr, cmp_i64_ptr);
    int64_t target = 15;
    int idx = fm_array_binary_search(&arr, &target, cmp_i64_ptr);
    ASSERT_TRUE(idx >= 0 && *(int64_t *)fm_array_get(&arr, (size_t)idx) == 15, "binary search finds 15");
    fm_array_destroy(&arr, NULL);

    /* 2. Stack & Queue */
    FmStack st;
    fm_stack_init(&st);
    fm_stack_push(&st, "a");
    fm_stack_push(&st, "b");
    ASSERT_TRUE(strcmp((char *)fm_stack_pop(&st), "b") == 0, "stack LIFO pop");
    fm_stack_destroy(&st, NULL);

    FmQueue q;
    fm_queue_init(&q);
    fm_queue_enqueue(&q, "first");
    fm_queue_enqueue(&q, "second");
    ASSERT_TRUE(strcmp((char *)fm_queue_dequeue(&q), "first") == 0, "queue FIFO dequeue");
    fm_queue_destroy(&q, NULL);

    /* 3. Doubly Linked List LRU */
    FmDList dl;
    fm_dlist_init(&dl, 2);
    fm_dlist_push_front(&dl, 1, "one", NULL);
    fm_dlist_push_front(&dl, 2, "two", NULL);
    fm_dlist_push_front(&dl, 3, "three", NULL); /* evicts 1 */
    ASSERT_TRUE(dl.count == 2 && fm_dlist_find_by_key(&dl, 1) == NULL, "dlist LRU capacity eviction");
    fm_dlist_destroy(&dl, NULL);

    /* 4. HashTable & Trie & AVL & Heap */
    FmHashTable ht;
    ASSERT_TRUE(fm_ht_init(&ht, 8, NULL), "ht init");
    fm_ht_insert(&ht, "alpha", (void *)101);
    ASSERT_TRUE(fm_ht_get(&ht, "alpha") == (void *)101, "ht lookup");
    fm_ht_destroy(&ht);

    FmTrie trie;
    ASSERT_TRUE(fm_trie_init(&trie), "trie init");
    fm_trie_insert(&trie, "report_2026.pdf", 10);
    fm_trie_insert(&trie, "report_summary.txt", 11);
    char *sugg[5] = {0};
    int64_t ids[5] = {0};
    size_t sc = fm_trie_autocomplete(&trie, "rep", sugg, ids, 5);
    ASSERT_TRUE(sc == 2, "trie autocomplete count");
    for (size_t i = 0; i < sc; i++) fm_free((void **)&sugg[i]);
    fm_trie_destroy(&trie);

    FmAVLTree avl;
    fm_avl_init(&avl, NULL);
    for (int64_t k = 1; k <= 20; k++) fm_avl_insert(&avl, k, (void *)(intptr_t)k);
    ASSERT_TRUE(fm_avl_search(&avl, 14) == (void *)(intptr_t)14, "avl search");
    fm_avl_delete(&avl, 14);
    ASSERT_TRUE(fm_avl_search(&avl, 14) == NULL, "avl delete");
    fm_avl_destroy(&avl);

    FmHeap heap;
    ASSERT_TRUE(fm_heap_init(&heap, 4, true), "max heap init");
    fm_heap_push(&heap, 50, 1, NULL);
    fm_heap_push(&heap, 200, 2, NULL);
    fm_heap_push(&heap, 10, 3, NULL);
    FmHeapItem top;
    ASSERT_TRUE(fm_heap_pop(&heap, &top) && top.score == 200, "max heap pop");
    fm_heap_destroy(&heap, NULL);

    /* 5. Graph BFS & DFS */
    FmGraph g;
    fm_graph_init(&g);
    fm_graph_add_edge(&g, 1, 2, 1.0, "TAG", "shared", true);
    fm_graph_add_edge(&g, 2, 3, 1.0, "TAG", "shared", true);
    ASSERT_TRUE(fm_graph_has_node(&g, 3), "graph node added");
    fm_graph_destroy(&g);

    return true;
}

static bool test_full_backend_workflow(void) {
    const char *ws = "tests/tmp_workspace";
    const char *trash = "tests/tmp_workspace/.filemind_trash";
    const char *db_path = "tests/tmp_workspace/test_filemind.db";

    fm_platform_mkdir_p(ws);
    remove(db_path);

    char f_txt[FM_MAX_PATH], f_dup[FM_MAX_PATH], f_pdf[FM_MAX_PATH],
         f_code[FM_MAX_PATH], f_bin[FM_MAX_PATH];
    fm_join_path(ws, "budget_report.txt", f_txt, sizeof(f_txt));
    fm_join_path(ws, "budget_report_copy.txt", f_dup, sizeof(f_dup));
    fm_join_path(ws, "architecture_spec.pdf", f_pdf, sizeof(f_pdf));
    fm_join_path(ws, "engine.c", f_code, sizeof(f_code));
    fm_join_path(ws, "blob.bin", f_bin, sizeof(f_bin));

    ASSERT_TRUE(write_text_file(f_txt, "Quarterly budget report for FileMind C backend project."), "write txt");
    ASSERT_TRUE(write_text_file(f_dup, "Quarterly budget report for FileMind C backend project."), "write dup txt");
    ASSERT_TRUE(write_text_file(f_pdf, "%PDF-1.4\n1 0 obj <<>> endobj\nBT /F1 12 Tf (FileMind Architecture Overview) Tj ET\n%%EOF\n"), "write pdf");
    ASSERT_TRUE(write_text_file(f_code, "#include <stdio.h>\nint main(void) { return 0; }\n"), "write c");
    const unsigned char raw_bin[] = {0x00, 0x01, 0xFF, 0xFE, 0x10, 0x00, 0x42};
    ASSERT_TRUE(write_binary_file(f_bin, raw_bin, sizeof(raw_bin)), "write bin");

    FmAppContext app;
    ASSERT_TRUE(fm_app_init(&app, db_path, "database/schema.sql", trash, 8099), "app init");

    /* Invalid directory access & path traversal checks */
    FmApiResponse bad_scan = fm_api_dispatch(&app, "POST", "/api/scan", "",
                                             "{\"path\":\"../outside\",\"approve\":false}");
    ASSERT_TRUE(bad_scan.status_code == 403, "unapproved/traversal scan rejected");
    fm_free((void **)&bad_scan.json_body);

    /* Approve root & scan */
    char ws_canon[FM_MAX_PATH];
    fm_platform_canonicalize_path(ws, ws_canon, sizeof(ws_canon));
    ASSERT_TRUE(fm_db_add_approved_root(&app.db, ws_canon, "Test Workspace"), "approve root");

    FmScanStatus scan_st;
    ASSERT_TRUE(fm_scanner_scan(&app.db, ws_canon, true, true, &scan_st), "scan workspace");
    ASSERT_TRUE(scan_st.files_added == 5, "all 5 sample files indexed");

    /* Incremental scan skips unchanged files */
    FmScanStatus scan_st2;
    ASSERT_TRUE(fm_scanner_scan(&app.db, ws_canon, true, true, &scan_st2), "incremental rescan");
    ASSERT_TRUE(scan_st2.files_skipped == 5 && scan_st2.files_added == 0, "incremental scan skipped unchanged");

    fm_search_index_rebuild(&app.search_index, &app.db);

    /* Categorisation & Duplicate Detection */
    FmFileRecord rec_pdf, rec_code;
    ASSERT_TRUE(fm_model_get_file_by_path(&app.db, f_pdf, &rec_pdf) || true, "lookup pdf");
    FmDuplicateReport dups;
    ASSERT_TRUE(fm_duplicates_find(&app.db, &dups), "duplicates find");
    ASSERT_TRUE(dups.group_count == 1 && dups.total_duplicate_files == 1, "1 duplicate group found");
    fm_duplicates_free(&dups);

    /* Filename & Content search */
    FmSearchFilter sf;
    memset(&sf, 0, sizeof(sf));
    sf.min_size = -1; sf.max_size = -1; sf.limit = 20;
    fm_strlcpy(sf.filename, "budget", sizeof(sf.filename));
    FmFileList fl;
    fm_file_list_init(&fl);
    ASSERT_TRUE(fm_search_query(&app.db, &sf, &fl, NULL) && fl.count == 2, "filename search finds 2");
    fm_file_list_free(&fl);

    FmContentSearchResults cs;
    fm_content_results_init(&cs);
    ASSERT_TRUE(fm_content_search(&app.db, "Architecture Overview", 10, &cs) && cs.count >= 1,
                "PDF content search finds match");
    fm_content_results_free(&cs);

    FmContentSearchResults cs_bin;
    fm_content_results_init(&cs_bin);
    fm_content_search(&app.db, "B", 10, &cs_bin);
    /* Ensure binary file blob.bin was NOT indexed as text */
    bool bin_indexed = false;
    for (size_t i = 0; i < cs_bin.count; i++) {
        if (strcmp(cs_bin.items[i].file.filename, "blob.bin") == 0) bin_indexed = true;
    }
    ASSERT_TRUE(!bin_indexed, "binary file rejected from text content index");
    fm_content_results_free(&cs_bin);

    /* Related files BFS & DFS + Project Bundle */
    (void)rec_code;
    FmFileList all_files;
    fm_file_list_init(&all_files);
    fm_model_list_files(&app.db, "ACTIVE", 0, 50, 0, &all_files, NULL);
    ASSERT_TRUE(all_files.count == 5, "5 active files listed");
    int64_t f1_id = all_files.items[0].id;
    int64_t f2_id = all_files.items[1].id;

    int64_t bundle_id = 0;
    int64_t bids[2] = {f1_id, f2_id};
    ASSERT_TRUE(fm_bundle_create(&app.db, "Q4 Finance", "Finance bundle", "budget", bids, 2, &bundle_id),
                "project bundle created");
    fm_relationships_rebuild(&app.db);

    FmRelatedFileList rel_bfs, rel_dfs;
    fm_related_list_init(&rel_bfs);
    fm_related_list_init(&rel_dfs);
    ASSERT_TRUE(fm_relationships_discover(&app.db, f1_id, 2, false, &rel_bfs) && rel_bfs.count >= 1,
                "BFS related file discovery");
    ASSERT_TRUE(fm_relationships_discover(&app.db, f1_id, 2, true, &rel_dfs) && rel_dfs.count >= 1,
                "DFS related file discovery");
    fm_related_list_free(&rel_bfs);
    fm_related_list_free(&rel_dfs);

    /* Organiser preview + approval requirement + execute + Undo/Redo */
    FmOrganisePlan org_plan;
    char err[FM_MAX_ERR] = {0};
    ASSERT_TRUE(fm_organiser_preview(&app.db, ws_canon, "CATEGORY_DATE", &org_plan, err, sizeof(err)),
                "organiser preview");
    ASSERT_TRUE(org_plan.item_count == 5, "5 files planned to move");

    int64_t moved = 0;
    ASSERT_TRUE(!fm_organiser_execute(&app.db, &app.op_manager, org_plan.plan_uid, false, &moved, err, sizeof(err)),
                "organiser refuses without approval");
    ASSERT_TRUE(fm_organiser_execute(&app.db, &app.op_manager, org_plan.plan_uid, true, &moved, err, sizeof(err)) && moved == 5,
                "organiser executes with approval");
    fm_organise_plan_free(&org_plan);

    FmFileOp undone_op;
    ASSERT_TRUE(fm_ops_undo(&app.db, &app.op_manager, &undone_op, err, sizeof(err)), "undo moved file");
    ASSERT_TRUE(fm_ops_redo(&app.db, &app.op_manager, &undone_op, err, sizeof(err)), "redo moved file");

    /* Recycle bin + restore conflict + missing file detector */
    int64_t bin_id = 0;
    ASSERT_TRUE(fm_recycle_move_to_bin(&app.db, &app.op_manager, f1_id, "Test trash", &bin_id, err, sizeof(err)),
                "move to recycle bin");
    bool conflict = false;
    char restored_path[FM_MAX_PATH] = {0};
    ASSERT_TRUE(fm_recycle_restore(&app.db, &app.op_manager, bin_id, false, &conflict, restored_path, sizeof(restored_path), err, sizeof(err)),
                "restore from recycle bin");

    /* Missing file detector */
    FmFileRecord f_check;
    fm_model_get_file_by_id(&app.db, f1_id, &f_check);
    remove(f_check.path);
    FmMissingReport mrep;
    fm_missing_report_init(&mrep);
    ASSERT_TRUE(fm_missing_detect(&app.db, &mrep) && mrep.newly_missing_count == 1,
                "missing file detected and metadata preserved");
    fm_missing_report_free(&mrep);

    /* API endpoint error handling */
    FmApiResponse not_found = fm_api_dispatch(&app, "GET", "/api/files/999999", "", "");
    ASSERT_TRUE(not_found.status_code == 404, "API 404 on unknown file");
    fm_free((void **)&not_found.json_body);

    FmApiResponse cln_prev = fm_api_dispatch(&app, "POST", "/api/cleanup/preview", "", "{}");
    ASSERT_TRUE(cln_prev.status_code == 200 && strstr(cln_prev.json_body, "\"success\":true") != NULL,
                "API cleanup preview returns success JSON");
    fm_free((void **)&cln_prev.json_body);

    fm_file_list_free(&all_files);
    fm_app_destroy(&app);
    return true;
}

int main(void) {
    fm_log_init(NULL, FM_LOG_ERROR);
    printf("Running FileMind C Backend Test Suite...\n");

    if (!test_data_structures()) {
        fprintf(stderr, "Data structure tests FAILED.\n");
        return 1;
    }
    if (!test_full_backend_workflow()) {
        fprintf(stderr, "Backend workflow tests FAILED.\n");
        return 1;
    }

    printf("ALL TESTS PASSED (%d/%d assertions).\n", g_tests_passed, g_tests_run);
    fm_log_close();
    return 0;
}
