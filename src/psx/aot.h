#ifndef NR_AOT_H
#define NR_AOT_H
#include "psx.h"
void aot_dispatch(psx *, u64);
bool aot_begin(psx *, u32);
bool aot_next(psx *, u64, u32);
void aot_missing(psx *);
void aot_finish(psx_cpu *);
void aot_write(psx_cpu *, u32, u32);
void aot_load(psx_cpu *, u32, u32);
bool aot_gte(psx *);
void aot_wait(psx *);
void aot_rfe(psx *);
void aot_checked(psx *, u32, u32, u32, bool);
void aot_mul(psx *, u32, u32);
void aot_mulu(psx *, u32, u32);
void aot_div(psx *, u32, u32);
void aot_divu(psx *, u32, u32);
void aot_cop_read(psx *, u32, u32);
void aot_cop_write(psx *, u32, u32);
void aot_lb(psx *, u32, u32);
void aot_lbu(psx *, u32, u32);
void aot_lh(psx *, u32, u32);
void aot_lhu(psx *, u32, u32);
void aot_lw(psx *, u32, u32);
void aot_lwl(psx *, u32, u32);
void aot_lwr(psx *, u32, u32);
void aot_lwc2(psx *, u32, u32);
void aot_swc2(psx *, u32, u32);
void aot_sb(psx *, u32, u32);
void aot_sh(psx *, u32, u32);
void aot_sw(psx *, u32, u32);
void aot_swl(psx *, u32, u32);
void aot_swr(psx *, u32, u32);
#endif
