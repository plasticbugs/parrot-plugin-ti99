// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// tictg.h -- ti99sim's .ctg files (tictg.c has the format): a cartridge,
// or the disk controller's ROM.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "tiload.h"

// A cartridge .ctg already in memory (file[0..n)): its ROM banks into the
// cart (tiload_cart_buffer()), its GROMs into ti_grom. m->work: 72K of
// scratch (the PSRAM). false with err if it isn't one or doesn't unpack.
bool tictg_cart(const uint8_t *file, uint32_t n, const tiload_mem_t *m, ti_cart_t *c, char err[40]);
// A DSR's .ctg (CRU >1100, its 8K at >4000): into dsr[8K]
bool tictg_dsr(const uint8_t *file, uint32_t n, const tiload_mem_t *m, uint8_t *dsr);
