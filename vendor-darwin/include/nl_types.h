/* nl_types.h - message catalogues, Darwin.
 *
 * Written for this package from the POSIX message-catalogue
 * requirements and Darwin's published form: nl_catd is a
 * pointer to the catalogue descriptor structure, NL_SETD and
 * NL_CAT_LOCALE are both 1, and nl_item (used by
 * <langinfo.h>) is an int.
 */

#ifndef _TINYC_DARWIN_NL_TYPES_H
#define _TINYC_DARWIN_NL_TYPES_H

#define NL_SETD 1
#define NL_CAT_LOCALE 1

typedef struct __nl_cat_d {
	void *__data;
	int __size;
} *nl_catd;

typedef int nl_item;

nl_catd catopen(const char *name, int flag);
char *catgets(nl_catd catd, int set_id, int msg_id,
	const char *default_str);
int catclose(nl_catd catd);

#endif /* _TINYC_DARWIN_NL_TYPES_H */
