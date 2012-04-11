#ifdef CONFIG_ANDROID_PMEM
#include <linux/android_pmem.h>
void pxa_add_pmem(char *name, size_t size,
		  int no_allocator,
		  int cached, int buffered);
#endif
