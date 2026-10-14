/*
 * Copyright 2026 NXP
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/* FreeRTOS kernel includes. */
#include "FreeRTOS.h"
#include "task.h"

#include <string.h>
#include "fsl_debug_console.h"
#include "board.h"
#include "app.h"

#include "vglite_support.h"
#include "vglite_window.h"
#include "display_support.h"
#include "vg_lite.h"

/*******************************************************************************
 * Definitions
 ******************************************************************************/
#define CARD_BUFFER_WIDTH   120U
#define CARD_BUFFER_HEIGHT  168U
#define ASSET_7_WIDTH       16U
#define ASSET_7_HEIGHT      24U
#define ASSET_DIAMOND_WIDTH 24U
#define ASSET_DIAMOND_HEIGHT 24U
#define ASSET_FOREGROUND_PIXEL 0x0FU

/*******************************************************************************
 * Prototypes
 ******************************************************************************/
static void vglite_task(void *pvParameters);

/*******************************************************************************
 * Variables
 ******************************************************************************/
static vg_lite_display_t display;
static vg_lite_window_t  window;

static vg_lite_buffer_t card_buffer;
static vg_lite_buffer_t asset_7_buffer;
static vg_lite_buffer_t asset_diamond_buffer;

static vg_lite_uint8_t *asset_7_pixels;
static vg_lite_uint8_t *asset_diamond_pixels;

/*******************************************************************************
 * Code
 ******************************************************************************/
static void asset_clear(vg_lite_uint8_t *buf, uint32_t size)
{
    if (buf != NULL)
    {
        (void)memset(buf, 0, size);
    }
}

static void asset_set_pixel(vg_lite_uint8_t *buf, uint32_t width, uint32_t x, uint32_t y, vg_lite_uint8_t value)
{
    uint32_t pixel_index = y * width + x;

    /* ARGB2222 is 8 bits per pixel: [AA RR GG BB]. */
    buf[pixel_index] = value;
}

static void generate_digit_7_asset(void)
{
    uint32_t x, y;

    asset_clear(asset_7_pixels, asset_7_buffer.stride * asset_7_buffer.height);

    for (x = 2U; x <= 13U; x++)
    {
        asset_set_pixel(asset_7_pixels, ASSET_7_WIDTH, x, 2U, ASSET_FOREGROUND_PIXEL);
        asset_set_pixel(asset_7_pixels, ASSET_7_WIDTH, x, 3U, ASSET_FOREGROUND_PIXEL);
    }

    for (y = 4U; y < 22U; y++)
    {
        uint32_t sx = 13U - ((y - 4U) / 2U);
        if (sx < ASSET_7_WIDTH)
        {
            asset_set_pixel(asset_7_pixels, ASSET_7_WIDTH, sx, y, ASSET_FOREGROUND_PIXEL);
            if ((sx > 0U) && (y < 21U))
            {
                asset_set_pixel(asset_7_pixels, ASSET_7_WIDTH, sx - 1U, y + 1U, ASSET_FOREGROUND_PIXEL);
            }
        }
    }
}

static void generate_diamond_asset(void)
{
    uint32_t x, y;
    const int32_t cx = (int32_t)ASSET_DIAMOND_WIDTH / 2;
    const int32_t cy = (int32_t)ASSET_DIAMOND_HEIGHT / 2;
    const int32_t r  = 9;

    asset_clear(asset_diamond_pixels, asset_diamond_buffer.stride * asset_diamond_buffer.height);

    for (y = 0U; y < ASSET_DIAMOND_HEIGHT; y++)
    {
        for (x = 0U; x < ASSET_DIAMOND_WIDTH; x++)
        {
            int32_t dx = (int32_t)x - cx;
            int32_t dy = (int32_t)y - cy;
            if (((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy)) <= r)
            {
                asset_set_pixel(asset_diamond_pixels, ASSET_DIAMOND_WIDTH, x, y, ASSET_FOREGROUND_PIXEL);
            }
        }
    }
}

static vg_lite_error_t allocate_asset_buffer(vg_lite_buffer_t *buffer,
                                             vg_lite_uint32_t width,
                                             vg_lite_uint32_t height,
                                             vg_lite_uint8_t **pixels)
{
    vg_lite_error_t error;

    (void)memset(buffer, 0, sizeof(*buffer));
    buffer->width      = width;
    buffer->height     = height;
    buffer->stride     = width;
    buffer->format     = VG_LITE_ARGB2222;
    buffer->tiled      = VG_LITE_LINEAR;
    buffer->image_mode = VG_LITE_MULTIPLY_IMAGE_MODE;

    error = vg_lite_allocate(buffer);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    *pixels = (vg_lite_uint8_t *)buffer->memory;
    asset_clear(*pixels, buffer->stride * buffer->height);

    return VG_LITE_SUCCESS;
}

static vg_lite_error_t blit_asset(vg_lite_buffer_t *target,
                                  vg_lite_buffer_t *source,
                                  vg_lite_float_t tx,
                                  vg_lite_float_t ty,
                                  vg_lite_float_t sx,
                                  vg_lite_float_t sy,
                                  vg_lite_float_t degrees,
                                  vg_lite_color_t color)
{
    vg_lite_matrix_t matrix;
    vg_lite_error_t error;

    error = vg_lite_identity(&matrix);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = vg_lite_translate(tx, ty, &matrix);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = vg_lite_rotate(degrees, &matrix);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = vg_lite_scale(sx, sy, &matrix);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = vg_lite_translate(-(vg_lite_float_t)source->width / 2.0f, -(vg_lite_float_t)source->height / 2.0f, &matrix);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    return vg_lite_blit(target, source, &matrix, VG_LITE_BLEND_SRC_OVER, /* color */0, VG_LITE_FILTER_BI_LINEAR);
}

static vg_lite_error_t compose_card(void)
{
    vg_lite_error_t error;
    const vg_lite_color_t red = 0xFF0000FFU;

    error = vg_lite_clear(&card_buffer, NULL, 0xFFFFFFFFU);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_7_buffer, 14.0f, 16.0f, 1.0f, 1.0f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 10.0f, 36.0f, 0.75f, 0.75f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 34.0f, 40.0f, 1.55f, 1.85f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 86.0f, 40.0f, 1.45f, 1.75f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 60.0f, 59.0f, 1.40f, 1.70f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 34.0f, 78.0f, 1.45f, 1.75f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 86.0f, 78.0f, 1.45f, 1.75f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 34.0f, 118.0f, 1.45f, 1.75f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 86.0f, 118.0f, 1.45f, 1.75f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_diamond_buffer, 109.0f, 132.0f, 0.75f, 0.75f, 0.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = blit_asset(&card_buffer, &asset_7_buffer, 106.0f, 152.0f, 1.0f, 1.0f, 180.0f, red);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    return vg_lite_finish();
}

/*
 * Blit the pre-composed card off-screen buffer onto the on-screen render target
 * using a perspective transform. The destination quad is positioned near the
 * top-left of the panel; the panel dimensions come from the display support
 * layer (DEMO_BUFFER_WIDTH x DEMO_BUFFER_HEIGHT).
 */
static vg_lite_error_t draw_card_to_target(vg_lite_buffer_t *rt)
{
    vg_lite_error_t error;
    vg_lite_matrix_t matrix;
    vg_lite_float_point4_t src;
    vg_lite_float_point4_t dst;

    error = vg_lite_clear(rt, NULL, 0xFF000000U);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    src[0].x = 0.0f;
    src[0].y = 0.0f;
    src[1].x = (vg_lite_float_t)CARD_BUFFER_WIDTH;
    src[1].y = 0.0f;
    src[2].x = (vg_lite_float_t)CARD_BUFFER_WIDTH;
    src[2].y = (vg_lite_float_t)CARD_BUFFER_HEIGHT;
    src[3].x = 0.0f;
    src[3].y = (vg_lite_float_t)CARD_BUFFER_HEIGHT;

    dst[0].x = 34.0f;
    dst[0].y = 20.0f;
    dst[1].x = 189.0f;
    dst[1].y = 12.0f;
    dst[2].x = 216.0f;
    dst[2].y = 241.0f;
    dst[3].x = 45.0f;
    dst[3].y = 255.0f;

    error = vg_lite_get_transform_matrix(src, dst, &matrix);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    error = vg_lite_blit(rt, &card_buffer, &matrix, VG_LITE_BLEND_SRC_OVER, 0U, VG_LITE_FILTER_BI_LINEAR);
    if (error != VG_LITE_SUCCESS)
    {
        return error;
    }

    return VG_LITE_SUCCESS;
}

static void cleanup(void)
{
    vg_lite_free(&asset_diamond_buffer);
    vg_lite_free(&asset_7_buffer);
    vg_lite_free(&card_buffer);
    vg_lite_close();
}

static vg_lite_error_t init_vg_lite(void)
{
    vg_lite_error_t error;

    error = VGLITE_CreateDisplay(&display);
    if (error != VG_LITE_SUCCESS)
    {
        PRINTF("VGLITE_CreateDisplay() failed: %d\r\n", error);
        return error;
    }

    error = VGLITE_CreateWindow(&display, &window, NULL);
    if (error != VG_LITE_SUCCESS)
    {
        PRINTF("VGLITE_CreateWindow() failed: %d\r\n", error);
        return error;
    }

    error = vg_lite_set_command_buffer_size(VG_LITE_COMMAND_BUFFER_SIZE);
    if (error != VG_LITE_SUCCESS)
    {
        PRINTF("vg_lite_set_command_buffer_size() failed: %d\r\n", error);
        cleanup();
        return error;
    }

    error = vg_lite_init(DEFAULT_VG_LITE_TW_WIDTH, DEFAULT_VG_LITE_TW_HEIGHT);
    if (error != VG_LITE_SUCCESS)
    {
        PRINTF("vg_lite_init() failed: %d\r\n", error);
        cleanup();
        return error;
    }

    (void)memset(&card_buffer, 0, sizeof(card_buffer));
    card_buffer.width      = CARD_BUFFER_WIDTH;
    card_buffer.height     = CARD_BUFFER_HEIGHT;
    card_buffer.stride     = CARD_BUFFER_WIDTH * 2U;
    card_buffer.format     = VG_LITE_BGR565;
    card_buffer.tiled      = VG_LITE_LINEAR;
    card_buffer.image_mode = VG_LITE_NORMAL_IMAGE_MODE;
    error = vg_lite_allocate(&card_buffer);
    if (error != VG_LITE_SUCCESS)
    {
        cleanup();
        return error;
    }

    error = allocate_asset_buffer(&asset_7_buffer, ASSET_7_WIDTH, ASSET_7_HEIGHT, &asset_7_pixels);
    if (error != VG_LITE_SUCCESS)
    {
        cleanup();
        return error;
    }

    error = allocate_asset_buffer(&asset_diamond_buffer, ASSET_DIAMOND_WIDTH, ASSET_DIAMOND_HEIGHT, &asset_diamond_pixels);
    if (error != VG_LITE_SUCCESS)
    {
        cleanup();
        return error;
    }

    generate_digit_7_asset();
    generate_diamond_asset();

    /* The card artwork is static, so compose it once into its off-screen buffer. */
    error = compose_card();
    if (error != VG_LITE_SUCCESS)
    {
        cleanup();
        return error;
    }

    return VG_LITE_SUCCESS;
}

int main(void)
{
    BOARD_InitHardware();

    if (xTaskCreate(vglite_task, "vglite_task", configMINIMAL_STACK_SIZE + 1024U, NULL, configMAX_PRIORITIES - 1U,
                    NULL) != pdPASS)
    {
        PRINTF("Task creation failed!.\r\n");
        /* coverity[infinite_loop] */
        while (1)
        {
        }
    }

    vTaskStartScheduler();
    /* coverity[infinite_loop] */
    for (;;)
    {
    }
}

static void vglite_task(void *pvParameters)
{
    status_t status;
    vg_lite_error_t error;
    vg_lite_buffer_t *rt;

    (void)pvParameters;

    status = BOARD_PrepareVGLiteController();
    if (status != kStatus_Success)
    {
        PRINTF("Prepare VGlite controller error\r\n");
        /* coverity[infinite_loop] */
        while (1)
        {
        }
    }

    error = init_vg_lite();
    if (error != VG_LITE_SUCCESS)
    {
        PRINTF("init_vg_lite() failed: %d\r\n", error);
        /* coverity[infinite_loop] */
        while (1)
        {
        }
    }

    PRINTF("card_freertos: rendering card to display.\r\n");

    while (1)
    {
        rt = VGLITE_GetRenderTarget(&window);
        if (rt == NULL)
        {
            PRINTF("VGLITE_GetRenderTarget() returned NULL\r\n");
            cleanup();
            /* coverity[infinite_loop] */
            while (1)
            {
            }
        }

        error = draw_card_to_target(rt);
        if (error != VG_LITE_SUCCESS)
        {
            PRINTF("draw_card_to_target() failed: %d\r\n", error);
            cleanup();
            /* coverity[infinite_loop] */
            while (1)
            {
            }
        }

        VGLITE_SwapBuffers(&window);

        vTaskDelay(pdMS_TO_TICKS(33));
    }
}
