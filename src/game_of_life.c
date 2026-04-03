#include <errno.h>
#include <ncurses.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WIDTH 80
#define HEIGHT 25
#define SPEED_MIN 1
#define SPEED_MAX 255
#define SPEED_START 15

static int wrap_pm1(int v, int dim) {
    if (v < 0) {
        return v + dim;
    }
    if (v >= dim) {
        return v - dim;
    }
    return v;
}

static int count_live_neighbors(const unsigned char* grid, int y, int x) {
    int n = 0;
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            if (dy == 0 && dx == 0) {
                continue;
            }
            int ny = wrap_pm1(y + dy, HEIGHT);
            int nx = wrap_pm1(x + dx, WIDTH);
            n += (int)grid[ny * WIDTH + nx];
        }
    }
    return n;
}

static void compute_next(const unsigned char* cur, unsigned char* nxt) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            int neighbors = count_live_neighbors(cur, y, x);
            int alive = (int)cur[y * WIDTH + x];
            int next = 0;
            if (alive && (neighbors == 2 || neighbors == 3)) {
                next = 1;
            }
            if (!alive && neighbors == 3) {
                next = 1;
            }
            nxt[y * WIDTH + x] = (unsigned char)next;
        }
    }
}

static void swap_buffers(unsigned char** a, unsigned char** b) {
    unsigned char* t = *a;
    *a = *b;
    *b = t;
}

static int read_initial_grid(unsigned char* out) {
    char* line = malloc((size_t)WIDTH + 2U);
    if (line == NULL) {
        fprintf(stderr, "game_of_life: malloc failed: %s\n", strerror(errno));
        return -1;
    }
    for (int row = 0; row < HEIGHT; row++) {
        if (fgets(line, WIDTH + 2, stdin) == NULL) {
            fprintf(stderr, "game_of_life: stdin ended early at row %d (need %d)\n", row + 1, HEIGHT);
            free(line);
            return -1;
        }
        size_t len = strcspn(line, "\r\n");
        if ((int)len != WIDTH) {
            fprintf(stderr, "game_of_life: row %d must be exactly %d characters\n", row + 1, WIDTH);
            free(line);
            return -1;
        }
        for (int col = 0; col < WIDTH; col++) {
            char c = line[col];
            if (c == '*') {
                out[row * WIDTH + col] = 1;
            } else if (c == ' ') {
                out[row * WIDTH + col] = 0;
            } else {
                fprintf(stderr, "game_of_life: invalid character '%c' at row %d col %d\n", c, row + 1,
                        col + 1);
                free(line);
                return -1;
            }
        }
    }
    free(line);
    return 0;
}

static void draw_grid(const unsigned char* grid) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            int idx = y * WIDTH + x;
            (void)mvaddch(y, x, grid[idx] ? '*' : ' ');
        }
    }
}

static void ncurses_cleanup(FILE* tty, SCREEN* scr) {
    (void)endwin();
    if (scr != NULL) {
        delscreen(scr);
    }
    if (tty != NULL) {
        (void)fclose(tty);
    }
}

static int ncurses_start(FILE** tty_out, SCREEN** scr_out) {
    *tty_out = NULL;
    *scr_out = NULL;
    if (isatty(STDIN_FILENO)) {
        if (initscr() == NULL) {
            fprintf(stderr, "game_of_life: initscr() failed\n");
            return -1;
        }
        return 0;
    }
    FILE* tty = fopen("/dev/tty", "r+");
    if (tty == NULL) {
        fprintf(stderr, "game_of_life: cannot open /dev/tty for keyboard (after stdin redirect)\n");
        return -1;
    }
    SCREEN* scr = newterm(NULL, tty, tty);
    if (scr == NULL) {
        fprintf(stderr, "game_of_life: newterm() failed\n");
        (void)fclose(tty);
        return -1;
    }
    (void)set_term(scr);
    *tty_out = tty;
    *scr_out = scr;
    return 0;
}

static void configure_ui(int speed_tenths) {
    (void)cbreak();
    (void)noecho();
    (void)nonl();
    (void)intrflush(stdscr, FALSE);
    (void)keypad(stdscr, TRUE);
    (void)halfdelay(speed_tenths);
}

static int run_loop(unsigned char* cur, unsigned char* nxt) {
    int speed = SPEED_START;
    for (;;) {
        (void)erase();
        draw_grid(cur);
        (void)refresh();
        int ch = getch();
        if (ch == ' ') {
            break;
        }
        if (ch == 'a' || ch == 'A') {
            if (speed > SPEED_MIN) {
                speed--;
            }
            (void)halfdelay(speed);
        } else if (ch == 'z' || ch == 'Z') {
            if (speed < SPEED_MAX) {
                speed++;
            }
            (void)halfdelay(speed);
        }
        compute_next(cur, nxt);
        swap_buffers(&cur, &nxt);
    }
    return 0;
}

static int game_life_main(void) {
    unsigned char* a = calloc((size_t)WIDTH * (size_t)HEIGHT, 1);
    unsigned char* b = calloc((size_t)WIDTH * (size_t)HEIGHT, 1);
    if (a == NULL || b == NULL) {
        fprintf(stderr, "game_of_life: calloc failed: %s\n", strerror(errno));
        free(a);
        free(b);
        return 1;
    }
    if (read_initial_grid(a) != 0) {
        free(a);
        free(b);
        return 1;
    }
    FILE* tty = NULL;
    SCREEN* scr = NULL;
    if (ncurses_start(&tty, &scr) != 0) {
        free(a);
        free(b);
        return 1;
    }
    configure_ui(SPEED_START);
    (void)run_loop(a, b);
    ncurses_cleanup(tty, scr);
    free(a);
    free(b);
    return 0;
}

int main(void) { return game_life_main(); }
