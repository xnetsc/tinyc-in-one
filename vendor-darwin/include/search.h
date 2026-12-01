/* search.h - search tables, Darwin.
 *
 * Written for this package from the POSIX search requirements
 * and Darwin's published form: ENTRY is a key/data pair, and
 * the platform carries no reentrant (_r) variants of the hash
 * calls.
 */

#ifndef _TINYC_DARWIN_SEARCH_H
#define _TINYC_DARWIN_SEARCH_H

#include <sys/types.h>

typedef struct entry {
	char *key;
	void *data;
} ENTRY;

typedef enum {
	FIND, ENTER
} ACTION;

typedef enum {
	preorder, postorder, endorder, leaf
} VISIT;

int hcreate(size_t nel);
void hdestroy(void);
ENTRY *hsearch(ENTRY item, ACTION action);
void insque(void *element, void *pred);
void *lfind(const void *key, const void *base, size_t *nmemb,
	size_t size, int (*compar)(const void *, const void *));
void *lsearch(const void *key, void *base, size_t *nmemb,
	size_t size, int (*compar)(const void *, const void *));
void remque(void *element);
void *tdelete(const void *key, void **rootp,
	int (*compar)(const void *, const void *));
void *tfind(const void *key, void *const *rootp,
	int (*compar)(const void *, const void *));
void *tsearch(const void *key, void **rootp,
	int (*compar)(const void *, const void *));
void twalk(const void *root,
	void (*action)(const void *, VISIT, int));

#endif /* _TINYC_DARWIN_SEARCH_H */
