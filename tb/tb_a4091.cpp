// tb_a4091.cpp - testbench for the A4091 SCSI card (rtl/a4091/: the board
// around retrochips' NCR 53C710, built with a cable and one retrochips
// scsi_target on it, a4091_cable.sv).
//
// Expectations: the Zorro III Bus Specification chapter 8 (the 44h word,
// 4Ch, /CFGOUT); the ReA4091 firmware's a4091.h and rom.S for the board
// (the configuration space IS the ROM's first 128 bytes, ROM byte n at
// +4n on D31-D24, the chip at +800000h, quick interrupts at +880003h, the
// switches at +8C0003h, IRQ 3 = /INT2); Linux zorro7xx.c (the chip's
// offset, IRQ_AMIGA_PORTS); and for everything the chip does, the NCR
// 53C710 Data Manual as retrochips' tb_ncr53c710_scsi_bus.cpp assembles
// its SCRIPTS (the same encodings are used here, figure by figure).
//
// The ROM is this testbench's: an image laid out as rom.S lays out its
// first 128 bytes (er_Type 90h, 0202h/54h, flags 30h, serial 002A0027,
// diagnostic vector 0200h), and code bytes after. If the ReA4091 release's
// a4091.rom is present on this machine (A4091_ROM, or the default path),
// a last test reads ITS configuration space too; nothing of it is in this
// repository.
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Va4091_cable.h"
#include "verilated.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static Va4091_cable *m;
static int checks, fails;
static uint64_t ncyc;

static void ck(const char *what, uint64_t got, uint64_t want) {
    checks++;
    if (got == want) printf("  ok   %s\n", what);
    else { printf("  FAIL %s: got %llx want %llx\n", what, (unsigned long long)got, (unsigned long long)want); fails++; }
}

// ---- the ROM, as rom.S lays out its first 128 bytes ----------------------
static uint8_t rom[65536];
static void rom_build(uint8_t type, uint8_t prod, uint8_t flags, uint16_t manuf,
                      uint32_t serial, uint16_t diag) {
    uint8_t er[16] = { type, prod, flags, 0, (uint8_t)(manuf >> 8), (uint8_t)manuf,
                       (uint8_t)(serial >> 24), (uint8_t)(serial >> 16), (uint8_t)(serial >> 8),
                       (uint8_t)serial, (uint8_t)(diag >> 8), (uint8_t)diag, 0, 0, 0, 0 };
    for (int i = 0; i < 65536; i++) rom[i] = (uint8_t)(i * 13 + 7);
    for (int r = 0; r < 64; r++) {
        uint8_t b = r < 16 ? er[r] : 0;
        uint8_t hi = (uint8_t)((b & 0xF0) | 0x0F), lo = (uint8_t)((b << 4) | 0x0F);
        if (r != 0) {                   // every register but er_Type complemented
            hi = (uint8_t)((~b & 0xF0) | 0x0F);
            lo = (uint8_t)(((~b & 0x0F) << 4) | 0x0F);
        }
        rom[r] = hi;
        rom[0x40 + r] = lo;
    }
}

// ---- the bus memory the chip masters: 1 MiB at 07000000h, big-endian ----
static const uint32_t MEMB = 0x07000000u, MEMSZ = 1u << 20;
static std::vector<uint8_t> mem(MEMSZ);
static int m_wait;
static uint32_t n_mreq;
static bool m_bad;
static void poke32(uint32_t a, uint32_t v) {
    for (int k = 0; k < 4; k++) mem[a - MEMB + k] = (uint8_t)(v >> (24 - 8 * k));
}
static uint32_t asm_at;
static void emit(uint32_t w) { poke32(asm_at, w); asm_at += 4; }
static void emit2(uint32_t a, uint32_t b) { emit(a); emit(b); }

// ---- the target's disk host side (scsi_target's command interface) -----
static struct {
    bool acked; int dir; uint32_t len; uint8_t status;
    std::vector<uint8_t> din; size_t dpos; uint8_t cdb[16]; int ncmds;
} host;
static void host_command() {
    for (int i = 0; i < 16; i++) host.cdb[i] = (m->cmd_cdb[3 - i / 4] >> (24 - 8 * (i % 4))) & 0xff;
    host.ncmds++;
    host.din.clear(); host.dpos = 0; host.dir = 0; host.len = 0; host.status = 0;
    if (host.cdb[0] == 0x12) {
        uint8_t inq[36] = {0x00, 0x00, 0x02, 0x02, 31, 0, 0, 0};
        memcpy(inq + 8, "AMICHIPS", 8);
        memcpy(inq + 16, "A4091 TEST DISK ", 16);
        memcpy(inq + 32, "4091", 4);
        uint32_t n = host.cdb[4] < 36 ? host.cdb[4] : 36;
        host.din.assign(inq, inq + n);
        host.dir = 1; host.len = n;
    } else if (host.cdb[0] != 0x00) host.status = 2;
}

static bool int2_seen;
static void tick() {
    m->clk = 0;
    // the target's host
    m->cmd_ack = m->cmd_valid && !host.acked;
    bool f_cmd = m->cmd_ack, f_rsp = m->rsp_ready;
    if (f_cmd) host_command();
    m->rsp_valid = m->rsp_ready;
    m->rsp_dir = host.dir; m->rsp_len = host.len; m->rsp_status = host.status;
    m->di_valid = host.dpos < host.din.size();
    m->di_byte = m->di_valid ? host.din[host.dpos] : 0;
    bool f_di = m->di_valid && m->di_ready;
    m->do_ready = 1;
    // the bus memory: an answer two clocks after the request
    m->m_ack = 0; m->m_err = 0;
    bool do_wr = false;
    uint32_t wa = 0, wd = 0; unsigned wbe = 0;
    if (m->m_req) {
        if (m_wait < 2) m_wait++;
        else {
            m_wait = 0;
            uint32_t a = m->m_addr;
            n_mreq++;
            if (a < MEMB || a >= MEMB + MEMSZ) { m->m_err = 1; m_bad = true; }
            else {
                uint32_t v = 0;
                for (int k = 0; k < 4; k++) v |= (uint32_t)mem[a - MEMB + k] << (24 - 8 * k);
                m->m_rdata = v;
                if (m->m_we) { do_wr = true; wa = a; wd = m->m_wdata; wbe = m->m_be; }
                m->m_ack = 1;
            }
        }
    } else m_wait = 0;
    m->eval();
    m->clk = 1; m->eval();
    if (do_wr)
        for (int k = 0; k < 4; k++)
            if (wbe & (8 >> k)) mem[wa - MEMB + k] = (uint8_t)(wd >> (24 - 8 * k));
    if (f_cmd) host.acked = true;
    if (f_rsp) host.acked = false;
    if (f_di) host.dpos++;
    // the ROM: a block RAM behind the board's registered address, so the
    // byte at rom_addr two clocks after (ROM_LAT 2): one clock of delay here
    static uint16_t rom_a1;
    m->rom_rdata = rom[rom_a1];
    rom_a1 = m->rom_addr;
    if (m->int2_pull) int2_seen = true;
    ncyc++;
}
static void run(int n) { for (int i = 0; i < n; i++) tick(); }

// ---- the CPU's side: one access on the slot ------------------------------
static uint32_t acc(uint32_t a, int size, bool we, uint32_t v, bool *slave = nullptr) {
    uint32_t sh = a & 3;
    m->z_addr = a & ~3u;
    m->z_be = size == 4 ? 0xF : size == 2 ? (sh < 2 ? 0xC : 0x3) : (8 >> sh);
    m->z_we = we;
    m->z_wdata = size == 4 ? v : size == 2 ? (v & 0xFFFF) << (16 - 8 * sh) : (v & 0xFF) << (24 - 8 * sh);
    m->z_req = 1;
    int n = 0;
    do { tick(); n++; } while (!m->z_ack && n < 100);
    uint32_t d = m->z_rdata;
    if (slave) *slave = m->z_slave;
    if (n >= 100) { printf("  FAIL no z_ack at %08x\n", a); fails++; }
    m->z_req = 0;
    tick();
    return size == 4 ? d : size == 2 ? (d >> (16 - 8 * sh)) & 0xFFFF : (d >> (24 - 8 * sh)) & 0xFF;
}
static uint8_t er(uint32_t r) {
    uint8_t hi = acc(0xFF000000u + r, 1, false, 0) >> 4, lo = acc(0xFF000100u + r, 1, false, 0) >> 4;
    uint8_t b = (uint8_t)(hi << 4 | lo);
    return r == 0 ? b : (uint8_t)~b;
}

// ---- the chip's registers through the board ------------------------------
// Lane k of longword n is the register at little-endian address 4n+k, so a
// big-endian CPU finds register L at byte 4n + 3 - k.
static const uint32_t B = 0x40000000u, NCR = B + 0x800000u;
enum { SCNTL0 = 0x00, SCNTL1 = 0x01, SIEN = 0x03, SCID = 0x04, SFBR = 0x08, DSTAT = 0x0C,
       SSTAT0 = 0x0D, DSA = 0x10, ISTAT = 0x21, DSP = 0x2C, DSPS = 0x30, SCRATCH = 0x34,
       DMODE = 0x38, DIEN = 0x39, DCNTL = 0x3B };
static uint32_t cpu_addr(int le) { return NCR + (uint32_t)(le & ~3) + 3 - (uint32_t)(le & 3); }
static uint8_t rd8(int le) { return (uint8_t)acc(cpu_addr(le), 1, false, 0); }
static void wr8(int le, uint8_t v) { acc(cpu_addr(le), 1, true, v); }
// a longword register: the chip's value, whose byte k is register 4n+k
static uint32_t rd32(int le) {
    uint32_t d = acc(NCR + (uint32_t)le, 4, false, 0);
    return d;   // lane k = D(8k+7..8k) = register byte k: the value as the chip has it
}
static void wr32(int le, uint32_t v) { acc(NCR + (uint32_t)le, 4, true, v); }

// SCRIPTS (NCR 53C710 Data Manual chapter 5; as retrochips' testbench)
enum { PH_DOUT = 0, PH_DIN = 1, PH_CMD = 2, PH_STAT = 3, PH_MOUT = 6, PH_MIN = 7 };
static uint32_t MOVE(int ph, uint32_t n) { return (1u << 27) | ((uint32_t)ph << 24) | (n & 0xffffff); }
enum { IO_SELECT = 0, IO_WAIT_DISC = 1, IO_CLEAR = 4 };
static uint32_t IO(int opc, int id_bits = 0, bool atn = false, uint32_t flags = 0) {
    return (1u << 30) | ((uint32_t)opc << 27) | ((uint32_t)atn << 24) | ((uint32_t)(id_bits & 0xff) << 16) | flags;
}
static uint32_t INT() { return (2u << 30) | (3u << 27) | (1u << 19); }
static uint32_t MMOVE(uint32_t n) { return (3u << 30) | (n & 0xffffff); }
static bool wait_stop(int max) {
    for (int i = 0; i < max; i++) {
        if (rd8(ISTAT) & 3) return true;
        run(20);
    }
    return false;
}

static void reset() {
    m->rst = 1; m->z_req = 0; m->cfgin = 1; m->switches = 0xF7; m->id_mask = 1 << 2;
    m->tgt_tick = 1; m->m_ack = 0; m->m_err = 0;
    run(8);
    m->rst = 0; run(8);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    m = new Va4091_cable;
    rom_build(0x90, 0x54, 0x30, 0x0202, 0x002A0027, 0x0200);
    reset();

    printf("a4091: the configuration space is the ROM\n");
    ck("er_Type 90h (Zorro III, ROM, 16M)", er(0x00), 0x90);
    ck("er_Product 54h", er(0x04), 0x54);
    ck("er_Flags 30h (extended size, Zorro III)", er(0x08), 0x30);
    ck("er_Manufacturer 0202h", (er(0x10) << 8) | er(0x14), 0x0202);
    ck("er_SerialNumber 002A0027h",
       ((uint32_t)er(0x18) << 24) | (er(0x1C) << 16) | (er(0x20) << 8) | er(0x24), 0x002A0027);
    ck("er_InitDiagVec 0200h", (er(0x28) << 8) | er(0x2C), 0x0200);
    ck("ROM byte 1's high nybble on D31-D28 at FF000004h", acc(0xFF000004u, 4, false, 0) >> 28, rom[1] >> 4);
    ck("ROM byte 41h's high nybble at FF000104h", acc(0xFF000104u, 1, false, 0) >> 4, rom[0x41] >> 4);
    m->cfgin = 0;
    { bool sl; acc(0xFF000000u, 1, false, 0, &sl); ck("not its turn: no answer", sl, 0); }
    m->cfgin = 1;
    acc(0xFF000044u, 2, true, 0x4000);
    ck("a word at 44h configures", m->configured, 1);
    ck("base A31-A24 40h", m->base, 0x40);
    ck("/CFGOUT", m->cfgout, 1);
    { bool sl; acc(0xFF000000u, 1, false, 0, &sl); ck("the configuration space gone", sl, 0); }

    printf("a4091: the board\n");
    ck("ROM byte 80h's nybbles on D31-D28 and D15-D12 at +200h", acc(B + 0x200, 4, false, 0),
       0x0FFF0FFFu | ((uint32_t)(rom[0x80] >> 4) << 28) | ((uint32_t)(rom[0x80] & 15) << 12));
    ck("RomFetch: the byte at +200h, high nybble", acc(B + 0x200, 1, false, 0) >> 4, rom[0x80] >> 4);
    ck("RomFetch: the byte at +202h, low nybble", acc(B + 0x202, 1, false, 0) >> 4, rom[0x80] & 15);
    ck("ROM byte FFFFh at +3FFFCh", acc(B + 0x3FFFC, 2, false, 0), 0x0FFFu | ((rom[0xFFFF] >> 4) << 12));
    ck("+40000h is the ROM again", acc(B + 0x40004, 1, false, 0) >> 4, rom[1] >> 4);
    ck("switches at +8C0003h", acc(B + 0x8C0003, 1, false, 0), 0xF7);
    acc(B + 0x880003, 1, true, 0x5D);
    ck("the quick interrupt byte at +880003h", acc(B + 0x880003, 1, false, 0), 0x5D);
    { bool sl; acc(B + 0x900000, 4, false, 0, &sl); ck("+900000h not decoded", sl, 0); }
    { bool sl; acc(B + 0x1000000, 4, false, 0, &sl); ck("not 16M above", sl, 0); }
    { bool sl; acc(B - 0x1000000, 4, false, 0, &sl); ck("not 16M below", sl, 0); }

    printf("a4091: the 53C710's registers at +800000h\n");
    wr32(SCRATCH, 0x11223344u);
    ck("SCRATCH as a longword", rd32(SCRATCH), 0x11223344u);
    wr8(SCRATCH + 0, 0xA5);
    ck("its byte 0 is the byte at +37h, lane 0", rd32(SCRATCH), 0x112233A5u);
    ck("+800040h repeats the registers", acc(NCR + 0x40 + SCRATCH, 4, false, 0), 0x112233A5u);
    ck("DSTAT after reset: DFE", rd8(DSTAT), 0x80);

    printf("a4091: SCRIPTS from the bus (master)\n");
    wr8(DCNTL, 0x01);                       // SCLK/2 (CF 00), COM
    wr8(DIEN, 0x3F);
    asm_at = MEMB + 0x1000;
    // a memory move across the bus, odd to odd (A1-A0 must agree, p. 5-17)
    for (int i = 0; i < 16; i++) mem[0x2000 + i] = (uint8_t)(0xC0 + i);
    emit(MMOVE(6)); emit(MEMB + 0x2001); emit(MEMB + 0x3001);
    // one into the chip's own SCRATCH: MSELF, not the bus
    poke32(MEMB + 0x2010, 0xDEADBEEFu);
    emit(MMOVE(4)); emit(MEMB + 0x2010); emit(NCR + SCRATCH);
    emit2(INT(), 0x1234);
    uint32_t n0 = n_mreq;
    uint16_t s0 = m->n_self;
    int2_seen = false;
    wr32(DSP, MEMB + 0x1000);
    ck("the SCRIPTS stopped", wait_stop(2000), 1);
    ck("DSTAT: SIR", rd8(DSTAT) & 0x7F, 0x04);
    ck("DSPS 1234h", rd32(DSPS), 0x1234);
    ck("/INT2 from IRQ/", int2_seen, 1);
    bool moved = true;
    for (int i = 0; i < 6; i++) if (mem[0x3001 + i] != 0xC1 + i) moved = false;
    ck("6 bytes moved to an odd address", moved, 1);
    ck("and not the bytes around them", mem[0x3000] == 0 && mem[0x3007] == 0, 1);
    ck("the move into SCRATCH", rd32(SCRATCH), 0xDEADBEEFu);
    ck("it never left the board (MSELF)", m->n_self - s0 >= 1 && !m_bad, 1);
    ck("instructions and data went over the bus", n_mreq - n0 >= 10, 1);
    ck("/INT2 released after DSTAT is read", (run(10), m->int2_pull), 0);

    printf("a4091: SCRIPTS at an address that is only word aligned\n");
    // the ReA4091 driver's scripts are where its C compiler put them: on
    // a word boundary. Every fetch is then a longword across a boundary.
    asm_at = MEMB + 0x1402;
    emit2(INT(), 0x5678);
    wr32(DSP, MEMB + 0x1402);
    ck("the SCRIPTS stopped", wait_stop(2000), 1);
    ck("DSTAT: SIR, not IID", rd8(DSTAT) & 0x7F, 0x04);
    ck("DSPS 5678h: both longwords put together", rd32(DSPS), 0x5678);

    printf("a4091: a bus error on a master cycle\n");
    asm_at = MEMB + 0x1200;
    emit(MMOVE(4)); emit(0x00F00000u); emit(MEMB + 0x3100);    // nobody at F00000h
    emit2(INT(), 0x4321);
    m_bad = false;
    wr32(DSP, MEMB + 0x1200);
    ck("the SCRIPTS stopped", wait_stop(2000), 1);
    ck("DSTAT: BF (bus fault)", rd8(DSTAT) & 0x20, 0x20);
    ck("the cycle did go out (and was refused)", m_bad, 1);
    // the board's own ROM is not the chip's window: that cycle leaves
    // the board too (the bus would bring it back; here nobody answers)
    asm_at = MEMB + 0x1200;
    emit(MMOVE(4)); emit(B + 0x200); emit(MEMB + 0x3100);
    emit2(INT(), 0x4322);
    m_bad = false;
    wr32(DSP, MEMB + 0x1200);
    ck("the SCRIPTS stopped", wait_stop(2000), 1);
    ck("a read of the board's ROM goes out on the bus", m_bad, 1);
    rd8(DSTAT);

    printf("a4091: SCSI on the connector: select, IDENTIFY, INQUIRY\n");
    wr8(SCNTL0, 0xCE); wr8(SCID, 1 << 7); wr8(SIEN, 0xBF); wr8(SCNTL1, 0x20);
    const uint32_t MSGOUT = MEMB + 0x9000, CDB = MEMB + 0x9010, STAT = MEMB + 0x9020,
                   MSGIN = MEMB + 0x9030, DATA = MEMB + 0x8000;
    mem[MSGOUT - MEMB] = 0x80;
    uint8_t inq_cdb[6] = { 0x12, 0, 0, 0, 36, 0 };
    memcpy(&mem[CDB - MEMB], inq_cdb, 6);
    memset(&mem[DATA - MEMB], 0xEE, 64);
    mem[STAT - MEMB] = 0xEE; mem[MSGIN - MEMB] = 0xEE;
    asm_at = MEMB + 0x1100;
    emit2(IO(IO_SELECT, 1 << 2, true), MEMB + 0x1300);
    emit2(MOVE(PH_MOUT, 1), MSGOUT);
    emit2(MOVE(PH_CMD, 6), CDB);
    emit2(MOVE(PH_DIN, 36), DATA + 1);
    emit2(MOVE(PH_STAT, 1), STAT);
    emit2(MOVE(PH_MIN, 1), MSGIN);
    emit2(IO(IO_CLEAR, 0, false, 1 << 6), 0);
    emit2(IO(IO_WAIT_DISC), 0);
    emit2(INT(), 0x600D);
    asm_at = MEMB + 0x1300;
    emit2(INT(), 0xBAD);
    wr32(DSP, MEMB + 0x1100);
    ck("the SCRIPTS stopped", wait_stop(20000), 1);
    ck("DSPS 600Dh (not the selection time-out's BADh)", rd32(DSPS), 0x600D);
    ck("the target got INQUIRY", host.cdb[0], 0x12);
    ck("INQUIRY data at an odd address",
       memcmp(&mem[DATA - MEMB + 1 + 8], "AMICHIPS", 8) == 0 &&
       memcmp(&mem[DATA - MEMB + 1 + 32], "4091", 4) == 0, 1);
    ck("the byte before untouched", mem[DATA - MEMB], 0xEE);
    ck("status GOOD", mem[STAT - MEMB], 0x00);
    ck("COMMAND COMPLETE", mem[MSGIN - MEMB], 0x00);
    rd8(DSTAT);

    printf("a4091: shut up\n");
    reset();
    acc(0xFF00004Cu, 1, true, 0);
    ck("4Ch: /CFGOUT", m->cfgout, 1);
    ck("not configured", m->configured, 0);

    // the ReA4091 release's own ROM, if it is on this machine
    const char *rp = getenv("A4091_ROM") ? getenv("A4091_ROM")
                                         : "/workspace/files/a4091-refs/release-42.39/a4091.rom";
    FILE *f = fopen(rp, "rb");
    if (f) {
        printf("a4091: the configuration space of %s\n", rp);
        size_t n = fread(rom, 1, sizeof rom, f);
        fclose(f);
        reset();
        ck("64K read", n, 65536);
        ck("er_Type: Zorro III with a ROM", er(0x00) & 0xD0, 0x90);
        ck("er_Manufacturer 0202h", (er(0x10) << 8) | er(0x14), 0x0202);
        ck("er_Product 54h", er(0x04), 0x54);
        ck("er_InitDiagVec 0200h", (er(0x28) << 8) | er(0x2C), 0x0200);
        // the DiagArea as rom.S's RomFetch reads it: nybbles at +4n, +4n+2
        acc(0xFF000044u, 2, true, 0x4000);
        auto fetch = [](uint32_t a) {
            return (uint8_t)((acc(a, 1, false, 0) & 0xF0) | (acc(a + 2, 1, false, 0) >> 4));
        };
        uint8_t da[8];
        for (int k = 0; k < 8; k++) da[k] = fetch(B + 0x200 + 4 * k);
        ck("its DiagArea's da_Config: DAC_CONFIGTIME", da[0], 0x10);
        ck("da_Size as the release has it, 053Ah", (da[2] << 8) | da[3], 0x053A);
        ck("da_DiagPoint 000Eh", (da[4] << 8) | da[5], 0x000E);
    } else printf("a4091: (no %s: the release ROM's test skipped)\n", rp);

    printf("a4091: %d checks, %d failed\n", checks, fails);
    delete m;
    return fails ? 1 : 0;
}
