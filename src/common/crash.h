/* Crash and error reports.
 *
 * Every program installs a crash handler at start (nr_crash_init). When the
 * process crashes (Windows: unhandled exception; POSIX: SIGSEGV, SIGBUS,
 * SIGFPE, SIGILL, SIGABRT) a report nrengine-crash-<time>.txt is written to
 * the user folder with the version, the commit, the system, the cause and
 * the last log lines, followed by instructions saying where to report it.
 *
 * The issue address is fixed at build time from the `origin` remote of the
 * git checkout, so a build made from a fork sends reports to that fork. It
 * can be overridden with -DNR_ISSUES_URL=... (CMake).
 *
 * nr_crash_note_errors() appends the same instructions to the normal log at
 * exit when errors were logged. */
#ifndef NR_CRASH_H
#define NR_CRASH_H

#include "common.h"

/* program: "nrengine", "nrlauncher", ...; report_dir: where reports go */
void nr_crash_init(const char *program, const char *report_dir);
/* where problems are reported (an https URL, or a text when unknown) */
const char *nr_issues_url(void);
const char *nr_build_commit(void);
/* Writes a report with the given cause to path (used by the handler and by
 * tests). Returns false if the file could not be written. */
bool nr_crash_write_report(const char *path, const char *cause);
/* At exit: if errors were logged, adds the reporting instructions to the log. */
void nr_crash_note_errors(void);

#endif
