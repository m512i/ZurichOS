/* Shell Commands - General Category
 * help, clear, echo, version, uptime, color, exit, halt, reboot
 */

#include <shell/builtins.h>
#include <kernel/shell.h>
#include <kernel/kernel.h>
#include <drivers/vga.h>
#include <drivers/framebuffer.h>
#include <drivers/pit.h>
#include <mm/pmm.h>
#include <arch/x86/idt.h>
#include <apic/lapic.h>
#include <string.h>

void cmd_clear(int argc, char **argv)
{
    (void)argc; (void)argv;
    vga_clear();
}

void cmd_echo(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (i > 1) vga_putchar(' ');
        vga_puts(argv[i]);
    }
    vga_putchar('\n');
}

void cmd_version(int argc, char **argv)
{
    (void)argc; (void)argv;
    
    vga_puts("ZurichOS v0.1.0\n");
    vga_puts("Built: " __DATE__ " " __TIME__ "\n");
    vga_puts("Architecture: i686 (x86 32-bit)\n");
}

void cmd_uptime(int argc, char **argv)
{
    (void)argc; (void)argv;
    
    uint32_t uptime_sec;
    uint32_t ticks;
    uint32_t freq;
    
    if (idt_is_apic_mode() && lapic_is_enabled()) {
        uptime_sec = lapic_get_uptime_sec();
        ticks = lapic_get_ticks();
        freq = lapic_get_frequency();
    } else {
        uptime_sec = pit_get_uptime_sec();
        ticks = (uint32_t)pit_get_ticks();
        freq = pit_get_frequency();
    }
    
    uint32_t hours = uptime_sec / 3600;
    uint32_t minutes = (uptime_sec % 3600) / 60;
    uint32_t seconds = uptime_sec % 60;
    
    vga_puts("Uptime: ");
    vga_put_dec(hours);
    vga_puts("h ");
    vga_put_dec(minutes);
    vga_puts("m ");
    vga_put_dec(seconds);
    vga_puts("s\n");
    
    vga_puts("Ticks: ");
    vga_put_dec(ticks);
    vga_puts(" (");
    vga_put_dec(freq);
    vga_puts(" Hz)\n");
}

static const uint32_t vga_to_rgb[16] = {
    0x00202020, 
    0x00D23C3C, 
    0x0050C878, 
    0x00E6BE32, 
    0x00648CE6, 
    0x00C864DC, 
    0x0064DCDC, 
    0x00C8C8C8, 
    0x00505050, 
    0x00F05050, 
    0x0078F0A0, 
    0x00FFE650, 
    0x008CB4FF, 
    0x00F08CFF, 
    0x0094E2D5, 
    0x00F0F0F0, 
};

void cmd_color(int argc, char **argv)
{
    if (argc < 2) {
        vga_puts("Usage: color <0-15>\n");
        vga_puts("Colors: 0=black, 1=blue, 2=green, 3=cyan,\n");
        vga_puts("        4=red, 5=magenta, 6=brown, 7=light grey,\n");
        vga_puts("        8=dark grey, 9=light blue, 10=light green,\n");
        vga_puts("        11=light cyan, 12=light red, 13=light magenta,\n");
        vga_puts("        14=yellow, 15=white\n");
        return;
    }
    
    uint8_t color = 0;
    const char *p = argv[1];
    while (*p >= '0' && *p <= '9') {
        color = color * 10 + (*p - '0');
        p++;
    }
    
    if (color > 15) color = 15;
    vga_setcolor(vga_entry_color(color, VGA_COLOR_BLACK));
    /* Also update framebuffer console color so GUI terminal picks it up */
    fb_console_set_color(vga_to_rgb[color], 0x00202020);
    vga_puts("Color changed.\n");
}

void cmd_exit(int argc, char **argv)
{
    (void)argc; (void)argv;
    
    vga_puts("Goodbye!\n");
    vga_puts("System halted.\n");
    
    cli();
    for (;;) {
        hlt();
    }
}

void cmd_halt(int argc, char **argv)
{
    (void)argc; (void)argv;
    
    vga_puts("System halted.\n");
    cli();
    for (;;) hlt();
}

void cmd_reboot(int argc, char **argv)
{
    (void)argc; (void)argv;
    
    vga_puts("Rebooting...\n");
    
    uint8_t good = 0x02;
    while (good & 0x02)
        good = inb(0x64);
    outb(0x64, 0xFE);
    
    hlt();
}

static void nf_put_dec(uint32_t n)
{
    if (n == 0) { fb_console_putchar('0'); return; }
    char buf[12];
    int i = 0;
    while (n > 0) { buf[i++] = '0' + (n % 10); n /= 10; }
    while (--i >= 0) fb_console_putchar(buf[i]);
}

static void nf_get_cpu_brand(char *out, int max)
{
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000000));
    if (eax < 0x80000004) {
        char vendor[13] = {0};
        __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0));
        *(uint32_t *)&vendor[0] = ebx;
        *(uint32_t *)&vendor[4] = edx;
        *(uint32_t *)&vendor[8] = ecx;
        vendor[12] = '\0';
        int j = 0;
        for (int i = 0; vendor[i] && j < max - 1; i++)
            out[j++] = vendor[i];
        out[j] = '\0';
        return;
    }
    uint32_t *p = (uint32_t *)out;
    for (uint32_t leaf = 0x80000002; leaf <= 0x80000004; leaf++) {
        __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(leaf));
        *p++ = eax; *p++ = ebx; *p++ = ecx; *p++ = edx;
    }
    out[48] = '\0';
    char *s = out;
    while (*s == ' ') s++;
    if (s != out) {
        int i = 0;
        while (s[i]) { out[i] = s[i]; i++; }
        out[i] = '\0';
    }
    (void)max;
}

static void nf_get_cpu_vendor(char *out)
{
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0));
    *(uint32_t *)&out[0] = ebx;
    *(uint32_t *)&out[4] = edx;
    *(uint32_t *)&out[8] = ecx;
    out[12] = '\0';
}

void cmd_neofetch(int argc, char **argv)
{
    (void)argc; (void)argv;

    if (!fb_is_available()) {
        vga_puts("neofetch requires framebuffer mode\n");
        return;
    }

    fb_console_begin_batch();

    uint32_t total_mb = pmm_get_total_memory() / (1024 * 1024);
    uint32_t used_mb  = pmm_get_used_memory()  / (1024 * 1024);

    uint32_t uptime_sec;
    if (idt_is_apic_mode() && lapic_is_enabled()) {
        uptime_sec = lapic_get_uptime_sec();
    } else {
        uptime_sec = pit_get_uptime_sec();
    }
    uint32_t up_h = uptime_sec / 3600;
    uint32_t up_m = (uptime_sec % 3600) / 60;
    uint32_t up_s = uptime_sec % 60;

    framebuffer_t *fbi = fb_get_info();
    uint32_t res_w = fbi ? fbi->width  : 0;
    uint32_t res_h = fbi ? fbi->height : 0;
    uint8_t  bpp   = fbi ? fbi->bpp    : 0;

    char cpu_brand[64] = {0};
    nf_get_cpu_brand(cpu_brand, 64);

    char cpu_vendor[16] = {0};
    nf_get_cpu_vendor(cpu_vendor);

    #define ART_COLOR  FB_TERM_CYAN
    #define ART_COLOR2 FB_TERM_BLUE
    #define LABEL_CLR  FB_TERM_CYAN
    #define VALUE_CLR  FB_TERM_FG
    #define SEP_CLR    FB_TERM_FG
    #define USER_CLR   FB_TERM_CYAN
    #define HOST_CLR   FB_TERM_CYAN
    #define DASHES_CLR FB_TERM_FG

    static const char *art[] = {
        "        ..::::::::..        ",
        "    .::'''''''''''''''::.   ",
        "  .:' ZZZZZZZZZZZZZZZ ':.  ",
        "  :' ZZZZZZZZZZZZZZZZZ ':  ",
        "  :.            .ZZZ.  .:  ",
        "  ':.         .ZZZ.  .:'   ",
        "    ':.     .ZZZ.  .:'     ",
        "      ':.  ZZZ. .:'        ",
        "    .:'  .ZZZ.  ':.        ",
        "  .:'  .ZZZ.      ':.      ",
        "  .:  .ZZZ.          :.    ",
        "  :. ZZZZZZZZZZZZZZZZZ.:  ",
        "  ':. ZZZZZZZZZZZZZZZ.:'  ",
        "    '::..............::'    ",
        "        ''::::::::''        ",
    };
    int art_lines = 15;

    #define TOTAL_LINES 18
    #define PAD "                             "

    for (int line = 0; line < TOTAL_LINES; line++) {
        if (line < art_lines) {
            fb_console_set_color((line < 7) ? ART_COLOR : ART_COLOR2, FB_TERM_BG);
            fb_console_puts(art[line]);
        } else {
            fb_console_set_color(FB_TERM_FG, FB_TERM_BG);
            fb_console_puts(PAD);
        }

        switch (line) {
            case 0:
                fb_console_set_color(USER_CLR, FB_TERM_BG);
                fb_console_puts("root");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_putchar('@');
                fb_console_set_color(HOST_CLR, FB_TERM_BG);
                fb_console_puts("zurich");
                break;
            case 1:
                fb_console_set_color(DASHES_CLR, FB_TERM_BG);
                fb_console_puts("-----------");
                break;
            case 2:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("OS");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                fb_console_puts("ZurichOS v0.1.0 i686");
                break;
            case 3:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("Host");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                fb_console_puts(cpu_vendor);
                break;
            case 4:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("Kernel");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                fb_console_puts("0.1.0");
                break;
            case 5:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("Uptime");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                if (up_h > 0) { nf_put_dec(up_h); fb_console_puts(" hour"); if (up_h != 1) fb_console_putchar('s'); fb_console_puts(", "); }
                nf_put_dec(up_m); fb_console_puts(" min"); if (up_m != 1) fb_console_putchar('s');
                fb_console_puts(", ");
                nf_put_dec(up_s); fb_console_puts(" sec"); if (up_s != 1) fb_console_putchar('s');
                break;
            case 6:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("Shell");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                fb_console_puts("zsh 1.0");
                break;
            case 7:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("Resolution");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                nf_put_dec(res_w);
                fb_console_putchar('x');
                nf_put_dec(res_h);
                fb_console_puts(" @ ");
                nf_put_dec(bpp);
                fb_console_puts("bpp");
                break;
            case 8:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("Terminal");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                fb_console_puts("fbcon (");
                nf_put_dec(fbi ? fbi->text_cols : 0);
                fb_console_putchar('x');
                nf_put_dec(fbi ? fbi->text_rows : 0);
                fb_console_putchar(')');
                break;
            case 9:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("CPU");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                fb_console_puts(cpu_brand);
                break;
            case 10:
                fb_console_set_color(LABEL_CLR, FB_TERM_BG);
                fb_console_puts("Memory");
                fb_console_set_color(SEP_CLR, FB_TERM_BG);
                fb_console_puts(": ");
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                nf_put_dec(used_mb);
                fb_console_puts("MiB / ");
                nf_put_dec(total_mb);
                fb_console_puts("MiB");
                break;
            case 11:
                break;
            case 15:
                break;
            case 16: {
                uint32_t bright[] = {
                    FB_RGB(70, 70, 70),
                    FB_RGB(243, 139, 168),
                    FB_RGB(166, 227, 161),
                    FB_RGB(249, 226, 175),
                    FB_RGB(137, 180, 250),
                    FB_RGB(203, 166, 247),
                    FB_RGB(148, 226, 213),
                    FB_RGB(205, 214, 244),
                };
                for (int c = 0; c < 8; c++) {
                    fb_console_set_color(bright[c], bright[c]);
                    fb_console_puts("   ");
                }
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                break;
            }
            case 17: {
                uint32_t dark[] = {
                    FB_RGB(40, 40, 40),
                    FB_RGB(210, 120, 145),
                    FB_RGB(140, 190, 135),
                    FB_RGB(210, 190, 150),
                    FB_RGB(120, 155, 210),
                    FB_RGB(175, 145, 205),
                    FB_RGB(130, 190, 180),
                    FB_RGB(175, 180, 205),
                };
                for (int c = 0; c < 8; c++) {
                    fb_console_set_color(dark[c], dark[c]);
                    fb_console_puts("   ");
                }
                fb_console_set_color(VALUE_CLR, FB_TERM_BG);
                break;
            }
            default:
                break;
        }

        fb_console_putchar('\n');
    }

    fb_console_set_color(FB_TERM_FG, FB_TERM_BG);

    fb_console_end_batch();

    #undef ART_COLOR
    #undef ART_COLOR2
    #undef LABEL_CLR
    #undef VALUE_CLR
    #undef SEP_CLR
    #undef USER_CLR
    #undef HOST_CLR
    #undef DASHES_CLR
    #undef TOTAL_LINES
    #undef PAD
}
