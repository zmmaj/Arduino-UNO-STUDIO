#include <stdio.h>
#include <gfx/render.h>
#include <ui/label.h>

#include "uno_panel.h"

static ui_window_t *p_window;
static uno_panel_cb_t p_cb;
static ui_pbutton_t *pin_btns[12];
static bool pin_states[14];
static ui_progress_t *adc_bars[4];
static ui_label_t *adc_val_lbls[4];
static ui_pbutton_t *adc_btn;
static ui_progress_t *main_progress;

static void on_pin_clicked(ui_pbutton_t *btn, void *arg)
{
	(void) btn;
	int pin = (int)(uintptr_t)arg;
	if (pin < 2 || pin > 13)
		return;

	pin_states[pin] = !pin_states[pin];
	uno_panel_set_pin_ui(pin, pin_states[pin]);

	if (p_cb.on_pin_toggle)
		p_cb.on_pin_toggle(pin, pin_states[pin]);
}

static void on_adc_clicked(ui_pbutton_t *btn, void *arg)
{
	(void) btn;
	(void) arg;
	if (p_cb.on_adc_refresh)
		p_cb.on_adc_refresh();
}

static ui_pbutton_cb_t pin_cb = { .clicked = on_pin_clicked };
static ui_pbutton_cb_t adc_cb = { .clicked = on_adc_clicked };

errno_t uno_panel_create(ui_resource_t *res, ui_window_t *window,
    ui_fixed_t *fixed, const gfx_rect_t *panel_rect,
    const gfx_rect_t *prog_rect, const uno_panel_cb_t *cb)
{
	errno_t rc;
	gfx_rect_t r;
	ui_label_t *lbl = NULL;

	p_window = window;
	p_cb = *cb;

	int x0 = panel_rect->p0.x + 12;
	int y0 = panel_rect->p0.y + 6;

	/* 1. Naslov za digitalne izlaze */
	rc = ui_label_create(res, "DIGITALNI IZLAZI (D2 - D13):", &lbl);
	if (rc != EOK) return rc;
	r.p0.x = x0; r.p0.y = y0;
	r.p1.x = panel_rect->p1.x - 10; r.p1.y = y0 + 18;
	ui_label_set_rect(lbl, &r);
	(void) ui_fixed_add(fixed, ui_label_ctl(lbl));

	/* 2. 12 dugmica D2..D13 (4 reda po 3 dugmeta) */
	for (int idx = 0; idx < 12; idx++) {
		int pin = idx + 2;
		int row = idx / 3;
		int col = idx % 3;
		char cap[24];
		snprintf(cap, sizeof(cap), "D%-2d: OFF", pin);

		rc = ui_pbutton_create(res, cap, &pin_btns[idx]);
		if (rc != EOK) return rc;
		ui_pbutton_set_cb(pin_btns[idx], &pin_cb, (void *)(uintptr_t)pin);

		r.p0.x = x0 + col * 145;
		r.p0.y = y0 + 24 + row * 34;
		r.p1.x = r.p0.x + 135;
		r.p1.y = r.p0.y + 26;
		ui_pbutton_set_rect(pin_btns[idx], &r);
		(void) ui_fixed_add(fixed, ui_pbutton_ctl(pin_btns[idx]));
	}

	/* 3. Naslov za analogne ulaze */
	int ay0 = y0 + 172;
	rc = ui_label_create(res, "ANALOGNI ULAZI (A0 - A3 | 0..1023):", &lbl);
	if (rc != EOK) return rc;
	r.p0.x = x0; r.p0.y = ay0;
	r.p1.x = panel_rect->p1.x - 10; r.p1.y = ay0 + 18;
	ui_label_set_rect(lbl, &r);
	(void) ui_fixed_add(fixed, ui_label_ctl(lbl));

	/* 4. Cetiri progress bara za A0..A3 */
	for (int ch = 0; ch < 4; ch++) {
		int ry = ay0 + 24 + ch * 28;
		char acap[16];
		snprintf(acap, sizeof(acap), "A%d:", ch);

		rc = ui_label_create(res, acap, &lbl);
		if (rc != EOK) return rc;
		r.p0.x = x0; r.p0.y = ry + 2;
		r.p1.x = x0 + 32; r.p1.y = ry + 20;
		ui_label_set_rect(lbl, &r);
		(void) ui_fixed_add(fixed, ui_label_ctl(lbl));

		rc = ui_progress_create(res, 0, &adc_bars[ch]);
        ui_progress_set_value(adc_bars[ch], 0);
		if (rc != EOK) return rc;
		r.p0.x = x0 + 36; r.p0.y = ry;
		r.p1.x = panel_rect->p1.x - 75; r.p1.y = ry + 20;
		ui_progress_set_rect(adc_bars[ch], &r);
		(void) ui_fixed_add(fixed, ui_progress_ctl(adc_bars[ch]));

		rc = ui_label_create(res, "0", &adc_val_lbls[ch]);
		if (rc != EOK) return rc;
		r.p0.x = panel_rect->p1.x - 68; r.p0.y = ry + 2;
		r.p1.x = panel_rect->p1.x - 10; r.p1.y = ry + 20;
		ui_label_set_rect(adc_val_lbls[ch], &r);
		(void) ui_fixed_add(fixed, ui_label_ctl(adc_val_lbls[ch]));
	}

	/* 5. Dugme za osvezavanje analognih senzora */
	rc = ui_pbutton_create(res, "Osvezi senzore (Ctrl-G)", &adc_btn);
	if (rc != EOK) return rc;
	ui_pbutton_set_cb(adc_btn, &adc_cb, NULL);
	r.p0.x = x0; r.p0.y = ay0 + 142;
	r.p1.x = x0 + 220; r.p1.y = r.p0.y + 28;
	ui_pbutton_set_rect(adc_btn, &r);
	(void) ui_fixed_add(fixed, ui_pbutton_ctl(adc_btn));

	/* 6. Donji progress bar za prenos/flesovanje (0..100%) */
	rc = ui_progress_create(res, 0, &main_progress);
    ui_progress_set_value(main_progress, 0);

	if (rc != EOK) return rc;
	r = *prog_rect;
	ui_progress_set_rect(main_progress, &r);
	(void) ui_fixed_add(fixed, ui_progress_ctl(main_progress));

	return EOK;
}

void uno_panel_set_pin_ui(int pin, bool on)
{
	if (pin < 2 || pin > 13)
		return;
	int idx = pin - 2;
	pin_states[pin] = on;

	char cap[24];
	snprintf(cap, sizeof(cap), "D%-2d: %s", pin, on ? "ON " : "OFF");
	(void) ui_pbutton_set_caption(pin_btns[idx], cap);
	ui_pbutton_set_light(pin_btns[idx], on);
	(void) ui_pbutton_paint(pin_btns[idx]);
	(void) gfx_update(ui_window_get_gc(p_window));
}

void uno_panel_set_adc(const uint16_t vals[4])
{
	for (int ch = 0; ch < 4; ch++) {
		uint16_t v = vals[ch] > 1023 ? 1023 : vals[ch];
		unsigned pct = (unsigned)((v * 100) / 1023);
		ui_progress_set_value(adc_bars[ch], pct);
		(void) ui_progress_paint(adc_bars[ch]);

		char buf[16];
		snprintf(buf, sizeof(buf), "%u", v);
		(void) ui_label_set_text(adc_val_lbls[ch], buf);
		(void) ui_label_paint(adc_val_lbls[ch]);
	}
	(void) gfx_update(ui_window_get_gc(p_window));
}


void uno_panel_set_progress(unsigned pct)
{
	if (!main_progress)
		return;
	if (pct > 100)
		pct = 100;
	ui_progress_set_value(main_progress, pct);
	(void) ui_progress_paint(main_progress);
	(void) gfx_update(ui_window_get_gc(p_window));
}
