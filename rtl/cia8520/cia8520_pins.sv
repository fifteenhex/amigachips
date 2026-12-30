// cia8520_pins.sv - the 8520 as a drop-in part: real pin names, real
// bidirectional pads, real drive types.
//
// This module is deliberately thin. It contains no logic beyond pad
// direction, because pads are the one thing that cannot be simulated
// honestly -- Verilator has no analogue of a pullup fighting an
// open-collector driver. All the behaviour is in cia8520_bus.sv and
// cia8520.sv, which are tested; this is the shell that maps it onto a
// socket.
//
// PIN NUMBERS (DIP-40, as used in the A500/A1000/A2000). Source:
// Ronald van Dijk's pinout tables via amiga-stuff.com/hardware/8520.html.
// CIA-A and CIA-B are the same part; the two signal columns are what the
// board connects, not a difference in the chip.
//
//   Pin  Name   CIA-A (U7, $BFE001)      CIA-B (U8, $BFD000)
//   ---  -----  -----------------------  -----------------------
//    1   VSS    ground                   ground
//    2   PA0    OVL (ROM overlay)        BUSY   (printer)
//    3   PA1    _LED (power LED)         POUT   (printer paper out)
//    4   PA2    _CHNG (disk changed)     SEL    (printer select)
//    5   PA3    _WPROT (write protect)   _DSR
//    6   PA4    _TRK0 (track zero)       _CTS
//    7   PA5    _RDY (drive ready)       _CD
//    8   PA6    _FIRE0 (mouse button)    _RTS
//    9   PA7    _FIRE1 (joystick fire)   _DTR
//   10   PB0    parallel data 0          _STEP  (head step)
//   11   PB1    parallel data 1          DIR    (step direction)
//   12   PB2    parallel data 2          _SIDE  (disk side)
//   13   PB3    parallel data 3          _SEL0  (drive select 0)
//   14   PB4    parallel data 4          _SEL1
//   15   PB5    parallel data 5          _SEL2
//   16   PB6    parallel data 6          _SEL3
//   17   PB7    parallel data 7          _MTR   (drive motor)
//   18   _PC    _STROBE (parallel port)  unused
//   19   TOD    _VSYNC                   _HSYNC
//   20   VCC    +5V                      +5V
//   21   _IRQ   _INT2                    _INT6
//   22   R/W    R_W                      R_W
//   23   _CS    _VMA & A12               _VMA & A13
//   24   _FLAG  _ACK (parallel port)     _INDEX (floppy index)
//   25   O2     E (the 68000's E clock)  E
//   26   D7     D7                       D15
//   27   D6     D6                       D14
//   28   D5     D5                       D13
//   29   D4     D4                       D12
//   30   D3     D3                       D11
//   31   D2     D2                       D10
//   32   D1     D1                       D9
//   33   D0     D0                       D8
//   34   _RES   _RESET                   _RESET
//   35   RS3    A11                      A11
//   36   RS2    A10                      A10
//   37   RS1    A9                       A9
//   38   RS0    A8                       A8
//   39   SP     KDAT (keyboard data)     BUSY
//   40   CNT    KCLK (keyboard clock)    POUT
//
// Note that CIA-B's data pins go to the HIGH half of the 68000's bus.
// That is why CIA-A lives at odd addresses and CIA-B at even ones.
//
// The A600/A1200/A4000 use a PLCC-44 version of the same die with four
// no-connects added; its pin mapping is in doc/cia8520.md.
//
// PAD DRIVE TYPES. These are not a detail. Driving a line push/pull
// that the original drove open-collector means fighting whatever else
// is on it, and on a 40-year-old board that is how things die. From the
// die dissection at 6502.org (forum thread "8520 dissection"):
//
//   PA0..PA7    push/pull, with pullups
//   PB0..PB5    push/pull            (not individually stated; see below)
//   PB6, PB7    OPEN COLLECTOR
//   _PC         OPEN COLLECTOR
//   _IRQ        open drain (it is wired-OR with the other CIA's)
//   SP          open collector when CRA6 is set, with a pullup
//   _FLAG, TOD  inputs, with pullups to VCC
//
// UNVERIFIED: the dissection lists PB6/PB7 as open collector and says
// nothing about PB0..PB5, so they are treated as push/pull here. CNT's
// pad type is not stated either; it defaults to open collector below,
// because that is the direction that cannot damage anything -- an
// open-collector output into a push/pull line is merely weak, while the
// reverse is a short.
//
// READ doc/cia8520.md BEFORE PUTTING THIS IN A REAL MACHINE. An FPGA is
// 3.3 V and this socket is 5 V TTL; wiring one to the other directly
// will eventually destroy either the FPGA or the Amiga.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module cia8520_pins #(
    parameter int RESET_FILTER = 16,

    // Pads whose die type this project has not confirmed. Both default
    // to the choice that cannot drive against an external source.
    parameter bit CNT_OPEN_COLLECTOR = 1'b1,
    parameter bit PB_LOW_OPEN_COLLECTOR = 1'b0,
    parameter bit TOD_LATCH = 1'b1     // see cia8520_tod.sv
) (
    input  var  logic       clk,      // the FPGA's clock

    input  var  logic       e_clk,    // pin 25  O2
    input  var  logic       cs_n,     // pin 23  _CS
    input  var  logic       rw,       // pin 22  R/W
    input  var  logic [3:0] rs,       // pins 38,37,36,35 = RS0..RS3
    input  var  logic       res_n,    // pin 34  _RES
    input  var  logic       tod,      // pin 19  TOD
    input  var  logic       flag_n,   // pin 24  _FLAG

    inout  wire logic [7:0] d,        // pins 33..26  D0..D7
    inout  wire logic [7:0] pa,       // pins 2..9    PA0..PA7
    inout  wire logic [7:0] pb,       // pins 10..17  PB0..PB7
    inout  wire logic       sp,       // pin 39  SP
    inout  wire logic       cnt,      // pin 40  CNT

    output wire logic       irq_n,    // pin 21  _IRQ   (open drain)
    output wire logic       pc_n      // pin 18  _PC    (open collector)
);

    logic [7:0] d_out, pa_out, pa_oe, pb_out, pb_oe;
    logic       d_oe, sp_pull, cnt_out, cnt_oe, pc_pull, irq_pull;

    cia8520_bus #(
        .RESET_FILTER (RESET_FILTER),
        .TOD_LATCH    (TOD_LATCH)
    ) u_bus (
        .clk      (clk),
        .e_clk    (e_clk),
        .cs_n     (cs_n),
        .rw       (rw),
        .rs       (rs),
        .res_n    (res_n),
        .d_in     (d),
        .d_out    (d_out),
        .d_oe     (d_oe),

        .pa_in    (pa),
        .pa_out   (pa_out),
        .pa_oe    (pa_oe),
        .pb_in    (pb),
        .pb_out   (pb_out),
        .pb_oe    (pb_oe),

        .tod_pin  (tod),
        .flag_n   (flag_n),
        .sp_in    (sp),
        .sp_pull  (sp_pull),
        .cnt_in   (cnt),
        .cnt_out  (cnt_out),
        .cnt_oe   (cnt_oe),
        .pc_pull  (pc_pull),
        .irq_pull (irq_pull)
    );

    // ---- the data bus: push/pull, driven only during a read ----------
    assign d = d_oe ? d_out : 8'bz;

    // ---- port A: push/pull -------------------------------------------
    for (genvar i = 0; i < 8; i++) begin : g_pa
        assign pa[i] = pa_oe[i] ? pa_out[i] : 1'bz;
    end

    // ---- port B: PB6 and PB7 are open collector ----------------------
    //
    // An open-collector pad pulls down for a 0 and releases for a 1; it
    // never sources current. So a driven 1 is electrically the same as
    // an input, which is why the Amiga pulls these lines up.
    for (genvar i = 0; i < 8; i++) begin : g_pb
        localparam bit OC = (i >= 6) ? 1'b1 : PB_LOW_OPEN_COLLECTOR;
        if (OC) begin : g_oc
            assign pb[i] = (pb_oe[i] && !pb_out[i]) ? 1'b0 : 1'bz;
        end else begin : g_pp
            assign pb[i] = pb_oe[i] ? pb_out[i] : 1'bz;
        end
    end

    // ---- SP: open collector, and only when CRA6 says so --------------
    assign sp = sp_pull ? 1'b0 : 1'bz;

    // ---- CNT ---------------------------------------------------------
    if (CNT_OPEN_COLLECTOR) begin : g_cnt_oc
        assign cnt = (cnt_oe && !cnt_out) ? 1'b0 : 1'bz;
    end else begin : g_cnt_pp
        assign cnt = cnt_oe ? cnt_out : 1'bz;
    end

    // ---- /IRQ and /PC: open drain / open collector -------------------
    //
    // /IRQ must be open drain: both CIAs' /IRQ pins and several other
    // sources share the interrupt lines into Paula, so a chip that ever
    // drove this high would hold off every other interrupt in the
    // machine.
    assign irq_n = irq_pull ? 1'b0 : 1'bz;
    assign pc_n  = pc_pull  ? 1'b0 : 1'bz;

endmodule

`default_nettype wire
