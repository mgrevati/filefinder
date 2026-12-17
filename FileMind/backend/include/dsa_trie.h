#ifndef FILEMIND_DSA_TRIE_H
#define FILEMIND_DSA_TRIE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FM_TRIE_CHILDREN 128

typedef struct FmTrieNode {
    struct FmTrieNode *children[FM_TRIE_CHILDREN];
    bool               is_end;
    int64_t            file_id;
    char              *original_word;
    int                ref_count;
} FmTrieNode;

typedef struct {
    FmTrieNode *root;
    size_t      word_count;
} FmTrie;

bool   fm_trie_init(FmTrie *trie);
bool   fm_trie_insert(FmTrie *trie, const char *word, int64_t file_id);
bool   fm_trie_search(const FmTrie *trie, const char *word, int64_t *out_file_id);
bool   fm_trie_remove(FmTrie *trie, const char *word);
size_t fm_trie_autocomplete(const FmTrie *trie, const char *prefix,
                            char **out_words, int64_t *out_ids, size_t max_results);
void   fm_trie_destroy(FmTrie *trie);

#endif /* FILEMIND_DSA_TRIE_H */
