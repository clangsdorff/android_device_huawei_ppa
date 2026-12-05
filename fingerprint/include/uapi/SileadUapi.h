/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <linux/ioctl.h>
#include <linux/types.h>
#include <stdint.h>

#define SIFP_DEV_PATH "/dev/fingerprint"
#define SIFP_IOC_MAGIC 's'

#define DEVNAME_LEN 16
#define PROC_VND_ID_LEN 32

struct fp_dev_key_t {
    int32_t key;
    uint32_t value;
};

struct fp_dev_conf_t {
    uint8_t mode;
    uint8_t bits;
    uint16_t delay;
    uint32_t speed;
    char dev[DEVNAME_LEN];
    uint8_t nl_id;
    uint8_t dev_id;
    uint16_t reserve;
    uint32_t reg;
    char ta[DEVNAME_LEN];
};

static_assert(sizeof(struct fp_dev_conf_t) == 48, "fp_dev_conf_t size mismatch");

#define SIFP_IOC_RESET _IOW(SIFP_IOC_MAGIC, 10, uint8_t)
#define SIFP_IOC_ENABLE_IRQ _IO(SIFP_IOC_MAGIC, 11)
#define SIFP_IOC_DISABLE_IRQ _IO(SIFP_IOC_MAGIC, 12)
#define SIFP_IOC_WAIT_IRQ _IOR(SIFP_IOC_MAGIC, 13, uint8_t)
#define SIFP_IOC_CLR_IRQ _IO(SIFP_IOC_MAGIC, 14)
#define SIFP_IOC_KEY_EVENT _IOW(SIFP_IOC_MAGIC, 15, struct fp_dev_key_t)
#define SIFP_IOC_INIT _IOR(SIFP_IOC_MAGIC, 16, struct fp_dev_conf_t)
#define SIFP_IOC_DEINIT _IO(SIFP_IOC_MAGIC, 17)
#define SIFP_IOC_IRQ_STATUS _IOR(SIFP_IOC_MAGIC, 18, uint8_t)
#define SIFP_IOC_SCR_STATUS _IOR(SIFP_IOC_MAGIC, 20, uint8_t)
#define SIFP_IOC_GET_VER _IOR(SIFP_IOC_MAGIC, 21, char[10])
#define SIFP_IOC_SET_KMAP _IOW(SIFP_IOC_MAGIC, 22, uint16_t[7])
#define SIFP_IOC_ACQ_SPI _IO(SIFP_IOC_MAGIC, 23)
#define SIFP_IOC_RLS_SPI _IO(SIFP_IOC_MAGIC, 24)
#define SIFP_IOC_PKG_SIZE _IOR(SIFP_IOC_MAGIC, 25, uint8_t)
#define SIFP_IOC_DBG_LEVEL _IOWR(SIFP_IOC_MAGIC, 26, uint8_t)
#define SIFP_IOC_WAKELOCK _IOW(SIFP_IOC_MAGIC, 27, uint8_t)
#define SIFP_IOC_PWDN _IOW(SIFP_IOC_MAGIC, 28, uint8_t)
#define SIFP_IOC_PROC_NODE _IOW(SIFP_IOC_MAGIC, 29, char[PROC_VND_ID_LEN])

// Fast-path ioctls matching ppa-lx2-kernel commit b95a43e5d
#define SIL_EXEC_MAX_REGS 32
#define SIL_EXEC_F_INVAL_PAGE (1U << 0)

struct sil_reg_pair {
    __u32 addr;
    __u32 val;
};

struct sil_exec_regs {
    __u32 count;
    __u32 flags;
    struct sil_reg_pair regs[SIL_EXEC_MAX_REGS];
};

static_assert(sizeof(struct sil_reg_pair) == 8, "sil_reg_pair size mismatch");
static_assert(sizeof(struct sil_exec_regs) == 264, "sil_exec_regs size mismatch");

#define SIL_CAP_MODE_PARTIAL 0
#define SIL_CAP_MODE_FULL 1

#define SIL_CAP_F_SET_GAIN (1U << 0)
#define SIL_CAP_F_FORCE_MODE (1U << 1)

#define SIL_CAP_STATUS_OK 0
#define SIL_CAP_STATUS_TIMEOUT 1
#define SIL_CAP_STATUS_SPI_ERR 2

struct sil_capture_frame {
    __u32 mode;
    __u32 gain_v0c;
    __u32 gain_v20;
    __u32 poll_us;
    __u32 timeout_ms;
    __u32 flags;
    __u64 buf_ptr;
    __u32 buf_len;
    __u32 out_status;
};

static_assert(sizeof(struct sil_capture_frame) == 40, "sil_capture_frame size mismatch");

#define SIL_WAIT_EVENT_TIMEOUT 0
#define SIL_WAIT_EVENT_IRQ 1
#define SIL_WAIT_EVENT_CANCEL 2

#define SIL_WAIT_F_CLEAR_IRQ (1U << 0)
#define SIL_WAIT_F_CLEAR_CANCEL (1U << 1)

struct sil_wait_irq_arg {
    __u32 timeout_ms;
    __u32 flags;
    __u32 out_event;
    __u32 reserved;
};

static_assert(sizeof(struct sil_wait_irq_arg) == 16, "sil_wait_irq_arg size mismatch");

#define SIL_IOC_EXEC_REGS _IOW(SIFP_IOC_MAGIC, 40, struct sil_exec_regs)
#define SIL_IOC_CAPTURE_FRAME _IOWR(SIFP_IOC_MAGIC, 41, struct sil_capture_frame)
#define SIL_IOC_WAIT_IRQ _IOWR(SIFP_IOC_MAGIC, 42, struct sil_wait_irq_arg)
#define SIL_IOC_CANCEL_WAIT _IO(SIFP_IOC_MAGIC, 43)
