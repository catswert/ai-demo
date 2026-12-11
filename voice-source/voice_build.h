/* Put in front of every file of the voice build (build.ps1: -include).
 * Holds the two compiler settings that would otherwise need quotes on the
 * command line. No eSpeak NG or sanoTTS source is changed. */
#ifndef PATH_ESPEAK_DATA
#define PATH_ESPEAK_DATA "/espk/espeak-ng-data"   /* only a default; the page always passes the folder */
#endif
#if defined(__wasm__)
/* eSpeak NG's own wide-character header maps iswupper() and friends to its
 * Unicode tables, whose functions take an unsigned 32-bit value; the
 * WebAssembly C library declares them with wint_t, a signed int there.
 * Same size, same bits: make it the unsigned type so the two agree. */
#undef __WINT_TYPE__
#define __WINT_TYPE__ unsigned int
#endif
