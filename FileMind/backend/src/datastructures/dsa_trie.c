#include "dsa_trie.h"
#include "utils.h"
#include <ctype.h>
#include <string.h>

static FmTrieNode *create_trie_node(void) {
    return (FmTrieNode *)fm_calloc(1, sizeof(FmTrieNode));
}

static void destroy_trie_node(FmTrieNode *node) {
    if (!node) return;
    for (int i = 0; i < FM_TRIE_CHILDREN; i++) {
        if (node->children[i]) {
            destroy_trie_node(node->children[i]);
        }
    }
    fm_free((void **)&node->original_word);
    fm_free((void **)&node);
}

bool fm_trie_init(FmTrie *trie) {
    if (!trie) return false;
    trie->root = create_trie_node();
    trie->word_count = 0;
    return trie->root != NULL;
}

bool fm_trie_insert(FmTrie *trie, const char *word, int64_t file_id) {
    if (!trie || !trie->root || !word || word[0] == '\0') return false;
    FmTrieNode *cur = trie->root;
    for (const unsigned char *p = (const unsigned char *)word; *p; p++) {
        unsigned char c = (unsigned char)tolower(*p);
        if (c >= FM_TRIE_CHILDREN) c = '?';
        if (!cur->children[c]) {
            cur->children[c] = create_trie_node();
            if (!cur->children[c]) return false;
        }
        cur = cur->children[c];
        cur->ref_count++;
    }
    if (!cur->is_end) {
        trie->word_count++;
    }
    cur->is_end = true;
    cur->file_id = file_id;
    fm_free((void **)&cur->original_word);
    cur->original_word = fm_strdup(word);
    return true;
}

bool fm_trie_search(const FmTrie *trie, const char *word, int64_t *out_file_id) {
    if (!trie || !trie->root || !word) return false;
    const FmTrieNode *cur = trie->root;
    for (const unsigned char *p = (const unsigned char *)word; *p; p++) {
        unsigned char c = (unsigned char)tolower(*p);
        if (c >= FM_TRIE_CHILDREN) c = '?';
        if (!cur->children[c]) return false;
        cur = cur->children[c];
    }
    if (cur->is_end) {
        if (out_file_id) *out_file_id = cur->file_id;
        return true;
    }
    return false;
}

bool fm_trie_remove(FmTrie *trie, const char *word) {
    if (!trie || !trie->root || !word || word[0] == '\0') return false;
    FmTrieNode *cur = trie->root;
    for (const unsigned char *p = (const unsigned char *)word; *p; p++) {
        unsigned char c = (unsigned char)tolower(*p);
        if (c >= FM_TRIE_CHILDREN) c = '?';
        if (!cur->children[c]) return false;
        cur = cur->children[c];
    }
    if (!cur->is_end) return false;
    cur->is_end = false;
    fm_free((void **)&cur->original_word);
    cur->file_id = 0;
    if (trie->word_count > 0) trie->word_count--;
    return true;
}

static void trie_collect(const FmTrieNode *node, char **out_words, int64_t *out_ids,
                         size_t max_results, size_t *found) {
    if (!node || *found >= max_results) return;
    if (node->is_end && node->original_word) {
        out_words[*found] = fm_strdup(node->original_word);
        if (out_ids) out_ids[*found] = node->file_id;
        (*found)++;
    }
    for (int i = 0; i < FM_TRIE_CHILDREN && *found < max_results; i++) {
        if (node->children[i]) {
            trie_collect(node->children[i], out_words, out_ids, max_results, found);
        }
    }
}

size_t fm_trie_autocomplete(const FmTrie *trie, const char *prefix,
                            char **out_words, int64_t *out_ids, size_t max_results) {
    if (!trie || !trie->root || !prefix || !out_words || max_results == 0) return 0;
    const FmTrieNode *cur = trie->root;
    for (const unsigned char *p = (const unsigned char *)prefix; *p; p++) {
        unsigned char c = (unsigned char)tolower(*p);
        if (c >= FM_TRIE_CHILDREN) c = '?';
        if (!cur->children[c]) return 0;
        cur = cur->children[c];
    }
    size_t found = 0;
    trie_collect(cur, out_words, out_ids, max_results, &found);
    return found;
}

void fm_trie_destroy(FmTrie *trie) {
    if (!trie) return;
    destroy_trie_node(trie->root);
    trie->root = NULL;
    trie->word_count = 0;
}
