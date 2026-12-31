#include <stddef.h>
/* OpenGNM link test only. Do not load this test binary on a console. */
int module_start(size_t a, const void* p) { (void)a; (void)p; return 0; }
int module_stop(size_t a, const void* p) { (void)a; (void)p; return 0; }
