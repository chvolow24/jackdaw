#include "log.h"
#include "thread_safety.h"
#include "tmp.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

static enum log_level PRINT_LOGLEVEL = LOG_WARN;

static FILE *logfile[NUM_JDAW_THREADS] = {0};
static char logfile_path[NUM_JDAW_THREADS][1024];
/* pthread_mutex_t log_mutex; */

static bool log_disabled = false;

void log_disable()
{
    log_disabled = true;
}

const char *log_level_str(enum log_level level)
{
    switch (level) {
    case LOG_FATAL:
	return "FATAL";
    case LOG_ERROR:
	return "ERROR";
    case LOG_WARN:
	return "WARN";
    case LOG_INFO:
	return "INFO";
    case LOG_DEBUG:
	return "DEBUG";
    case NUM_LOG_LEVELS:
        return NULL;
    }
    return NULL;
}


void log_init()
{
    const char *print_loglevel = getenv("LOG_LEVEL");
    if (!print_loglevel) print_loglevel = getenv("LOGLEVEL");
    if (print_loglevel) {
        for (enum log_level l=0; l<NUM_LOG_LEVELS; l++) {
            if (strcmp(log_level_str(l), print_loglevel) == 0) {
                PRINT_LOGLEVEL = l;
                break;
            }
        }
    }

    for (int i=0; i<NUM_JDAW_THREADS; i++) {
	snprintf(logfile_path[i], sizeof(logfile_path[i]), "%s/jackdaw_exec_%s.log", system_tmp_dir(), get_thread_name(i));
	logfile[i] = fopen(logfile_path[i], "w");
	
	if (!logfile[i]) {
	    fprintf(stderr, "Error: unable to open logfile at %s\n", logfile_path[i]);
	}
    }
    /* int err = pthread_mutex_init(&log_mutex, NULL); */
    /* if (err != 0) { */
    /* 	fprintf(stderr, "Error opening log mutex: %s\n", strerror(err)); */
    /* } */
}

void log_quit()
{
    for (int i=0; i<NUM_JDAW_THREADS; i++) {
	if (logfile[i]) {
	    fclose(logfile[i]);
	}
    }
}

const char *timestamp()
{
  struct timeval tv;
  struct tm *timeinfo;
  gettimeofday(&tv, NULL);
  timeinfo = localtime(&tv.tv_sec);
  /* enum jdaw_thread thread = current_thread(); */
  static JDAW_THREAD_LOCAL char buf[64] = {0};
  char *ms_loc = buf + strftime(buf, 64, "%Y-%m-%d %H:%M:%S", timeinfo);
  snprintf(ms_loc, sizeof(buf) - (ms_loc - buf), ".%06ld", tv.tv_usec);
  return buf;
}

void log_tmp(enum log_level level, char *fmt, ...)
{
    if (log_disabled) return;
    #ifndef TESTBUILD
    if (level == LOG_DEBUG) return;
    #endif
    va_list ap1, ap2, ap3;
    va_start(ap1, fmt);
    va_copy(ap2, ap1);
    va_copy(ap3, ap1);
    #ifndef TESTBUILD
    if (level <= LOG_WARN) {
        vfprintf(stderr, fmt, ap1);
    }
    #endif

    enum jdaw_thread thread = current_thread();
    if (thread < NUM_JDAW_THREADS && logfile[thread]) {
	/* fprintf(stderr, "(%s) %s [%s]:f ", log_level_str(level), timestamp_loc, get_thread_name(thread)); */
        if (level < LOG_DEBUG) {
            const char *timestamp_loc = timestamp();
            fprintf(logfile[thread], "(%s) %s [%s]: ", log_level_str(level), timestamp_loc, get_thread_name(thread));
            vfprintf(logfile[thread], fmt, ap2);
	/* va_start(ap, fmt); */
	/* vfprintf(stderr, fmt, ap); */
            fflush(logfile[thread]);
        }
        if (level <= PRINT_LOGLEVEL) {
            FILE *printfile  = stdout;
            if (level <= LOG_WARN) printfile = stderr;
            fprintf(printfile, "(%s) [%s]: ", log_level_str(level), get_thread_name(thread));
            vfprintf(printfile, fmt, ap3);
        }
    } else {
	char buffer[255] = {0};
	vsnprintf(buffer, 255, fmt, ap2);
	fprintf(stderr, "WARNING: Thread logfile not yet created or unset. Log message: %s\n", buffer);
    }
    va_end(ap1);
    va_end(ap2);
    va_end(ap3);
    /* pthread_mutex_unlock(&log_mutex); */
}

void log_tmp_v(enum log_level level, const char *fmt, va_list ap)
{
    #ifndef TESTBUILD
    if (level == LOG_DEBUG) return;
    #endif
    enum jdaw_thread thread = current_thread();
    if (logfile[thread]) {
	const char *timestamp_loc = timestamp();
	fprintf(logfile[thread], "(%s) %s [%s]: ", log_level_str(level), timestamp_loc, get_thread_name(thread));
	vfprintf(logfile[thread], fmt, ap);
	fflush(logfile[thread]);
    } else {
	fprintf(stderr, "Thread \"%s\" logfile not yet created or unset\n", get_thread_name(thread));
    }    
}

void log_print_current_thread()
{
    /* pthread_mutex_lock(&log_mutex); */
    enum jdaw_thread thread = current_thread();
    fflush(logfile[thread]);
    FILE *logread = fopen(logfile_path[thread], "r");
    int c;
    while ((c = fgetc(logread)) != EOF) {
	fputc(c, stderr);
    }
}


static int line_cmp(const void *v1, const void *v2)
{
    /* 1994-04-25 10:03:21.2222 */
    return 0;
    const int ts_fmt_len = 25;
    const char *str1 = *(char **)v1;
    const char *str2 = *(char **)v2;
    while (*str1 != ')') str1++;
    str1++; str1++;
    while (*str2 != ')') str2++;
    str2++; str2++;
    return strncmp(str1, str2, ts_fmt_len);
}

/* Merges all thread logs and prints errors in order */
void log_print_errors()
{
    int lines_cap = 512;
    int num_lines = 0;
    char **lines = malloc(lines_cap * sizeof(char *));
    /* FILE *logfiles[NUM_JDAW_THREADS]; */
    /* bool more_lines[NUM_JDAW_THREADS]; */
    /* char *line_queued[NUM_JDAW_THREADS]; */
    int num_warnings = 0;
    int num_errors = 0;

    for (int i=0; i<NUM_JDAW_THREADS; i++) {
	/* fflush(logfile[i]); */
	FILE *readfile = fopen(logfile_path[i], "r");
	while (1) {
	    char *line = NULL;
	    size_t linecap = 0;
	    ssize_t linelen;

	    linelen = getline(&line, &linecap, readfile);
	    if (linelen <= 0) break;
            if (strncmp(line, "(E", 2) == 0) {
                num_errors++;
            } else if (strncmp(line, "(W", 2) == 0) {
                num_warnings++;
            } else {
                free(line);
                continue;
            }
	    lines[num_lines] = line;
	    num_lines++;
	    if (num_lines == lines_cap) {
		lines_cap *= 2;
		lines = realloc(lines, lines_cap * sizeof(char *));
	    }
	}
	fclose(readfile);
    }

    qsort(lines, num_lines, sizeof(char *), line_cmp);

    for (int i=0; i<num_lines; i++) {
	fprintf(stdout, "%s", lines[i]);
	free(lines[i]);
    }
    fprintf(stderr, "%d errors, %d warnings.\n", num_errors, num_warnings);
    fprintf(stderr, "For a full execution log, run './jackdaw log'\n");
    free(lines);
}

void log_printall()
{
    int lines_cap = 512;
    int num_lines = 0;
    char **lines = malloc(lines_cap * sizeof(char *));
    /* FILE *logfiles[NUM_JDAW_THREADS]; */
    /* bool more_lines[NUM_JDAW_THREADS]; */
    /* char *line_queued[NUM_JDAW_THREADS]; */

    for (int i=0; i<NUM_JDAW_THREADS; i++) {
	/* fflush(logfile[i]); */
	FILE *readfile = fopen(logfile_path[i], "r");
	while (1) {
	    char *line = NULL;
	    size_t linecap = 0;
	    ssize_t linelen;
	    linelen = getline(&line, &linecap, readfile);
	    if (linelen <= 0) break;
	    lines[num_lines] = line;
	    num_lines++;
	    if (num_lines == lines_cap) {
		lines_cap *= 2;
		lines = realloc(lines, lines_cap * sizeof(char *));
	    }
	}
	fclose(readfile);
    }

    qsort(lines, num_lines, sizeof(char *), line_cmp);

    for (int i=0; i<num_lines; i++) {
	fprintf(stdout, "%s", lines[i]);
	free(lines[i]);
    }
    free(lines);

    fprintf(stdout, "... done printing %d lines\n", num_lines);    
}


/* Called from main */
void log_print_last_session()
{
    for (int i=0; i<NUM_JDAW_THREADS; i++) {
	snprintf(logfile_path[i], sizeof(logfile_path[i]), "%s/jackdaw_exec_%s.log", system_tmp_dir(), get_thread_name(i));
    }
    log_printall();

}


void thread_col_print(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char tabs[NUM_JDAW_THREADS * 2 + 1] = {0};
    for (int i=0; i<current_thread() *2; i+=2) {
        tabs[i] = '\t';
        tabs[i + 1] = '\t';
    }
    char new_fmt[strlen(fmt) + 256];
    snprintf(new_fmt, sizeof(new_fmt), "%s(%d: %s): %s", tabs, current_thread(), get_current_thread_name(), fmt);
    new_fmt[sizeof(new_fmt)] = '\0';    
    vprintf(new_fmt, ap);
    va_end(ap);
}
