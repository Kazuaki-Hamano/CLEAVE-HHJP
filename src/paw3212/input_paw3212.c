/* SPDX-License-Identifier: MIT
 *
 * PixArt PAW3212DB-TJDT driver using bit-banged GPIOs.
 * Register map and timing: PAW3212DB-TJDT-DS-R1.2.
 */
#define DT_DRV_COMPAT cleave_paw3212

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/pm/device.h>
#include <zephyr/sys/util.h>
#include <zephyr/logging/log.h>

#include "trackball_orientation.h"

LOG_MODULE_REGISTER(paw3212, CONFIG_INPUT_LOG_LEVEL);

#define PAW_PRODUCT_ID1 0x00 /* 0x30 */
#define PAW_PRODUCT_ID2 0x01 /* 0x02: PID[3:0]=0x0, VID[3:0] */
#define PAW_MOTION_STATUS 0x02
#define PAW_DELTA_X 0x03
#define PAW_DELTA_Y 0x04
#define PAW_CONFIGURATION 0x06
#define PAW_WRITE_PROTECT 0x09
#define PAW_CPI_X 0x0D
#define PAW_CPI_Y 0x0E
#define PAW_DELTA_XY_HI 0x12
#define PAW_IQC 0x13
#define PAW_MOUSE_OPTION 0x19
#define PAW_SPI_MODE 0x26
#define PAW_LED_MODE 0x5B
#define PAW_LED_CONTINUOUS 0x63

#define PAW_PRODUCT_ID1_VALUE 0x30
#define PAW_PRODUCT_ID2_PID_MASK 0xF0
#define PAW_PRODUCT_ID2_PID_VALUE 0x00
#define PAW_MOTION_BIT BIT(7)
#define PAW_CONFIG_DEFAULT 0x11
#define PAW_CONFIG_RESET BIT(7)
#define PAW_CONFIG_PD BIT(3)
#define PAW_WP_DISABLE 0x5A
#define PAW_WP_ENABLE 0x00
#define PAW_OPT_SWAP BIT(5)
#define PAW_OPT_INV_Y BIT(4)
#define PAW_OPT_INV_X BIT(3)
#define PAW_OPT_12BIT BIT(2)
#define PAW_SPI_MODE_2WIRE 0x34
#define PAW_SPI_MODE_3WIRE_BIT BIT(7)
#define PAW_CPI_STEP 38
#define PAW_CPI_MIN_STEP 16
#define PAW_CPI_MAX_STEP 63

/* Half clock period; the sensor requires >=250 ns high/low (max 2 MHz). */
#define PAW_HALF_PERIOD_US 1
#define PAW_INIT_RETRY_DELAY_MS 500
#define PAW_EMPTY_MOTION_THRESHOLD 3

struct paw3212_config {
    struct gpio_dt_spec sclk;
    struct gpio_dt_spec sdio;
    struct gpio_dt_spec ncs;
    struct gpio_dt_spec motion;
    uint16_t cpi_x, cpi_y;
    uint16_t poll_ms;
    bool swap_xy, invert_x, invert_y;
    bool led_continuous;
};

struct paw3212_data {
    const struct device *dev;
    struct k_work_delayable work;
    struct gpio_callback motion_cb;
    /* Serializes bit-banged transfers between the worker, CPI updates, and PM.
     * Hardware interrupts stay enabled, while each 16-bit transfer locks the
     * scheduler (~35 us) so thread preemption cannot stretch SCLK high past
     * the 1.7 ms 2-wire SPI watchdog timeout mid-byte. */
    struct k_mutex lock;
    struct cleave_trackball_orient_state orient;
    uint16_t cpi_x, cpi_y;
    uint8_t empty_motion_polls;
    bool ready;
    bool suspended;
};

static inline bool has_ncs(const struct paw3212_config *cfg) { return cfg->ncs.port != NULL; }
static inline bool has_motion(const struct paw3212_config *cfg) {
    return cfg->motion.port != NULL;
}

static void paw_select(const struct paw3212_config *cfg, bool on) {
    if (has_ncs(cfg)) {
        gpio_pin_set_dt(&cfg->ncs, on); /* active low in devicetree */
        k_busy_wait(on ? 1 : 2);        /* tNCS-LEAD 1 us / tNCS-HI 2 us */
    }
}

/* SPI mode 3: data changes on SCLK falling, sampled on rising. */
static void paw_write_byte(const struct paw3212_config *cfg, uint8_t byte) {
    for (int i = 7; i >= 0; i--) {
        gpio_pin_set_dt(&cfg->sclk, 0);
        gpio_pin_set_dt(&cfg->sdio, (byte >> i) & 1);
        k_busy_wait(PAW_HALF_PERIOD_US);
        gpio_pin_set_dt(&cfg->sclk, 1);
        k_busy_wait(PAW_HALF_PERIOD_US);
    }
}

static uint8_t paw_read_byte(const struct paw3212_config *cfg) {
    uint8_t byte = 0;
    for (int i = 7; i >= 0; i--) {
        gpio_pin_set_dt(&cfg->sclk, 0);
        k_busy_wait(PAW_HALF_PERIOD_US);
        gpio_pin_set_dt(&cfg->sclk, 1);
        byte = (byte << 1) | (gpio_pin_get_dt(&cfg->sdio) ? 1 : 0);
        k_busy_wait(PAW_HALF_PERIOD_US);
    }
    return byte;
}

static uint8_t paw_read_internal(const struct device *dev, uint8_t addr, bool pulldown) {
    const struct paw3212_config *cfg = dev->config;
    struct paw3212_data *data = dev->data;
    gpio_flags_t in_flags = pulldown ? (GPIO_INPUT | GPIO_PULL_DOWN) : GPIO_INPUT;

    k_mutex_lock(&data->lock, K_FOREVER);
    k_sched_lock();
    paw_select(cfg, true);
    gpio_pin_configure_dt(&cfg->sdio, GPIO_OUTPUT);
    paw_write_byte(cfg, addr & 0x7F);
    /* Release SDIO before the sensor drives it after the next SCLK fall. */
    gpio_pin_configure_dt(&cfg->sdio, in_flags);
    k_busy_wait(PAW_HALF_PERIOD_US);
    uint8_t val = paw_read_byte(cfg);
    paw_select(cfg, false);
    k_sched_unlock();
    k_mutex_unlock(&data->lock);
    return val;
}

static uint8_t paw_read(const struct device *dev, uint8_t addr) {
    return paw_read_internal(dev, addr, false);
}

static void paw_write(const struct device *dev, uint8_t addr, uint8_t val) {
    const struct paw3212_config *cfg = dev->config;
    struct paw3212_data *data = dev->data;

    k_mutex_lock(&data->lock, K_FOREVER);
    k_sched_lock();
    paw_select(cfg, true);
    gpio_pin_configure_dt(&cfg->sdio, GPIO_OUTPUT);
    paw_write_byte(cfg, addr | 0x80);
    paw_write_byte(cfg, val);
    gpio_pin_configure_dt(&cfg->sdio, GPIO_INPUT);
    paw_select(cfg, false);
    k_sched_unlock();
    k_mutex_unlock(&data->lock);
}

/* 2-wire SPI re-sync pulse: SCLK low >=1 us (tRESYNC), then high >=1.7 ms (tWDT).
 * When the sensor is in 2-wire Run/Sleep mode, tWDT resets the SPI state machine
 * immediately. When in Power-Down (after deep sleep) or power-on default 3-wire
 * mode (before 0x26=0x34), tWDT is inactive; this single clock edge with SDIO
 * weakly pulled low safely advances the bit counter by +1 (mod 16) without ever
 * presenting a '1' write bit or contending with an active sensor output. */
static void paw_resync_pulse(const struct device *dev) {
    const struct paw3212_config *cfg = dev->config;
    struct paw3212_data *data = dev->data;

    k_mutex_lock(&data->lock, K_FOREVER);
    k_sched_lock();
    gpio_pin_configure_dt(&cfg->sdio, GPIO_INPUT | GPIO_PULL_DOWN);
    gpio_pin_set_dt(&cfg->sclk, 0);
    k_busy_wait(2);
    gpio_pin_set_dt(&cfg->sclk, 1);
    k_sched_unlock();
    k_mutex_unlock(&data->lock);
    k_msleep(3);
}

static bool paw_probe_id(const struct device *dev, uint8_t *pid2_out) {
    if (paw_read(dev, PAW_PRODUCT_ID1) != PAW_PRODUCT_ID1_VALUE) {
        return false;
    }
    if (paw_read(dev, PAW_PRODUCT_ID1) != PAW_PRODUCT_ID1_VALUE) {
        return false;
    }
    uint8_t pid2 = paw_read(dev, PAW_PRODUCT_ID2);
    if ((pid2 & PAW_PRODUCT_ID2_PID_MASK) != PAW_PRODUCT_ID2_PID_VALUE) {
        return false;
    }
    if (pid2_out) {
        *pid2_out = pid2;
    }
    return true;
}

static bool paw_sync_spi(const struct device *dev, uint8_t *pid2_out) {
    const struct paw3212_config *cfg = dev->config;

    /* Try a clean read before pulsing SCLK: in Power-Down (after deep sleep)
     * or 3-wire default mode (cold boot / right after reset), tWDT is disabled
     * and an unnecessary resync pulse would actively break SPI alignment. */
    if (paw_probe_id(dev, pid2_out)) {
        return true;
    }

    if (has_ncs(cfg)) {
        for (int attempt = 0; attempt < 3; attempt++) {
            k_msleep(5);
            if (paw_probe_id(dev, pid2_out)) {
                return true;
            }
        }
        return false;
    }

    /* Up to 16 steps: triggers tWDT immediately if active, or walks all 16
     * bit-shift phases (1 resync clock + 16 read clocks = +1 mod 16) when
     * recovering from Power-Down or 3-wire mode where tWDT is disabled. */
    for (int step = 0; step < 16; step++) {
        paw_resync_pulse(dev);
        uint8_t pid = paw_read_internal(dev, PAW_PRODUCT_ID1, true);
        if (pid == PAW_PRODUCT_ID1_VALUE && paw_probe_id(dev, pid2_out)) {
            gpio_pin_configure_dt(&cfg->sdio, GPIO_INPUT);
            LOG_INF("PAW3212 SPI synced on recovery step %d", step + 1);
            return true;
        }
    }

    gpio_pin_configure_dt(&cfg->sdio, GPIO_INPUT);
    return false;
}

static uint8_t paw_cpi_step(uint16_t cpi) {
    return CLAMP((cpi + PAW_CPI_STEP / 2) / PAW_CPI_STEP, PAW_CPI_MIN_STEP, PAW_CPI_MAX_STEP);
}

static int16_t sign_extend_12(uint16_t v) { return (int16_t)(v << 4) >> 4; }

static void paw_set_motion_irq(const struct device *dev, bool enable) {
    const struct paw3212_config *cfg = dev->config;
    if (has_motion(cfg)) {
        gpio_pin_interrupt_configure_dt(&cfg->motion,
                                        enable ? GPIO_INT_LEVEL_ACTIVE : GPIO_INT_DISABLE);
    }
}

static void paw_arm_motion(const struct device *dev, k_timeout_t poll_delay) {
    const struct paw3212_config *cfg = dev->config;
    struct paw3212_data *data = dev->data;

    if (!has_motion(cfg)) {
        k_work_schedule(&data->work, poll_delay);
    } else if (gpio_pin_get_dt(&cfg->motion) > 0) {
        k_work_schedule(&data->work, poll_delay);
    } else {
        paw_set_motion_irq(dev, true);
        /* Re-check in case MOTION asserted right before enabling the IRQ. */
        if (gpio_pin_get_dt(&cfg->motion) > 0) {
            paw_set_motion_irq(dev, false);
            k_work_schedule(&data->work, K_NO_WAIT);
        }
    }
}

static int paw_configure(const struct device *dev);

static void paw_work_cb(struct k_work *work) {
    struct k_work_delayable *dwork = k_work_delayable_from_work(work);
    struct paw3212_data *data = CONTAINER_OF(dwork, struct paw3212_data, work);
    const struct device *dev = data->dev;
    const struct paw3212_config *cfg = dev->config;

    if (data->suspended) {
        return;
    }

    if (!data->ready) {
        if (paw_configure(dev) == 0) {
            data->ready = true;
            data->empty_motion_polls = 0;
            paw_arm_motion(dev, K_MSEC(cfg->poll_ms));
        } else {
            k_work_schedule(&data->work, K_MSEC(PAW_INIT_RETRY_DELAY_MS));
        }
        return;
    }

    uint8_t status = paw_read(dev, PAW_MOTION_STATUS);
    if (status & PAW_MOTION_BIT) {
        data->empty_motion_polls = 0;
        uint8_t xl = paw_read(dev, PAW_DELTA_X);
        uint8_t yl = paw_read(dev, PAW_DELTA_Y);
        uint8_t hi = paw_read(dev, PAW_DELTA_XY_HI);
        int32_t dx = sign_extend_12(((hi & 0xF0) << 4) | xl);
        int32_t dy = sign_extend_12(((hi & 0x0F) << 8) | yl);
        cleave_trackball_orient(&data->orient, &dx, &dy);
        if (dx || dy) {
            input_report_rel(dev, INPUT_REL_X, dx, false, K_NO_WAIT);
            input_report_rel(dev, INPUT_REL_Y, dy, true, K_NO_WAIT);
        }
    } else if (has_motion(cfg) && gpio_pin_get_dt(&cfg->motion) > 0) {
        /* MOTION asserted but status bit 7 was clear: detect SPI desync or
         * sensor brownout reset and self-heal instead of stalling forever. */
        if (++data->empty_motion_polls >= PAW_EMPTY_MOTION_THRESHOLD) {
            data->empty_motion_polls = 0;
            if (!paw_probe_id(dev, NULL)) {
                LOG_WRN("PAW3212 SPI desync detected; reconfiguring");
                if (paw_configure(dev) < 0) {
                    data->ready = false;
                    k_work_schedule(&data->work, K_MSEC(PAW_INIT_RETRY_DELAY_MS));
                    return;
                }
            } else {
                /* SPI is healthy; drain residual delta registers to release MOTION. */
                (void)paw_read(dev, PAW_DELTA_X);
                (void)paw_read(dev, PAW_DELTA_Y);
                (void)paw_read(dev, PAW_DELTA_XY_HI);
            }
        }
    } else {
        data->empty_motion_polls = 0;
    }

    paw_arm_motion(dev, K_MSEC(cfg->poll_ms));
}

static void paw_motion_cb(const struct device *port, struct gpio_callback *cb, uint32_t pins) {
    struct paw3212_data *data = CONTAINER_OF(cb, struct paw3212_data, motion_cb);
    /* Level interrupt: mask until the worker has drained the motion data. */
    paw_set_motion_irq(data->dev, false);
    k_work_schedule(&data->work, K_NO_WAIT);
}

static int paw_configure(const struct device *dev) {
    const struct paw3212_config *cfg = dev->config;
    struct paw3212_data *data = dev->data;
    uint8_t pid2 = 0;

    k_mutex_lock(&data->lock, K_FOREVER);

    if (!paw_sync_spi(dev, &pid2)) {
        LOG_ERR("PAW3212 failed initial SPI sync");
        k_mutex_unlock(&data->lock);
        return -ENODEV;
    }

    /* Exit Power-Down first if the sensor stayed powered across System OFF,
     * then perform a full software reset to a clean register state. */
    paw_write(dev, PAW_CONFIGURATION, PAW_CONFIG_DEFAULT);
    k_msleep(3);
    paw_write(dev, PAW_CONFIGURATION, PAW_CONFIG_DEFAULT | PAW_CONFIG_RESET);
    k_msleep(10);

    if (!paw_sync_spi(dev, &pid2)) {
        LOG_ERR("PAW3212 no response after reset");
        k_mutex_unlock(&data->lock);
        return -EIO;
    }
    LOG_INF("PAW3212 found: ID 0x%02x 0x%02x", PAW_PRODUCT_ID1_VALUE, pid2);

    uint8_t option = PAW_OPT_12BIT;
    if (cfg->swap_xy) {
        option |= PAW_OPT_SWAP;
    }
    if (cfg->invert_x) {
        option |= PAW_OPT_INV_X;
    }
    if (cfg->invert_y) {
        option |= PAW_OPT_INV_Y;
    }

    uint8_t step_x = paw_cpi_step(data->cpi_x);
    uint8_t step_y = paw_cpi_step(data->cpi_y);

    paw_write(dev, PAW_WRITE_PROTECT, PAW_WP_DISABLE);
    if (!has_ncs(cfg)) {
        /* NCS tied low: 2-wire mode enables watchdog re-synchronization. */
        paw_write(dev, PAW_SPI_MODE, PAW_SPI_MODE_2WIRE);
    }
    paw_write(dev, PAW_CPI_X, step_x);
    paw_write(dev, PAW_CPI_Y, step_y);
    paw_write(dev, PAW_MOUSE_OPTION, option);
    if (cfg->led_continuous) {
        paw_write(dev, PAW_LED_MODE, PAW_LED_CONTINUOUS);
        LOG_WRN("LED continuous mode enabled (diagnostics)");
    }
    paw_write(dev, PAW_WRITE_PROTECT, PAW_WP_ENABLE);

    uint8_t cpi_x = paw_read(dev, PAW_CPI_X);
    uint8_t cpi_y = paw_read(dev, PAW_CPI_Y);
    uint8_t opt = paw_read(dev, PAW_MOUSE_OPTION);
    uint8_t spi_mode = !has_ncs(cfg) ? paw_read(dev, PAW_SPI_MODE) : 0;
    if (cpi_x != step_x || cpi_y != step_y || opt != option ||
        (!has_ncs(cfg) && (spi_mode & PAW_SPI_MODE_3WIRE_BIT))) {
        LOG_ERR("Register verify failed: cpi 0x%02x/0x%02x opt 0x%02x spi 0x%02x",
                cpi_x, cpi_y, opt, spi_mode);
        k_mutex_unlock(&data->lock);
        return -EIO;
    }
    LOG_INF("CPI X %u Y %u, IQC %u", cpi_x * PAW_CPI_STEP, cpi_y * PAW_CPI_STEP,
            paw_read(dev, PAW_IQC));

    /* Discard motion accumulated before configuration. */
    (void)paw_read(dev, PAW_MOTION_STATUS);
    (void)paw_read(dev, PAW_DELTA_X);
    (void)paw_read(dev, PAW_DELTA_Y);
    (void)paw_read(dev, PAW_DELTA_XY_HI);

    k_mutex_unlock(&data->lock);
    return 0;
}

/* Single sensor instance used by runtime CPI changes. */
static const struct device *paw3212_dev;

int cleave_paw3212_set_cpi(uint16_t cpi_x, uint16_t cpi_y) {
    const struct device *dev = paw3212_dev;
    if (!dev) {
        return -ENODEV;
    }
    struct paw3212_data *data = dev->data;
    uint8_t step_x = paw_cpi_step(cpi_x), step_y = paw_cpi_step(cpi_y);
    k_mutex_lock(&data->lock, K_FOREVER); /* Recursive: paw_write relocks. */
    data->cpi_x = cpi_x;
    data->cpi_y = cpi_y;
    if (!data->ready || data->suspended) {
        k_mutex_unlock(&data->lock);
        return 0;
    }
    paw_write(dev, PAW_WRITE_PROTECT, PAW_WP_DISABLE);
    paw_write(dev, PAW_CPI_X, step_x);
    paw_write(dev, PAW_CPI_Y, step_y);
    paw_write(dev, PAW_WRITE_PROTECT, PAW_WP_ENABLE);
    bool ok = paw_read(dev, PAW_CPI_X) == step_x && paw_read(dev, PAW_CPI_Y) == step_y;
    k_mutex_unlock(&data->lock);
    if (!ok) {
        return -EIO;
    }
    LOG_INF("CPI X %u Y %u", step_x * PAW_CPI_STEP, step_y * PAW_CPI_STEP);
    return 0;
}

static int paw3212_init(const struct device *dev) {
    const struct paw3212_config *cfg = dev->config;
    struct paw3212_data *data = dev->data;
    int ret;

    data->dev = dev;
    data->cpi_x = cfg->cpi_x;
    data->cpi_y = cfg->cpi_y;
    k_mutex_init(&data->lock);
    k_work_init_delayable(&data->work, paw_work_cb);

    if (!gpio_is_ready_dt(&cfg->sclk) || !gpio_is_ready_dt(&cfg->sdio) ||
        (has_ncs(cfg) && !gpio_is_ready_dt(&cfg->ncs)) ||
        (has_motion(cfg) && !gpio_is_ready_dt(&cfg->motion))) {
        LOG_ERR("GPIO not ready");
        return -ENODEV;
    }

    gpio_pin_configure_dt(&cfg->sclk, GPIO_OUTPUT_ACTIVE); /* idle high */
    gpio_pin_configure_dt(&cfg->sdio, GPIO_INPUT);
    if (has_ncs(cfg)) {
        /* Hold NCS low for >=1 ms after power-up (datasheet 8.), then idle high. */
        gpio_pin_configure_dt(&cfg->ncs, GPIO_OUTPUT_ACTIVE);
        k_msleep(2);
        gpio_pin_set_dt(&cfg->ncs, 0);
        k_busy_wait(2);
    }
    /* Allow sensor POR and 2-wire SPI watchdog timeout to settle on boot. */
    k_msleep(10);

    if (has_motion(cfg)) {
        gpio_pin_configure_dt(&cfg->motion, GPIO_INPUT);
        gpio_init_callback(&data->motion_cb, paw_motion_cb, BIT(cfg->motion.pin));
        ret = gpio_add_callback(cfg->motion.port, &data->motion_cb);
        if (ret < 0) {
            LOG_ERR("Failed to add MOTION callback: %d", ret);
            return ret;
        }
    }

    paw3212_dev = dev;

    ret = -ENODEV;
    for (int attempt = 0; attempt < 3; attempt++) {
        ret = paw_configure(dev);
        if (ret == 0) {
            break;
        }
        k_msleep(20);
    }

    if (ret == 0) {
        data->ready = true;
        paw_arm_motion(dev, K_MSEC(cfg->poll_ms));
    } else {
        /* Keep the device registered and retry in the background instead of
         * permanently disabling the trackball on a transient boot error. */
        LOG_WRN("PAW3212 boot init failed (%d); retrying in background", ret);
        k_work_schedule(&data->work, K_MSEC(PAW_INIT_RETRY_DELAY_MS));
    }
    return 0;
}

#if IS_ENABLED(CONFIG_PM_DEVICE)
static int paw3212_pm_action(const struct device *dev, enum pm_device_action action) {
    struct paw3212_data *data = dev->data;
    struct k_work_sync sync;

    switch (action) {
    case PM_DEVICE_ACTION_SUSPEND:
        data->suspended = true;
        paw_set_motion_irq(dev, false);
        k_work_cancel_delayable_sync(&data->work, &sync);
        if (data->ready) {
            paw_write(dev, PAW_CONFIGURATION, PAW_CONFIG_DEFAULT | PAW_CONFIG_PD);
        }
        return 0;
    case PM_DEVICE_ACTION_RESUME:
        data->suspended = false;
        if (!data->ready) {
            k_work_schedule(&data->work, K_MSEC(50));
            return 0;
        }
        paw_write(dev, PAW_CONFIGURATION, PAW_CONFIG_DEFAULT);
        k_msleep(3); /* datasheet 13.: wait >=3 ms before reading motion */
        if (!paw_probe_id(dev, NULL) && paw_configure(dev) < 0) {
            data->ready = false;
            k_work_schedule(&data->work, K_MSEC(PAW_INIT_RETRY_DELAY_MS));
            return 0;
        }
        data->empty_motion_polls = 0;
        paw_arm_motion(dev, K_NO_WAIT);
        return 0;
    default:
        return -ENOTSUP;
    }
}
#endif

#define PAW3212_INST(n)                                                                            \
    BUILD_ASSERT(DT_INST_PROP(n, poll_interval_ms) > 0, "poll-interval-ms must be positive");     \
    static struct paw3212_data paw3212_data_##n;                                                   \
    static const struct paw3212_config paw3212_config_##n = {                                      \
        .sclk = GPIO_DT_SPEC_INST_GET(n, sclk_gpios),                                              \
        .sdio = GPIO_DT_SPEC_INST_GET(n, sdio_gpios),                                              \
        .ncs = GPIO_DT_SPEC_INST_GET_OR(n, ncs_gpios, {0}),                                        \
        .motion = GPIO_DT_SPEC_INST_GET_OR(n, motion_gpios, {0}),                                  \
        .cpi_x = DT_INST_PROP(n, cpi_x),                                                           \
        .cpi_y = DT_INST_PROP(n, cpi_y),                                                           \
        .poll_ms = DT_INST_PROP(n, poll_interval_ms),                                              \
        .swap_xy = DT_INST_PROP(n, swap_xy),                                                       \
        .invert_x = DT_INST_PROP(n, invert_x),                                                     \
        .invert_y = DT_INST_PROP(n, invert_y),                                                     \
        .led_continuous = DT_INST_PROP(n, led_continuous),                                         \
    };                                                                                             \
    PM_DEVICE_DT_INST_DEFINE(n, paw3212_pm_action);                                                \
    DEVICE_DT_INST_DEFINE(n, paw3212_init, PM_DEVICE_DT_INST_GET(n), &paw3212_data_##n,            \
                          &paw3212_config_##n, POST_KERNEL,                                        \
                          CONFIG_CLEAVE_INPUT_PAW3212_INIT_PRIORITY, NULL);

DT_INST_FOREACH_STATUS_OKAY(PAW3212_INST)
