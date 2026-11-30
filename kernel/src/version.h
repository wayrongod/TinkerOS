#ifndef TINKEROS_VERSION_H
#define TINKEROS_VERSION_H

/*
 * The real version is supplied by the Makefile from the top-level VERSION
 * file. This fallback only keeps the source compilable outside the build
 * system.
 */
#ifndef TINKEROS_VERSION
#define TINKEROS_VERSION "dev"
#endif

#endif
