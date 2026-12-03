#include <xc.h>
#include <stdint.h>

// ================= C?U HÌNH FUSE BITS =================
#pragma config FOSC = HS        // Th?ch anh ngoài 20MHz (d?i thành XT n?u dùng 4MHz)
#pragma config WDTE = OFF
#pragma config PWRTE = ON
#pragma config BOREN = ON
#pragma config LVP = OFF
#pragma config CPD = OFF
#pragma config WRT = OFF
#pragma config CP = OFF

#define _XTAL_FREQ 20000000

// ================= Ð?NH NGHIA CHÂN =================
// LCD 16x2 (4-bit)
#define LCD_RS RD2
#define LCD_EN RD3
#define LCD_D4 RD4
#define LCD_D5 RD5
#define LCD_D6 RD6
#define LCD_D7 RD7

// Thi?t b? ngoài
#define SERVO1      RB0
#define SERVO2      RB1
#define LED_EXT     RB2
#define BUZZER      RB3

#define WATER_SENS  RC0
#define GAS_SENS    RC1

// M?c logic kích ho?t c?m bi?n (0 = m?c th?p 0V, 1 = m?c cao 5V)
#define WATER_ACTIVE  0
#define GAS_ACTIVE    0

// D?i xung vùng gi?a an toàn (Th?ch anh 20MHz, Prescaler 1:8 -> 1 tick = 1.6us)
// Ð?m b?o quay dúng 90 d? (chênh l?ch 1.0ms) và không ch?m ch?t co khí gây kêu "?c ?c"
#define SERVO_0_DEG   500   // 0.80 ms (Ðóng)
#define SERVO_90_DEG  1125  // 1.80 ms (M? - l?ch 1.0ms = 90 d?)
#define SERVO_PERIOD  12500 // 20.0 ms (Chu k? 50Hz)

// ================= BI?N TOÀN C?C =================
volatile uint16_t s1_pulse = SERVO_0_DEG;
volatile uint16_t s2_pulse = SERVO_0_DEG;
volatile uint8_t  pwm_state = 0;

uint8_t s1_open = 0;       // Tr?ng thái Servo 1 & LED RE0
uint8_t s2_open = 0;       // Tr?ng thái Servo 2 & LED RE1
uint8_t led_ext_st = 0;    // Tr?ng thái LED ngoài (RB2)
uint8_t alarm_st = 0;      // Tr?ng thái c?nh báo khí gas
uint8_t blink_st = 0;      // Tr?ng thái nh?p nháy c?a RE2 & Còi
uint8_t water_latched = 0; // Khóa t?m khi b?m RA1 dóng lúc c?m bi?n v?n u?t
uint8_t last_lcd_mode = 255;

// ================= NG?T TIMER1 ÐI?U KHI?N 2 SERVO =================
void __interrupt() isr(void) {
    if (TMR1IF) {
        TMR1IF = 0;
        uint16_t reload;
        
        if (pwm_state == 0) {
            SERVO1 = 1;
            reload = 65536 - s1_pulse;
            pwm_state = 1;
        } else if (pwm_state == 1) {
            SERVO1 = 0;
            SERVO2 = 1;
            reload = 65536 - s2_pulse;
            pwm_state = 2;
        } else {
            SERVO2 = 0;
            reload = 65536 - (SERVO_PERIOD - s1_pulse - s2_pulse);
            pwm_state = 0;
        }
        
        TMR1H = (uint8_t)(reload >> 8);
        TMR1L = (uint8_t)(reload & 0xFF);
    }
}

void timer1_init(void) {
    T1CON = 0x31; // Prescaler 1:8, xung n?i, b?t Timer1
    TMR1IE = 1;
    PEIE = 1;
    GIE = 1;
}

// ================= HÀM ÐI?U KHI?N LCD 4-BIT =================
void lcd_send_nibble(uint8_t nibble) {
    LCD_D4 = (nibble >> 0) & 1;
    LCD_D5 = (nibble >> 1) & 1;
    LCD_D6 = (nibble >> 2) & 1;
    LCD_D7 = (nibble >> 3) & 1;
    LCD_EN = 1;
    __delay_us(40);
    LCD_EN = 0;
__delay_us(40);
}

void lcd_cmd(uint8_t cmd) {
    LCD_RS = 0;
    lcd_send_nibble(cmd >> 4);
    lcd_send_nibble(cmd & 0x0F);
    if (cmd == 0x01 || cmd == 0x02) __delay_ms(2);
    else __delay_us(80);
}

void lcd_data(uint8_t data) {
    LCD_RS = 1;
    lcd_send_nibble(data >> 4);
    lcd_send_nibble(data & 0x0F);
    __delay_us(80);
}

void lcd_init(void) {
    __delay_ms(20);
    LCD_RS = 0; LCD_EN = 0;
    lcd_send_nibble(0x03); __delay_ms(5);
    lcd_send_nibble(0x03); __delay_us(200);
    lcd_send_nibble(0x03); __delay_us(200);
    lcd_send_nibble(0x02); __delay_us(200);
    lcd_cmd(0x28); // 4-bit, 2 dòng
    lcd_cmd(0x0C); // B?t hi?n th?, t?t con tr?
    lcd_cmd(0x06); // T? d?ng d?ch con tr?
    lcd_cmd(0x01); // Xóa màn hình
}

void lcd_goto(uint8_t row, uint8_t col) {
    lcd_cmd((row == 1 ? 0x80 : 0xC0) + col - 1);
}

void lcd_print(const char *str) {
    while (*str) lcd_data(*str++);
}

// ================= C?P NH?T NGÕ RA (AN TOÀN NG?T) =================
void update_outputs(void) {
    uint16_t new_s1 = s1_open ? SERVO_90_DEG : SERVO_0_DEG;
    uint16_t new_s2 = s2_open ? SERVO_90_DEG : SERVO_0_DEG;
    uint8_t re2_out = alarm_st ? blink_st : 0;

    // Khóa t?m ng?t Timer1 khi ghi bi?n 16-bit và chân PORTB d? tránh méo xung Servo
    TMR1IE = 0;
    s1_pulse = new_s1;
    s2_pulse = new_s2;
    LED_EXT = led_ext_st;
    BUZZER  = re2_out;
    TMR1IE = 1;

    // C?p nh?t 3 LED trên m?ch (RE0, RE1, RE2)
    PORTE = (uint8_t)((re2_out << 2) | (s2_open << 1) | s1_open);
}

void update_lcd_row2(void) {
    uint8_t current_mode = 0;
    
    // Th? t? uu tiên: C?nh báo cháy > C?a ch?n nu?c > C?a h?m > ?n d?nh
    if (alarm_st) {
        current_mode = 3;
    } else if (s2_open) {
        current_mode = 2;
    } else if (s1_open) {
        current_mode = 1;
    } else {
        current_mode = 0;
    }
    
    if (current_mode != last_lcd_mode) {
        last_lcd_mode = current_mode;
        lcd_goto(2, 1);
        switch (current_mode) {
            case 3: lcd_print("CANH BAO CHAY!  "); break;
            case 2: lcd_print("CUA CHAN NUOC MO"); break;
            case 1: lcd_print("CUA HAM MO      "); break;
            default: lcd_print("HE THONG ON DINH"); break;
        }
    }
}

// ================= CHUONG TRÌNH CHÍNH =================
void main(void) {
    ADCON1 = 0x06; // Toàn b? chân PORTA và PORTE là Digital
    CMCON  = 0x07; // T?t b? so sánh
    
    TRISA = 0x07;  // RA0, RA1, RA2 là Input (nút nh?n)
    TRISB = 0x00;  // RB0-RB3 là Output (Servo 1, Servo 2, LED ngoài, Còi)
    TRISC = 0x03;  // RC0 (Nu?c), RC1 (Gas) là Input
    TRISD = 0x00;  // PORTD là Output (LCD)
    TRISE = 0x00;  // RE0, RE1, RE2 là Output (3 LED trên m?ch)
    
    PORTB = 0x00;
    PORTD = 0x00;
    PORTE = 0x00;
    
    lcd_init();
    lcd_goto(1, 1);
    lcd_print("HAM XE THONGMINH");
    
    timer1_init();
    update_outputs();
update_lcd_row2();
    
    uint8_t blink_cnt = 0;
    uint8_t prev_alarm = 0;
    uint8_t water_cnt = 0;
    uint8_t dry_cnt = 0;
    
    while (1) {
        // 1. Nút RA0: B?t/t?t Servo 1 (0° <-> 90°) & LED RE0
        if (RA0 == 0) {
            __delay_ms(20);
            if (RA0 == 0) {
                s1_open = !s1_open;
                update_outputs();
                update_lcd_row2();
                while (RA0 == 0);
                __delay_ms(20);
            }
        }
        
        // 2. Nút RA1: M?/dóng Servo 2 (0° <-> 90°) & LED RE1 (ch? dóng khi nh?n nút này)
        if (RA1 == 0) {
            __delay_ms(20);
            if (RA1 == 0) {
                s2_open = !s2_open;
                if (!s2_open) {
                    water_latched = 1; // Khóa c?m bi?n nu?c ngay khi b?m dóng
                    water_cnt = 0;
                    dry_cnt = 0;
                }
                update_outputs();
                update_lcd_row2();
                while (RA1 == 0);
                __delay_ms(20);
            }
        }
        
        // C?m bi?n nu?c: Có ch?ng nhi?u khi Servo quay
        if (WATER_SENS == WATER_ACTIVE) {
            dry_cnt = 0;
            if (!s2_open && !water_latched) {
                if (++water_cnt >= 10) { // Có nu?c ?n d?nh ~100ms m?i m?
                    water_cnt = 0;
                    s2_open = 1;
                    update_outputs();
                    update_lcd_row2();
                }
            }
        } else {
            water_cnt = 0;
            if (water_latched) {
                if (++dry_cnt >= 100) { // H?t nu?c liên t?c ~1 giây m?i m? khóa l?i
                    dry_cnt = 0;
                    water_latched = 0;
                }
            }
        }
        
        // 3. Nút RA2: B?t/t?t LED ngoài (RB2)
        if (RA2 == 0) {
            __delay_ms(20);
            if (RA2 == 0) {
                led_ext_st = !led_ext_st;
                update_outputs();
                while (RA2 == 0);
                __delay_ms(20);
            }
        }
        
        // 4. C?m bi?n Gas: Báo cháy -> Nh?p nháy RE2 và Còi
        alarm_st = (GAS_SENS == GAS_ACTIVE) ? 1 : 0;
        
        if (alarm_st) {
            if (++blink_cnt >= 25) { // Nh?p nháy m?i 250ms
                blink_cnt = 0;
                blink_st = !blink_st;
                update_outputs();
            }
        } else if (prev_alarm) {
            blink_st = 0;
            blink_cnt = 0;
            update_outputs();
        }
        
        if (alarm_st != prev_alarm) {
            prev_alarm = alarm_st;
            update_lcd_row2();
        }
        
        __delay_ms(10);
    }
}

