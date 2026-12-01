#ifndef UNO_PANEL_H
#define UNO_PANEL_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <gfx/coord.h>
#include <ui/fixed.h>
#include <ui/pbutton.h>
#include <ui/progress.h>
#include <ui/resource.h>
#include <ui/window.h>

typedef struct {
	void (*on_pin_toggle)(int pin, bool new_state);
	void (*on_adc_refresh)(void);
} uno_panel_cb_t;

extern errno_t uno_panel_create(ui_resource_t *res, ui_window_t *window,
    ui_fixed_t *fixed, const gfx_rect_t *panel_rect,
    const gfx_rect_t *prog_rect, const uno_panel_cb_t *cb);

extern void uno_panel_set_pin_ui(int pin, bool on);
extern void uno_panel_set_adc(const uint16_t vals[4]);
extern void uno_panel_set_progress(unsigned pct);

#endif
