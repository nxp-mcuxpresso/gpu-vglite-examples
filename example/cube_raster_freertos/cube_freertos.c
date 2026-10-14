/*
 * Copyright 2026 NXP
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/* FreeRTOS kernel includes. */
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include <math.h>

#include "fsl_debug_console.h"
#include "board.h"
#include "app.h"

#include "vglite_support.h"
#include "vglite_window.h"
/*-----------------------------------------------------------*/
#include "vg_lite.h"

#include "display_support.h"

#include "draw_cube.h"

/*******************************************************************************
 * Definitions
 ******************************************************************************/

/*******************************************************************************
 * Prototypes
 ******************************************************************************/
static void vglite_task(void *pvParameters);

/*******************************************************************************
 * Variables
 ******************************************************************************/
extern uint32_t _ccdma_buf_base __attribute__((weak));
extern uint32_t _ccdma_buf_end __attribute__((weak));
extern uint32_t _ccdma_buf_size __attribute__((weak));

static vg_lite_display_t display;
static vg_lite_window_t window;

#if (USE_BUFFER_COMPRESSION == 1)
static vg_lite_compression_info_t c_info;
#endif

/*******************************************************************************
 * Code
 ******************************************************************************/
int main(void)
{
    /* Init board hardware. */
    BOARD_InitHardware();

    if (xTaskCreate(vglite_task, "vglite_task", configMINIMAL_STACK_SIZE + 2048, NULL, configMAX_PRIORITIES - 2, NULL) !=
        pdPASS)
    {
        PRINTF("Task creation failed!.\r\n");
        while (1)
            ;
    }

    vTaskStartScheduler();
    for (;;)
        ;
}

static void cleanup(void)
{
    vg_lite_close();
}

static vg_lite_error_t init_vg_lite(void)
{
    vg_lite_error_t error = VG_LITE_SUCCESS;

    error = VGLITE_CreateDisplay(&display);
    if (error)
    {
        PRINTF("VGLITE_CreateDisplay failed: VGLITE_CreateDisplay() returned error %d\n", error);
        return error;
    }
    /* Initialize the window */
#if (USE_BUFFER_COMPRESSION == 1)
    error = VGLITE_SetCompressionInfo(&c_info);
    if (error)
    {
        PRINTF("VGLITE_SetCompressionInfo failed: VGLITE_SetCompressionInfo() returned error %d\n", error);
        cleanup();
        return error;
    }
    error = VGLITE_CreateWindow(&display, &window, &c_info);
#else
    error = VGLITE_CreateWindow(&display, &window, NULL);
#endif
    if (error)
    {
        PRINTF("VGLITE_CreateWindow failed: VGLITE_CreateWindow() returned error %d\n", error);
        return error;
    }
    /* Set GPU command buffer size for this drawing task. */
    error = vg_lite_set_command_buffer_size(VG_LITE_COMMAND_BUFFER_SIZE);
    if (error)
    {
        PRINTF("vg_lite_set_command_buffer_size() returned error %d\n", error);
        cleanup();
        return error;
    }
    /* Initialize the draw */
    error = vg_lite_init(DEFAULT_VG_LITE_TW_WIDTH, DEFAULT_VG_LITE_TW_HEIGHT);
    if (error)
    {
        PRINTF("vg_lite engine init failed: vg_lite_init() returned error %d\n", error);
        cleanup();
        return error;
    }

    if (&_ccdma_buf_base != NULL && &_ccdma_buf_size != NULL)
        vg_lite_set_command_buffer((uint32_t)&_ccdma_buf_base, (uint32_t)&_ccdma_buf_size);

    if (!load_texture_images())
    {
        PRINTF("load texture images failed: load_texture_images() returned false \n");
        cleanup();
        return VG_LITE_INVALID_ARGUMENT;
    }

    return error;
}

static void redraw(void)
{
    vg_lite_buffer_t *rt = VGLITE_GetRenderTarget(&window);
    if (rt == NULL)
    {
        PRINTF("vg_lite_get_renderTarget error\r\n");
        while (1)
            ;
    }

    /* Clear the buffer with black color */
    vg_lite_clear(rt, NULL, 0x00000000);

    /* Draw cube */
    draw_cube(rt);

    VGLITE_SwapBuffers(&window);

    return;
}

uint32_t getTime(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void vglite_task(void *pvParameters)
{
    status_t status;
    vg_lite_error_t error;
    uint32_t startTime, time, n = 0, fps_x_1000;

    status = BOARD_PrepareVGLiteController();
    if (status != kStatus_Success)
    {
        PRINTF("Prepare VGlite controller error\r\n");
        while (1)
            ;
    }

    error = init_vg_lite();
    if (error)
    {
        PRINTF("init_vg_lite failed: init_vg_lite() returned error %d\n", error);
        while (1)
            ;
    }

    startTime = getTime();
    while (1)
    {
        redraw();
        n++;
        if (n >= 60)
        {
            time       = getTime() - startTime;
            fps_x_1000 = (n * 1000 * 1000) / time;
            PRINTF("%d frames in %d mSec: %d.%d FPS\r\n", n, time, fps_x_1000 / 1000, fps_x_1000 % 1000);
            n         = 0;
            startTime = getTime();
        }
    }
}
