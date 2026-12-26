#ifndef A733_LED_H
#define A733_LED_H
void a733_led_init(void);
void a733_led_stage(int n);         /* 消灯 → n 回点滅 → 消灯 */
void a733_led_on(void);
void a733_led_set(int on);
void a733_led_forever(int pass);    /* 戻らない。pass: 2 秒ごと / それ以外: 速い点滅 */
#endif
