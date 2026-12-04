// Scope these aliases to the clausal solver's allocations.
#define malloc  embedded_malloc
#define calloc  embedded_calloc
#define realloc embedded_realloc
#define free    embedded_free
#define strdup  embedded_strdup
#define strndup embedded_strndup
