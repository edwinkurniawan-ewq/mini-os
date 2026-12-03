#ifndef CLI_H
#define CLI_H

void cli_init(void);
void cli_run(void);

/* Input satu baris dengan echo ke layar (tanpa libc). */
void cli_read_line(char *buf, int maxlen);

/* 1 = mode KERNEL, 0 = ditolak + pesan seragam. */
int cli_require_kernel(const char *cmd);

#endif /* CLI_H */
