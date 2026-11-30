#include <stdbool.h>
#include <stdint.h>

#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"

#define FRAME_CLEAR 0xFF101820u
#define FRAME_BUFFERS 2

/* Initial milestone: native XEX startup, display lifecycle, controller exit. */
static void app_loop(uint32_t width, uint32_t height)
{
    for (;;) {
        INPUT_STATE state = {0};
        if (XamInputGetState(0, 0, &state) == ERROR_SUCCESS &&
            (state.gamepad.buttons & INPUT_GAMEPAD_BACK))
            break;

        uint32_t front = 0;
        NTSTATUS status = xsdk_present_begin(&front, 5000);
        if (!NT_SUCCESS(status)) {
            xsdk_log_write("X360CodeStudio: present begin failed: %08X",
                           (unsigned)status);
            break;
        }
        xsdk_gpu_resolve(front, width, height, FRAME_CLEAR);
        xsdk_present_end();
    }
}

int main(void)
{
    xsdk_log_write("X360 Code Studio: startup");
    (void)xsdk_splash_show(1500);

    NTSTATUS status = xsdk_gpu_open();
    if (!NT_SUCCESS(status)) {
        xsdk_log_write("X360CodeStudio: GPU init failed: %08X", (unsigned)status);
        return 1;
    }

    uint32_t width = 0, height = 0;
    status = xsdk_present_open(XSDK_DISPLAY_720P, FRAME_BUFFERS, 1,
                              &width, &height);
    if (!NT_SUCCESS(status)) {
        xsdk_log_write("X360CodeStudio: display init failed: %08X",
                       (unsigned)status);
        (void)xsdk_gpu_close();
        return 1;
    }

    xsdk_log_write("X360 Code Studio display: %ux%u", (unsigned)width,
                   (unsigned)height);
    app_loop(width, height);
    xsdk_present_close();
    status = xsdk_gpu_close();
    if (!NT_SUCCESS(status))
        xsdk_log_write("X360CodeStudio: GPU shutdown warning: %08X",
                       (unsigned)status);
    xsdk_log_write("X360 Code Studio: exit");
    return 0;
}
