/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_ui.h"

int orch_ui_present(orch_ui_t *ui, const orch_ui_output_t *output)
{
    orch_ui_snapshot_t snapshot;
    uint8_t leds[ORCH_UI_LED_COUNT];
    if (!ui || !output || !output->write_leds) return 0;
    (void)orch_ui_service_pending_presets(ui);
    if (!orch_ui_read(ui, &snapshot)) return 0;
    orch_ui_render(&snapshot, &output->display);
    orch_ui_build_led_frame(&snapshot, leds);
    output->write_leds(output->led_context, leds, ORCH_UI_LED_COUNT);
    return 1;
}
