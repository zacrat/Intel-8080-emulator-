#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <conio.h>
#endif
#include "BIOS.h"

// Emulator state owned by main.c
extern uint8_t memory[65536];
extern uint8_t A, B, C, D, E, H, L;
extern uint16_t SP, PC;
extern uint16_t pop(void);

#define CCP_BASE   0xE400
#define BDOS_ENTRY 0xEC06
#define BIOS 0xFA00
#define DPB (BIOS + 0x40)
#define XLT (BIOS + 0x50)
#define DPH0 (BIOS + 0x70)
#define DIRBUF (BIOS + 0x80)
#define CSV0 (BIOS + 0x100)
#define ALV0 (BIOS + 0x110)

#define BIOS_ENTRIES 17
#define TRACKS 77
#define SPT 26
#define SECSIZE 128
#define DISK_FILE "A.DSK"

enum {
    BIOS_BOOT, BIOS_WBOOT, BIOS_CONST, BIOS_CONIN, BIOS_CONOUT, BIOS_LIST,
    BIOS_PUNCH, BIOS_READER, BIOS_HOME, BIOS_SELDSK, BIOS_SETTRK, BIOS_SETSEC,
    BIOS_SETDMA, BIOS_READ, BIOS_WRITE, BIOS_LISTST, BIOS_SECTRAN
};

static uint8_t ccp_bdos_copy[BIOS - CCP_BASE]; // pristine CCP+BDOS for warm boot
static FILE *disk;
static uint16_t cur_trk, cur_sec, cur_dma;

static void w16(uint16_t a, uint16_t v) {memory[a] = v & 0xff; memory[a + 1] = v >> 8; }

static void set_hl(uint16_t v) { H = v >> 8; L = v & 0xFF; }

static void page_zero(int cold) {
    memory[0] = 0xC3; w16(1, BIOS + 3);       // JMP WBOOT
    memory[5] = 0xC3; w16(6, BDOS_ENTRY);     // JMP BDOS
    if (cold) {
        memory[3] = 0;                        // IOBYTE
        memory[4] = 0;                        // drive A, user 0
    }
}

static void disk_open(void) {
    disk = fopen(DISK_FILE, "r+b");
    if (disk) return;
    disk = fopen(DISK_FILE, "w+b");           // no image yet: create a blank formatted one
    if (!disk) { perror(DISK_FILE); return; }
    uint8_t blank[SECSIZE];
    memset(blank, 0xE5, sizeof blank);
    for (int i = 0; i < TRACKS * SPT; i++) fwrite(blank, 1, SECSIZE, disk);
    fflush(disk);
}

// Returns file offset of the current track/sector, or -1 if out of range.
static long disk_offset(void) {
    if (cur_trk >= TRACKS || cur_sec < 1 || cur_sec > SPT) return -1;
    return ((long)cur_trk * SPT + (cur_sec - 1)) * SECSIZE;
}

static uint8_t disk_read(void) {
    long off = disk_offset();
    if (!disk || off < 0 || fseek(disk, off, SEEK_SET)) return 1;
    uint8_t buf[SECSIZE];
    size_t n = fread(buf, 1, SECSIZE, disk);
    memset(buf + n, 0xE5, SECSIZE - n);
    for (int i = 0; i < SECSIZE; i++) memory[(uint16_t)(cur_dma + i)] = buf[i];
    return 0;
}

static uint8_t disk_write(void) {
    long off = disk_offset();
    if (!disk || off < 0 || fseek(disk, off, SEEK_SET)) return 1;
    uint8_t buf[SECSIZE];
    for (int i = 0; i < SECSIZE; i++) buf[i] = memory[(uint16_t)(cur_dma + i)];
    if (fwrite(buf, 1, SECSIZE, disk) != SECSIZE) return 1;
    fflush(disk);
    return 0;
}

static int key_ready(void) {
#ifdef _WIN32
    return _kbhit();
#else
    return 0;
#endif
}

static uint8_t key_read(void) {
#ifdef _WIN32
    for (;;) {
        int ch = _getch();
        if (ch == 0 || ch == 0xE0) { _getch(); continue; } // swallow function/arrow keys
        return ch & 0x7F;
    }
#else
    int ch = getchar();
    return ch == EOF ? 0x1A : ch & 0x7F;
#endif
}

// Boot: restore CCP+BDOS, reset page zero and enter the CCP with C = current drive/user.
static void boot(int cold) {
    memcpy(&memory[CCP_BASE], ccp_bdos_copy, sizeof ccp_bdos_copy);
    page_zero(cold);
    C = memory[4];
    SP = 0x0100;
    PC = CCP_BASE;
}

// If PC is on a jump-table entry, run that BIOS call in C and return to the caller.
// Returns 1 if a call was handled.
int bios_dispatch(void) {
    if (PC < BIOS) return 0;
    uint16_t off = PC - BIOS;
    if (off >= BIOS_ENTRIES * 3 || off % 3) return 0;

    switch (off / 3) {
        case BIOS_BOOT:  boot(1); return 1;
        case BIOS_WBOOT: boot(0); return 1;   // doesn't return to caller
        case BIOS_CONST:  A = key_ready() ? 0xFF : 0x00; break;
        case BIOS_CONIN:  A = key_read(); break;
        case BIOS_CONOUT: putchar(C & 0x7F); fflush(stdout); break;
        case BIOS_LIST:   break;               // no printer
        case BIOS_PUNCH:  break;
        case BIOS_READER: A = 0x1A; break;     // EOF
        case BIOS_HOME:   cur_trk = 0; break;
        case BIOS_SELDSK: set_hl(C == 0 ? DPH0 : 0); break;
        case BIOS_SETTRK: cur_trk = (B << 8) | C; break;
        case BIOS_SETSEC: cur_sec = (B << 8) | C; break;
        case BIOS_SETDMA: cur_dma = (B << 8) | C; break;
        case BIOS_READ:   A = disk_read(); break;
        case BIOS_WRITE:  A = disk_write(); break;
        case BIOS_LISTST: A = 0xFF; break;
        case BIOS_SECTRAN: {
            uint16_t sector = (B << 8) | C, table = (D << 8) | E;
            set_hl(table && sector < SPT ? memory[table + sector] : sector);
            break;
        }
    }
    PC = pop();   // RET
    return 1;
}

// Call after the CCP and BDOS are loaded. Builds the BIOS tables, sets up page zero
// and points the CPU at the CCP.
void bios_install(void) {
    memcpy(ccp_bdos_copy, &memory[CCP_BASE], sizeof ccp_bdos_copy);

    for (int i = 0; i < BIOS_ENTRIES; i++) {
        uint16_t a = BIOS + i*3;
        memory[a] = 0xC3; w16(a + 1, a);
    }

    w16(DPB+0, 26); memory[DPB+2] = 3; memory[DPB+3] = 7; memory[DPB+4] = 0;
    w16(DPB+5, 242); w16(DPB+7, 63); memory[DPB+9] = 0xC0; memory[DPB+10] = 0;
    w16(DPB+11, 16); w16(DPB+13, 2);

    static const uint8_t xlt[26] = {1,7,13,19,25,5,11,17,23,3,9,15,21,
                                    2,8,14,20,26,6,12,18,24,4,10,16,22};
    memcpy(&memory[XLT], xlt, 26);

    w16(DPH0+0, XLT);w16(DPH0+2, 0); w16(DPH0+4, 0); w16(DPH0+6, 0);
    w16(DPH0+8, DIRBUF); w16(DPH0+10, DPB); w16(DPH0+12, CSV0); w16(DPH0+14, ALV0);

    disk_open();
    boot(1);
}
