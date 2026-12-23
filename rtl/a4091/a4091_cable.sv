// a4091_cable.sv - the A4091 with a SCSI cable and one target on it
// (retrochips rtl/scsi/scsi_target.sv): every line the wired-OR of what
// the two pull, as retrochips' ncr53c710_scsi_bus.sv wires its pair.
//
// No logic of its own. It is the top the card's testbench builds, and it
// shows a machine how to give the card a disk: smol68k's Amiga builds
// wire the same target to the host.
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module a4091_cable #(
    parameter int unsigned CLK_HZ    = 83_333_333,
    parameter int unsigned STO_TICKS = 6_250_000
) (
    input  var logic         clk,
    input  var logic         rst,

    input  var logic         cfgin,
    output var logic         cfgout,
    input  var logic         z_req,
    input  var logic         z_we,
    input  var logic [31:0]  z_addr,
    input  var logic [3:0]   z_be,
    input  var logic [31:0]  z_wdata,
    output var logic         z_ack,
    output var logic         z_slave,
    output var logic [31:0]  z_rdata,
    output var logic         configured,
    output var logic [7:0]   base,
    output var logic         int2_pull,
    output var logic         m_req,
    output var logic         m_we,
    output var logic [31:0]  m_addr,
    output var logic [3:0]   m_be,
    output var logic [31:0]  m_wdata,
    input  var logic         m_ack,
    input  var logic         m_err,
    input  var logic [31:0]  m_rdata,
    output var logic [15:0]  rom_addr,
    input  var logic [7:0]   rom_rdata,
    input  var logic [7:0]   switches,
    output var logic [31:0]  n_dma,
    output var logic [15:0]  n_self,

    // the target's host side (scsi_target.sv)
    input  var logic         tgt_tick,
    input  var logic [7:0]   id_mask,
    output var logic         cmd_valid,
    output var logic [2:0]   cmd_id,
    output var logic [2:0]   cmd_lun,
    output var logic [127:0] cmd_cdb,
    output var logic [4:0]   cmd_len,
    input  var logic         cmd_ack,
    output var logic         rsp_ready,
    input  var logic         rsp_valid,
    input  var logic [1:0]   rsp_dir,
    input  var logic [31:0]  rsp_len,
    input  var logic [7:0]   rsp_status,
    input  var logic         di_valid,
    input  var logic [7:0]   di_byte,
    output var logic         di_ready,
    output var logic         do_valid,
    output var logic [7:0]   do_byte,
    input  var logic         do_ready,
    output var logic         busy,
    output var logic         bus_reset,
    output var logic [17:0]  line_n
);
    logic [17:0] c_pull, t_pull;
    assign line_n = ~(c_pull | t_pull);

    a4091 #(.CLK_HZ(CLK_HZ), .STO_TICKS(STO_TICKS)) u_card (
        .clk, .rst, .cfgin, .cfgout, .z_req, .z_we, .z_addr, .z_be, .z_wdata,
        .z_ack, .z_slave, .z_rdata, .configured, .base, .int2_pull,
        .m_req, .m_we, .m_addr, .m_be, .m_wdata, .m_ack, .m_err, .m_rdata,
        .rom_addr, .rom_rdata, .switches,
        .scsi_line_n(line_n), .scsi_pull(c_pull),
        .n_dma, .n_self
    );

    scsi_target u_tgt (
        .clk, .rst, .tick(tgt_tick), .id_mask,
        .db_n(line_n[17:10]), .dbp_n(line_n[9]), .bsy_n(line_n[8]), .sel_n(line_n[7]),
        .atn_n(line_n[6]), .req_n(line_n[5]), .ack_n(line_n[4]), .cd_n(line_n[3]),
        .io_n(line_n[2]), .msg_n(line_n[1]), .rst_n(line_n[0]),
        .db_pull(t_pull[17:10]), .dbp_pull(t_pull[9]), .bsy_pull(t_pull[8]),
        .sel_pull(t_pull[7]), .atn_pull(t_pull[6]), .req_pull(t_pull[5]),
        .ack_pull(t_pull[4]), .cd_pull(t_pull[3]), .io_pull(t_pull[2]),
        .msg_pull(t_pull[1]), .rst_pull(t_pull[0]),
        .cmd_valid, .cmd_id, .cmd_lun, .cmd_cdb, .cmd_len, .cmd_ack,
        .rsp_ready, .rsp_valid, .rsp_dir, .rsp_len, .rsp_status,
        .di_valid, .di_byte, .di_ready, .do_valid, .do_byte, .do_ready,
        .busy, .bus_reset
    );
endmodule

`default_nettype wire
