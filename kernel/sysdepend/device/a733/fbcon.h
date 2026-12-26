/* fbcon.h — 画面に起動の記録を出す（Orange Pi 4 Pro） */
#ifndef A733_FBCON_H
#define A733_FBCON_H
#include <stdint.h>

int  a733_fbcon_init(uint64_t dtb);     /* 画面が見つかれば 1 */
void a733_fbcon_putc(char c);           /* 画面がなければ何もしない */

#endif
