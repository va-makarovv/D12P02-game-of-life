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

/* сдвигает координату на торе: отрицательные и >= dim заворачиваются в диапазон 0..dim-1 */
static int wrap_pm1(int v, int dim) {
    int res = v;
    if (v < 0) {
        res = v + dim;
    } else if (v >= dim) {
        res = v - dim;
    }
    return res;
}

/* считает живых соседей восьмерки вокруг клетки (y,x) с учётом тороидальных краёв */
static int count_live_neighbors(const unsigned char* grid, int y, int x) {
    int n = 0;
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            if (!(dy == 0 && dx == 0)) {
                int ny = wrap_pm1(y + dy, HEIGHT);
                int nx = wrap_pm1(x + dx, WIDTH);
                n += (int)grid[ny * WIDTH + nx];
            }
        }
    }
    return n;
}

/* строит следующее поколение по правилам конвея: cur читает, результат в nxt */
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

/* меняет местами два указателя на буферы сетки */
static void swap(unsigned char** a, unsigned char** b) {
    unsigned char* t = *a;
    *a = *b;
    *b = t;
}

/* парсит одну строку line длины width в ряд row сетки: * живая, пробел мёртвая, иначе ошибка */
static int parse_grid_row(const char* line, int row, unsigned char* out) {
    int res = 0;
    for (int col = 0; col < WIDTH && res == 0; col++) {
        char c = line[col];
        if (c == '*') {
            out[row * WIDTH + col] = 1;
        } else if (c == ' ') {
            out[row * WIDTH + col] = 0;
        } else {
            printf("Ошибка: недопустимый символ '%c' (строка %d, столбец %d)\n", c, row + 1, col + 1);
            res = -1;
        }
    }
    return res;
}

/* читает с stdin height строк по width символов в out, проверяет длину и символы */
static int read_initial_grid(unsigned char* out) {
    int res = 0;
    char* line = malloc((size_t)WIDTH + 2U);
    if (line == NULL) {
        printf("Ошибка: не удалось выделить память (malloc)\n");
        res = -1;
    } else {
        for (int row = 0; row < HEIGHT && res == 0; row++) {
            if (fgets(line, WIDTH + 2, stdin) == NULL) {
                printf("Ошибка: неожиданный конец ввода, строка %d (нужно %d)\n", row + 1, HEIGHT);
                res = -1;
            } else {
                size_t len = strcspn(line, "\r\n");
                if ((int)len != WIDTH) {
                    printf("Ошибка: строка %d должна быть ровно из %d символов\n", row + 1, WIDTH);
                    res = -1;
                } else {
                    res = parse_grid_row(line, row, out);
                }
            }
        }
        free(line);
    }
    return res;
}

/* рисует сетку в ncurses: * и пробел по координатам */
static void draw_grid(const unsigned char* grid) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            int idx = y * WIDTH + x;
            (void)mvaddch(y, x, grid[idx] ? '*' : ' ');
        }
    }
}

/* закрывает ncurses: endwin, при необходимости delscreen и fclose на отдельном tty */
static void ncurses_cleanup(FILE* tty, SCREEN* scr) {
    (void)endwin();
    if (scr != NULL) {
        delscreen(scr);
    }
    if (tty != NULL) {
        (void)fclose(tty);
    }
}

/* включает ncurses: если stdin терминал — initscr, иначе экран и клавиатура через /dev/tty */
static int ncurses_start(FILE** tty_out, SCREEN** scr_out) {
    int res = 0;
    FILE* tty = NULL;
    SCREEN* scr = NULL;
    *tty_out = NULL;
    *scr_out = NULL;
    if (isatty(STDIN_FILENO)) {
        if (initscr() == NULL) {
            printf("Ошибка: initscr() не удался\n");
            res = -1;
        }
    } else {
        tty = fopen("/dev/tty", "r+");
        if (tty == NULL) {
            printf("Ошибка: не удалось открыть /dev/tty (ввод перенаправлен)\n");
            res = -1;
        } else {
            scr = newterm(NULL, tty, tty);
            if (scr == NULL) {
                printf("Ошибка: newterm() не удался\n");
                (void)fclose(tty);
                res = -1;
            } else {
                (void)set_term(scr);
                *tty_out = tty;
                *scr_out = scr;
            }
        }
    }
    return res;
}

/* настройки ввода: cbreak, без echo, keypad, halfdelay — пауза ожидания getch в 0.1 с */
static void configure_ui(int speed_tenths) {
    (void)cbreak();
    (void)noecho();
    (void)nonl();
    (void)intrflush(stdscr, FALSE);
    (void)keypad(stdscr, TRUE);
    (void)halfdelay(speed_tenths);
}

/* цикл пока не пробел: рисует поколение, ждёт клавишу, a/z меняют скорость, иначе тик симуляции */
static int run_loop(unsigned char* cur, unsigned char* nxt) {
    int res = 0;
    int speed = SPEED_START;
    int done = 0;
    while (!done) {
        (void)erase();
        draw_grid(cur);
        (void)refresh();
        /* getch (ncurses): читает одну клавишу из stdscr; при halfdelay ждёт не дольше заданного
           интервала — если время вышло, возвращает ERR (тогда тоже делаем тик симуляции). */
        int ch = getch();
        if (ch == ' ') {
            done = 1;
        } else {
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
            swap(&cur, &nxt);
        }
    }
    return res;
}

/* два буфера, ввод сетки, старт ncurses, цикл игры, очистка и освобождение памяти */
static int game_life_main(void) {
    int res = 0;
    unsigned char* a = calloc((size_t)WIDTH * (size_t)HEIGHT, 1);
    unsigned char* b = calloc((size_t)WIDTH * (size_t)HEIGHT, 1);
    if (a == NULL || b == NULL) {
        printf("Ошибка: не удалось выделить память (calloc)\n");
        res = 1;
    } else if (read_initial_grid(a) != 0) {
        res = 1;
    } else {
        FILE* tty = NULL;
        SCREEN* scr = NULL;
        if (ncurses_start(&tty, &scr) != 0) {
            res = 1;
        } else {
            configure_ui(SPEED_START);
            (void)run_loop(a, b);
            ncurses_cleanup(tty, scr);
        }
    }
    free(a);
    free(b);
    return res;
}

/* точка входа: делегирует всё в game_life_main и возвращает её код */
int main(void) {
    int res = game_life_main();
    return res;
}
