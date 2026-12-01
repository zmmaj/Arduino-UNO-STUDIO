/*
 * SrBinOS Arduino UNO Editor
 * Bazirano na edit aplikaciji (Jiri Svoboda / Martin Sucha)
 */

#include <align.h>
#include <clipboard.h>
#include <dirent.h>
#include <errno.h>
#include <gfx/color.h>
#include <gfx/cursor.h>
#include <gfx/font.h>
#include <gfx/render.h>
#include <gfx/text.h>
#include <io/kbd_event.h>
#include <io/keycode.h>
#include <io/pos_event.h>
#include <io/style.h>
#include <macros.h>
#include <stdio.h>
#include <str_error.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdbool.h>
#include <str.h>
#include <types/common.h>
#include <ui/control.h>
#include <ui/filedialog.h>
#include <ui/fixed.h>
#include <ui/label.h>
#include <ui/menu.h>
#include <ui/menubar.h>
#include <ui/menudd.h>
#include <ui/menuentry.h>
#include <ui/msgdialog.h>
#include <ui/resource.h>
#include <ui/progress.h>
#include <ui/pbutton.h>
#include <ui/ui.h>
#include <ui/window.h>
#include <vfs/vfs.h>
#include <loc.h>
#include <io/chardev.h>
#include <fibril.h>

#include "uno_panel.h"
#include "sheet.h"
#include "meni.h"

static const char srbin_verzija[] = "SRBINOS_VER:1.0.0";
const char *__attribute__((used)) srbin_verzija_ptr = srbin_verzija;

#define CH340_REQ_MODE             (IPC_FIRST_USER_METHOD + 1)
#define CH340_CMD_BOOTLOADER_MODE  1
#define CH340_CMD_NORMAL_MODE      2

enum redraw_flags {
	REDRAW_TEXT	= (1 << 0),
	REDRAW_ROW	= (1 << 1),
	REDRAW_STATUS	= (1 << 2),
	REDRAW_CARET	= (1 << 3)
};

typedef struct {
	struct ui_control *control;
	ui_window_t *window;
	struct ui_resource *res;
	gfx_rect_t rect;
	gfx_color_t *color;
	gfx_color_t *sel_color;
	int rows, columns;
	int sh_row, sh_column;
	enum redraw_flags rflags;
	tag_t caret_pos;
	tag_t sel_start;
	keymod_t keymod;
	int ideal_column;
    gfx_color_t *bg_color;
} pane_t;

typedef struct {
	ui_t *ui;
	ui_window_t *window;
	ui_resource_t *ui_res;
	ui_menu_bar_t *menubar;
	ui_label_t *status;
	ui_progress_t *progress;
	ui_progress_t *adc_bar[4];
	ui_pbutton_t *pin_btn[12]; /* D2..D13 */
	ui_pbutton_t *adc_refresh_btn;
	bool pin_state[14];        /* Indeks 2..13 */
	uint16_t adc_val[4];
} edit_t;

typedef struct {
	char *file_name;
	sheet_t *sh;
} doc_t;

static edit_t edit;
static doc_t doc;
static pane_t pane;

#define ROW_BUF_SIZE 4096
#define BUF_SIZE 64
#define TAB_WIDTH 8

static void cursor_setvis(bool visible);
static void key_handle_press(kbd_event_t *ev);
static void key_handle_unmod(kbd_event_t const *ev);
static void key_handle_ctrl(kbd_event_t const *ev);
static void key_handle_shift(kbd_event_t const *ev);
static void key_handle_shift_ctrl(kbd_event_t const *ev);
static void key_handle_movement(unsigned int key, bool shift);
static void pos_handle(pos_event_t *ev);

static errno_t file_new(void);
static void file_open(void);
static errno_t file_open_file(const char *fname);
static errno_t file_save(char const *fname);
static void file_save_as(void);
static errno_t file_insert(const char *fname);
static errno_t file_save_range(char const *fname, spt_t const *spos,
    spt_t const *epos);
static char *range_get_str(spt_t const *spos, spt_t const *epos);

/* Arduino UNO funkcije */
static bool uno_find_service(service_id_t *out_svc_id, char *out_name, size_t max_len);
static void uno_read_data(void);
static size_t stk_read_bytes(chardev_t *cdev, uint8_t *dst, size_t count, int timeout_ms);
static void uno_write_data(void);
static void help_show_dialog(void);
static void uno_flash_builtin_eeprom(void);
static void uno_flash_hex_from_editor(void);



static errno_t pane_init(ui_window_t *, pane_t *);
static void pane_fini(pane_t *);
static ui_control_t *pane_ctl(pane_t *);
static errno_t pane_update(pane_t *);
static errno_t pane_text_display(pane_t *);
static void pane_row_display(void);
static errno_t pane_row_range_display(pane_t *, int r0, int r1);
static void pane_status_display(pane_t *);
static void pane_caret_display(pane_t *);

static void insert_char(char32_t c);
static void delete_char_before(void);
static void delete_char_after(void);
static void caret_update(void);
static void caret_move_relative(int drow, int dcolumn, enum dir_spec align_dir, bool select);
static void caret_move(spt_t spt, bool select, bool update_ideal_column);
static void caret_move_word_left(bool select);
static void caret_move_word_right(bool select);

static bool selection_active(void);
static void selection_sel_all(void);
static void selection_sel_range(spt_t pa, spt_t pb);
static void selection_get_points(spt_t *pa, spt_t *pb);
static void selection_delete(void);
static void selection_copy(void);
static void edit_cut(void);
static void edit_paste(void);
static void insert_clipboard_data(void);

static void pt_get_sof(spt_t *pt);
static void pt_get_eof(spt_t *pt);
static void pt_get_sol(spt_t *cpt, spt_t *spt);
static void pt_get_eol(spt_t *cpt, spt_t *ept);
static bool pt_is_word_beginning(spt_t *pt);
static bool pt_is_delimiter(spt_t *pt);
static bool pt_is_punctuation(spt_t *pt);
static spt_t pt_find_word_left(spt_t spt);
static spt_t pt_find_word_right(spt_t spt);

static int tag_cmp(tag_t const *a, tag_t const *b);
static int spt_cmp(spt_t const *a, spt_t const *b);
static int coord_cmp(coord_t const *a, coord_t const *b);

static void status_display(char const *str);
static errno_t edit_ui_create(edit_t *);
static void edit_ui_destroy(edit_t *);

static void edit_wnd_close(ui_window_t *, void *);
static void edit_wnd_focus(ui_window_t *, void *, unsigned);
static void edit_wnd_kbd_event(ui_window_t *, void *, kbd_event_t *);
static void edit_wnd_unfocus(ui_window_t *, void *, unsigned);

static ui_window_cb_t edit_window_cb = {
	.close = edit_wnd_close,
	.focus = edit_wnd_focus,
	.kbd = edit_wnd_kbd_event,
	.unfocus = edit_wnd_unfocus
};

static void edit_menubar_activate(ui_menu_bar_t *, void *);
static void edit_menubar_deactivate(ui_menu_bar_t *, void *);

static ui_menu_bar_cb_t edit_menubar_cb = {
	.activate = edit_menubar_activate,
	.deactivate = edit_menubar_deactivate
};

/* Meni akcije i callback tabela */
static void on_menu_save(void)
{
	if (doc.file_name != NULL)
		file_save(doc.file_name);
	else
		file_save_as();
}

static void on_menu_exit(void)
{
	ui_quit(edit.ui);
}

static uno_meni_cb_t mcb = {
	.on_file_open = file_open,
	.on_file_save = on_menu_save,
	.on_file_exit = on_menu_exit,
	.on_uno_read = uno_read_data,
	.on_uno_write = uno_write_data,
	.on_uno_flash_ee = uno_flash_builtin_eeprom,
	.on_uno_flash_hex = uno_flash_hex_from_editor,
	.on_help_about = help_show_dialog
};
static void pane_ctl_destroy(void *);
static errno_t pane_ctl_paint(void *);
static ui_evclaim_t pane_ctl_pos_event(void *, pos_event_t *);

ui_control_ops_t pane_ctl_ops = {
	.destroy = pane_ctl_destroy,
	.paint = pane_ctl_paint,
	.pos_event = pane_ctl_pos_event
};

static void open_dialog_bok(ui_file_dialog_t *, void *, const char *);
static void open_dialog_bcancel(ui_file_dialog_t *, void *);
static void open_dialog_close(ui_file_dialog_t *, void *);

static ui_file_dialog_cb_t open_dialog_cb = {
	.bok = open_dialog_bok,
	.bcancel = open_dialog_bcancel,
	.close = open_dialog_close
};

static void save_as_dialog_bok(ui_file_dialog_t *, void *, const char *);
static void save_as_dialog_bcancel(ui_file_dialog_t *, void *);
static void save_as_dialog_close(ui_file_dialog_t *, void *);

static ui_file_dialog_cb_t save_as_dialog_cb = {
	.bok = save_as_dialog_bok,
	.bcancel = save_as_dialog_bcancel,
	.close = save_as_dialog_close
};

static void help_dialog_bok(ui_msg_dialog_t *, void *, unsigned);
static void help_dialog_close(ui_msg_dialog_t *, void *);

static ui_msg_dialog_cb_t help_dialog_cb = {
	.button = help_dialog_bok,
	.close = help_dialog_close
};
static void uno_hw_toggle_pin(int pin, bool on)
{
    service_id_t svc_id;
    if (!uno_find_service(&svc_id, NULL, 0)) {
        status_display("UNO nije povezan!");
        return;
    }
    async_sess_t *sess = loc_service_connect(svc_id, INTERFACE_DDF, 0);
    if (!sess) return;
    chardev_t *cdev = NULL;
    if (chardev_open(sess, &cdev) == EOK) {
        uint8_t *cmd = malloc(4);
        if (cmd) {
            *(cmd + 0) = 0x10;
            *(cmd + 1) = (uint8_t)pin;
            *(cmd + 2) = on ? 1 : 0;
            size_t wr = 0;
            (void) chardev_write(cdev, cmd, 3, &wr);
            free(cmd);
        }
        chardev_close(cdev);
    }
    async_hangup(sess);

    char *msg = malloc(64);
    if (msg) {
        snprintf(msg, 64, "UNO Pin D%d -> %s", pin, on ? "HIGH (5V)" : "LOW (0V)");
        status_display(msg);
        free(msg);
    }
}

static void uno_hw_read_adc(void)
{
    service_id_t svc_id;
    if (!uno_find_service(&svc_id, NULL, 0)) {
        status_display("UNO nije povezan!");
        return;
    }
    async_sess_t *sess = loc_service_connect(svc_id, INTERFACE_DDF, 0);
    if (!sess) return;
    chardev_t *cdev = NULL;
    if (chardev_open(sess, &cdev) == EOK) {
        uint8_t cmd = 0x11;
        size_t wr = 0;
        (void) chardev_write(cdev, &cmd, 1, &wr);

        uint8_t *raw = malloc(16);
        if (raw) {
            if (stk_read_bytes(cdev, raw, 8, 500) == 8) {
                uint16_t vals[4];
                for (int ch = 0; ch < 4; ch++)
                    vals[ch] = (uint16_t)((*(raw + ch * 2) << 8) | *(raw + ch * 2 + 1));
                uno_panel_set_adc(vals);
                status_display("UNO: Analogni ulazi A0-A3 osvezeni!");
            } else {
                status_display("UNO: Nema odgovora sa ADC (proveri Ctrl-B).");
            }
            free(raw);
        }
        chardev_close(cdev);
    }
    async_hangup(sess);
}

static uno_panel_cb_t p_cb = {
    .on_pin_toggle = uno_hw_toggle_pin,
    .on_adc_refresh = uno_hw_read_adc
};


int main(int argc, char *argv[])
{
	if (argc > 100) {
		printf("%s\n", srbin_verzija);
	}
	errno_t rc;

	pane.sh_row = 1;
	pane.sh_column = 1;

	rc = edit_ui_create(&edit);
	if (rc != EOK)
		return 1;

	if (argc == 2) {
		doc.file_name = str_dup(argv[1]);
		rc = file_open_file(argv[1]);
		if (rc != EOK) {
			status_display("Fajl nije pronadjen. Pocinjem prazan dokument.");
			rc = file_new();
		}
	} else if (argc > 1) {
		printf("Neispravni argumenti.\n");
		return -2;
	} else {
		rc = file_new();
	}

	rc = ui_window_paint(edit.window);
	if (rc != EOK) {
		printf("Greska pri iscrtavanju prozora.\n");
		return rc;
	}

		/* Provera da li je Arduino UNO prijavljen na sistemu */
	service_id_t uno_svc;
	char *uno_name = malloc(256);
	char *status_msg = malloc(512);
	if (uno_name && status_msg && uno_find_service(&uno_svc, uno_name, 256)) {
		snprintf(status_msg, 512,
		    "UNO povezan (%s) | Spreman za rad.", uno_name);
		status_display(status_msg);
	} else {
		status_display("UPOZORENJE: Arduino UNO nije prijavljen na sistemu!");
	}
	free(uno_name);
	free(status_msg);

	ui_run(edit.ui);

	edit_ui_destroy(&edit);
	return 0;
}

static errno_t edit_ui_create(edit_t *edit)
{
	errno_t rc;
	const char *display_spec = UI_ANY_DEFAULT;
	ui_wnd_params_t params;
	ui_fixed_t *fixed = NULL;
	gfx_rect_t arect;
	gfx_rect_t rect;

	rc = ui_create(display_spec, &edit->ui);
	if (rc != EOK) {
		printf("Greska pri kreiranju UI na display %s.\n", display_spec);
		goto error;
	}

	ui_wnd_params_init(&params);
	params.caption = "SrBinOS Arduino UNO Studio";
	params.rect.p0.x = 0;
	params.rect.p0.y = 0;

	if (ui_is_textmode(edit->ui)) {
		params.rect.p1.x = 120;
		params.rect.p1.y = 35;
	} else {
		params.rect.p1.x = 960;
		params.rect.p1.y = 520;
	}

	rc = ui_window_create(edit->ui, &params, &edit->window);
	if (rc != EOK) {
		printf("Greska pri kreiranju prozora.\n");
		goto error;
	}

	ui_window_set_cb(edit->window, &edit_window_cb, (void *) edit);
	edit->ui_res = ui_window_get_res(edit->window);

	rc = ui_fixed_create(&fixed);
	if (rc != EOK) {
		printf("Greska pri kreiranju izgleda.\n");
		goto error;
	}

	ui_window_get_app_rect(edit->window, &arect);

	/* Meni bar (iz meni.c) */
	rect.p0.x = arect.p0.x;
	rect.p0.y = arect.p0.y;
	rect.p1.x = arect.p1.x;
	rect.p1.y = ui_is_textmode(edit->ui) ? (arect.p0.y + 1) : (arect.p0.y + 22);

	rc = uno_meni_create(edit->ui, edit->window, fixed, &rect,
	    &edit_menubar_cb, (void *) edit, &mcb, &edit->menubar);
	if (rc != EOK)
		goto error;

	/* Levi panel editora */
	rc = pane_init(edit->window, &pane);
	if (rc != EOK)
		goto error;

	rc = ui_fixed_add(fixed, pane_ctl(&pane));
	if (rc != EOK)
		goto error;

	/* Statusna linija na dnu prozora */
	rc = ui_label_create(edit->ui_res, "", &edit->status);
	if (rc != EOK)
		goto error;

	rect.p0.x = arect.p0.x;
	rect.p0.y = ui_is_textmode(edit->ui) ? (arect.p1.y - 1) : (arect.p1.y - 22);
	rect.p1.x = arect.p1.x - 190;
	rect.p1.y = arect.p1.y;
	ui_label_set_rect(edit->status, &rect);

	rc = ui_fixed_add(fixed, ui_label_ctl(edit->status));
	if (rc != EOK)
		goto error;

	gfx_rect_t prect, prog_rect;
	prect.p0.x = arect.p0.x + (arect.p1.x - arect.p0.x) / 2;
	prect.p0.y = arect.p0.y + 22;
	prect.p1.x = arect.p1.x;
	prect.p1.y = arect.p1.y - 24;

	prog_rect.p0.x = arect.p1.x - 180;
	prog_rect.p0.y = arect.p1.y - 22;
	prog_rect.p1.x = arect.p1.x - 6;
	prog_rect.p1.y = arect.p1.y - 2;

	rc = uno_panel_create(edit->ui_res, edit->window, fixed, &prect, &prog_rect, &p_cb);
	if (rc != EOK)
		goto error;


	ui_window_add(edit->window, ui_fixed_ctl(fixed));
	return EOK;

error:
	if (edit->window != NULL)
		ui_window_destroy(edit->window);
	if (edit->ui != NULL)
		ui_destroy(edit->ui);
	return rc;
}


static void edit_ui_destroy(edit_t *edit)
{
    ui_window_destroy(edit->window);
    ui_destroy(edit->ui);
}

/* Pronalazi Service ID za Arduino UNO u /loc/devices */
static bool uno_find_service(service_id_t *out_svc_id, char *out_name, size_t max_len)
{
	const char *dev_dir = "/loc/devices";
	DIR *dir = opendir(dev_dir);
	if (!dir)
		return false;

	struct dirent *de;
	while ((de = readdir(dir)) != NULL) {
		if (str_str(de->d_name, "usb") != NULL &&
		    str_str(de->d_name, "\\a") != NULL) {
			/* loc_service_get_id trazi putanju bez "/loc/" prefiksa, npr. "devices/\hw\..." */
			char svc_path[512];
			str_cpy(svc_path, sizeof(svc_path), "devices/");
			str_append(svc_path, sizeof(svc_path), de->d_name);

			if (loc_service_get_id(svc_path, out_svc_id, 0) == EOK) {
				if (out_name && max_len > 0)
					str_cpy(out_name, max_len, de->d_name);
				closedir(dir);
				return true;
			}
		}
	}

	closedir(dir);
	return false;
}

/* Cita podatke sa Arduino UNO preko chardev interfejsa */
/* Cita sve podatke sa Arduino UNO preko chardev interfejsa */
static void uno_read_data(void)
{
	service_id_t svc_id;
	if (!uno_find_service(&svc_id, NULL, 0)) {
		status_display("UNO nije pronadjen! Proveri USB vezu.");
		return;
	}

	async_sess_t *sess = loc_service_connect(svc_id, INTERFACE_DDF, 0);
	if (!sess) {
		status_display("Greska pri povezivanju na UNO servis.");
		return;
	}

	chardev_t *cdev = NULL;
	errno_t rc = chardev_open(sess, &cdev);
	if (rc != EOK) {
		async_hangup(sess);
		status_display("Greska pri otvaranju UNO chardev sesije.");
		return;
	}

	char *buf = malloc(1024);
	if (!buf) {
		chardev_close(cdev);
		async_hangup(sess);
		status_display("Greska: Nema memorije.");
		return;
	}

	/* 1. Pokupimo ako je nesto vec cekalo u baferu drajvera */
	size_t total = 0;
	size_t n = 0;
	(void) chardev_read(cdev, buf, 1023, &n, chardev_f_none);
	total += n;

	/* 2. Saljemo upit '?' Arduinu da posalje sadrzaj EEPROM-a */
	size_t q_written = 0;
	(void) chardev_write(cdev, "?", 1, &q_written);

	/* 3. Sakupljamo sve pristigle bajtove tokom 600ms (dok stizu 1 po 1 preko USB-a) */
	int idle_ms = 0;
	while (total < 1020 && idle_ms < 600) {
		fibril_usleep(20000); /* 20ms */
		n = 0;
		rc = chardev_read(cdev, buf + total, 1023 - total, &n, chardev_f_none);
		if (rc == EOK && n > 0) {
			total += n;
			idle_ms = 0; /* Resetujemo tajmer cim stigne novi bajt! */
		} else {
			idle_ms += 20;
		}
	}

	chardev_close(cdev);
	async_hangup(sess);

	if (total == 0) {
		free(buf);
		status_display("UNO: Nema novih podataka za citanje.");
		pane_caret_display(&pane);
		cursor_setvis(true);
		(void) gfx_update(ui_window_get_gc(edit.window));
		return;
	}

	*(buf + total) = '\0';

	spt_t eof;
	pt_get_eof(&eof);
	caret_move(eof, false, true);

	size_t off = 0;
	while (off < total) {
		char32_t c = str_decode(buf, &off, total);
		if (c == '\0')
			break;
		if (c != '\r')
			insert_char(c);
	}

	free(buf);

	pane.rflags |= (REDRAW_TEXT | REDRAW_CARET);
	pane_update(&pane);
	(void) gfx_update(ui_window_get_gc(edit.window));

	char *msg = malloc(128);
	if (msg) {
		snprintf(msg, 128, "UNO: Procitano %zu bajtova.", total);
		status_display(msg);
		free(msg);
	}
}



/* Salje kompletan tekst iz editora u Arduino UNO preko chardev interfejsa */
static void uno_write_data(void)
{
	service_id_t svc_id;
	if (!uno_find_service(&svc_id, NULL, 0)) {
		status_display("UNO nije pronadjen! Proveri USB vezu.");
		return;
	}

	spt_t sp, ep;
	pt_get_sof(&sp);
	pt_get_eof(&ep);

	char *text = range_get_str(&sp, &ep);
	if (!text) {
		status_display("Greska: Nema memorije.");
		return;
	}

	size_t len = str_size(text);
	if (len == 0) {
		free(text);
		status_display("Editor je prazan, nema sta da se upise u UNO.");
		return;
	}

	async_sess_t *sess = loc_service_connect(svc_id, INTERFACE_DDF, 0);
	if (!sess) {
		free(text);
		status_display("Greska pri povezivanju na UNO servis.");
		return;
	}

	chardev_t *cdev = NULL;
	errno_t rc = chardev_open(sess, &cdev);
	if (rc != EOK) {
		async_hangup(sess);
		free(text);
		status_display("Greska pri otvaranju UNO chardev sesije.");
		return;
	}

	uno_panel_set_progress(0);
	size_t written = 0;
	for (size_t i = 0; i < len; i++) {
		size_t w1 = 0;
		rc = chardev_write(cdev, text + i, 1, &w1);
		if (rc != EOK)
			break;
		written += w1;
		uno_panel_set_progress((unsigned)(((i + 1) * 100) / len));
	}
	if (rc == EOK) {
		size_t eot_written = 0;
		(void) chardev_write(cdev, "\x04", 1, &eot_written);
	}

	chardev_close(cdev);
	async_hangup(sess);
	free(text);

	char *msg = malloc(128);
	if (msg) {
		if (rc != EOK || written == 0) {
			snprintf(msg, 128, "UNO greska: %s", str_error(rc));
		} else {
			snprintf(msg, 128, "UNO: Uspesno upisano %zu bajtova!", written);
		}
		status_display(msg);
		free(msg);
	}
}

/* Minimalni, 100% provereni AVR (ATmega328P @ 16MHz) firmver za EEPROM (128 bajtova):
 * - Svaki tekst poslat do '\n' upisuje u EEPROM[0..N] i blinkne LED 13
 * - Na primljeni znak '?' salje ceo sadrzaj EEPROM-a nazad preko TX-a (9600 baud)
 */
static const uint8_t uno_eeprom_fw[] = {
  0x0c, 0x94, 0x34, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00,
  0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00,
  0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00,
  0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00,
  0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00,
  0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00,
  0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00,
  0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00,
  0x0c, 0x94, 0x3e, 0x00, 0x0c, 0x94, 0x3e, 0x00, 0x11, 0x24, 0x1f, 0xbe,
  0xcf, 0xef, 0xd8, 0xe0, 0xde, 0xbf, 0xcd, 0xbf, 0x0e, 0x94, 0x47, 0x00,
  0x0c, 0x94, 0x33, 0x01, 0x0c, 0x94, 0x00, 0x00, 0x90, 0x91, 0xc0, 0x00,
  0x95, 0xff, 0xfc, 0xcf, 0x80, 0x93, 0xc6, 0x00, 0x08, 0x95, 0x10, 0x92,
  0xc0, 0x00, 0x10, 0x92, 0xc5, 0x00, 0x87, 0xe6, 0x80, 0x93, 0xc4, 0x00,
  0x88, 0xe1, 0x80, 0x93, 0xc1, 0x00, 0x86, 0xe0, 0x80, 0x93, 0xc2, 0x00,
  0x8a, 0xb1, 0x8c, 0x6f, 0x8a, 0xb9, 0x84, 0xb1, 0x8f, 0x63, 0x84, 0xb9,
  0xc0, 0xe0, 0xd0, 0xe0, 0x87, 0xe8, 0xd8, 0x2e, 0x01, 0xe0, 0x10, 0xe0,
  0x80, 0x91, 0xc0, 0x00, 0x87, 0xff, 0xfc, 0xcf, 0x60, 0x91, 0xc6, 0x00,
  0x6f, 0x33, 0xd1, 0xf4, 0xe1, 0x2c, 0xf1, 0x2c, 0xc7, 0x01, 0x0e, 0x94,
  0x19, 0x01, 0x9f, 0xef, 0x98, 0x0f, 0x9e, 0x3f, 0x78, 0xf7, 0x0e, 0x94,
  0x40, 0x00, 0x8f, 0xe3, 0x9f, 0xe1, 0x01, 0x97, 0xf1, 0xf7, 0x00, 0xc0,
  0x00, 0x00, 0x9f, 0xef, 0xe9, 0x1a, 0xf9, 0x0a, 0x28, 0xee, 0xe2, 0x16,
  0x23, 0xe0, 0xf2, 0x06, 0x49, 0xf7, 0xde, 0xcf, 0x64, 0x30, 0x91, 0xf4,
  0x60, 0xe0, 0xce, 0x01, 0x0e, 0x94, 0x21, 0x01, 0x2d, 0x9a, 0x4f, 0xef,
  0x57, 0xee, 0x83, 0xe0, 0x41, 0x50, 0x50, 0x40, 0x80, 0x40, 0xe1, 0xf7,
  0x00, 0xc0, 0x00, 0x00, 0x2d, 0x98, 0xc0, 0xe0, 0xd0, 0xe0, 0xca, 0xcf,
  0x60, 0x31, 0x09, 0xf0, 0x42, 0xc0, 0x80, 0x91, 0xc0, 0x00, 0x87, 0xff,
  0xfc, 0xcf, 0x80, 0x91, 0xc6, 0x00, 0x90, 0x91, 0xc0, 0x00, 0x97, 0xff,
  0xfc, 0xcf, 0x90, 0x91, 0xc6, 0x00, 0x2e, 0xef, 0x28, 0x0f, 0x26, 0x30,
  0xb8, 0xf4, 0x99, 0x23, 0x51, 0xf0, 0x2b, 0xb1, 0xa8, 0x01, 0x02, 0xc0,
  0x44, 0x0f, 0x55, 0x1f, 0x8a, 0x95, 0xe2, 0xf7, 0xca, 0x01, 0x82, 0x2b,
  0x09, 0xc0, 0x9b, 0xb1, 0x98, 0x01, 0x01, 0xc0, 0x22, 0x0f, 0x8a, 0x95,
  0xea, 0xf7, 0x82, 0x2f, 0x80, 0x95, 0x89, 0x23, 0x8b, 0xb9, 0xa0, 0xcf,
  0x88, 0x50, 0x86, 0x30, 0x08, 0xf0, 0x9c, 0xcf, 0x99, 0x23, 0x51, 0xf0,
  0x25, 0xb1, 0xa8, 0x01, 0x02, 0xc0, 0x44, 0x0f, 0x55, 0x1f, 0x8a, 0x95,
  0xe2, 0xf7, 0xca, 0x01, 0x82, 0x2b, 0x09, 0xc0, 0x95, 0xb1, 0x98, 0x01,
  0x01, 0xc0, 0x22, 0x0f, 0x8a, 0x95, 0xea, 0xf7, 0x82, 0x2f, 0x80, 0x95,
  0x89, 0x23, 0x85, 0xb9, 0x85, 0xcf, 0x61, 0x31, 0x59, 0xf5, 0xf1, 0x2c,
  0x8f, 0x2d, 0x80, 0x64, 0x80, 0x93, 0x7c, 0x00, 0xd0, 0x92, 0x7a, 0x00,
  0x80, 0x91, 0x7a, 0x00, 0x80, 0x64, 0x80, 0x93, 0x7a, 0x00, 0x80, 0x91,
  0x7a, 0x00, 0x86, 0xfd, 0xfc, 0xcf, 0xa0, 0x90, 0x78, 0x00, 0xb0, 0x90,
  0x79, 0x00, 0x8b, 0x2d, 0x0e, 0x94, 0x40, 0x00, 0x8f, 0xe3, 0x9f, 0xe1,
  0x01, 0x97, 0xf1, 0xf7, 0x00, 0xc0, 0x00, 0x00, 0x8a, 0x2d, 0x0e, 0x94,
  0x40, 0x00, 0x8f, 0xe3, 0x9f, 0xe1, 0x01, 0x97, 0xf1, 0xf7, 0x00, 0xc0,
  0x00, 0x00, 0xf3, 0x94, 0x94, 0xe0, 0xf9, 0x12, 0xd7, 0xcf, 0x58, 0xcf,
  0x6d, 0x30, 0x09, 0xf4, 0x55, 0xcf, 0xc7, 0x3e, 0x23, 0xe0, 0xd2, 0x07,
  0x08, 0xf0, 0x50, 0xcf, 0x7e, 0x01, 0x4f, 0xef, 0xe4, 0x1a, 0xf4, 0x0a,
  0xce, 0x01, 0x0e, 0x94, 0x21, 0x01, 0xe7, 0x01, 0x47, 0xcf, 0xf9, 0x99,
  0xfe, 0xcf, 0x92, 0xbd, 0x81, 0xbd, 0xf8, 0x9a, 0x99, 0x27, 0x80, 0xb5,
  0x08, 0x95, 0x26, 0x2f, 0xf9, 0x99, 0xfe, 0xcf, 0x92, 0xbd, 0x81, 0xbd,
  0xf8, 0x9a, 0x01, 0x97, 0x00, 0xb4, 0x02, 0x16, 0x39, 0xf0, 0x1f, 0xba,
  0x20, 0xbd, 0x0f, 0xb6, 0xf8, 0x94, 0xfa, 0x9a, 0xf9, 0x9a, 0x0f, 0xbe,
  0x08, 0x95, 0xf8, 0x94, 0xff, 0xcf
};






/* Pomocna funkcija za citanje tacnog broja bajtova sa timeout-om (za STK500) */
static size_t stk_read_bytes(chardev_t *cdev, uint8_t *dst, size_t count, int timeout_ms)
{
	size_t got = 0;
	int elapsed = 0;
	while (got < count && elapsed < timeout_ms) {
		size_t n = 0;
		if (chardev_read(cdev, dst + got, count - got, &n, chardev_f_none) == EOK && n > 0) {
			got += n;
		} else {
			fibril_usleep(5000);
			elapsed += 5;
		}
	}
	return got;
}

/* Flesovanje binarnog bafera u ATmega328P preko Optiboot STK500v1 protokola */
/* Flesovanje binarnog bafera u ATmega328P preko Optiboot STK500v1 protokola */
static bool uno_flash_binary(const uint8_t *fw_data, size_t fw_size)
{
	service_id_t svc_id;
	char *dev_name = malloc(256);
	if (!dev_name || !uno_find_service(&svc_id, dev_name, 256)) {
		free(dev_name);
		status_display("GRESKA: Arduino UNO nije pronadjen!");
		return false;
	}

	async_sess_t *sess = loc_service_connect(svc_id, INTERFACE_DDF, 0);
	if (!sess) {
		free(dev_name);
		status_display("GRESKA: Neuspela konekcija na UNO servis.");
		return false;
	}

	chardev_t *cdev = NULL;
	if (chardev_open(sess, &cdev) != EOK) {
		async_hangup(sess);
		free(dev_name);
		status_display("GRESKA: Neuspelo otvaranje UNO porta.");
		return false;
	}

	uint8_t *cmd_buf = malloc(16);
	uint8_t *resp_buf = malloc(16);
	uint8_t *full_pkt = malloc(136);
	if (!cmd_buf || !resp_buf || !full_pkt) {
		free(cmd_buf);
		free(resp_buf);
		free(full_pkt);
		chardev_close(cdev);
		async_hangup(sess);
		free(dev_name);
		status_display("GRESKA: Nema memorije.");
		return false;
	}

	/* 1. Saljemo 4-bajtnu escape komandu drajveru za 115200 baud + DTR reset */
	*(cmd_buf + 0) = 0xFF;
	*(cmd_buf + 1) = 0xFE;
	*(cmd_buf + 2) = 0x01;
	*(cmd_buf + 3) = CH340_CMD_BOOTLOADER_MODE;
	size_t wr = 0;
	errno_t rc = chardev_write(cdev, cmd_buf, 4, &wr);
	if (rc != EOK) {
		free(cmd_buf);
		free(resp_buf);
		free(full_pkt);
		chardev_close(cdev);
		async_hangup(sess);
		free(dev_name);
		status_display("GRESKA: Bootloader reset nije uspeo.");
		return false;
	}

	/* 2. Cekamo 250ms da Optiboot zavrsi 3x treptanje posle DTR reseta, pa saljemo JEDAN sync */
	fibril_usleep(250000);

	*(cmd_buf + 0) = 0x30;
	*(cmd_buf + 1) = 0x20;
	*(resp_buf + 0) = 0;
	*(resp_buf + 1) = 0;
	(void) chardev_write(cdev, cmd_buf, 2, &wr);

	bool synced = (stk_read_bytes(cdev, resp_buf, 2, 500) == 2 &&
	    *(resp_buf + 0) == 0x14 && *(resp_buf + 1) == 0x10);

	if (!synced) {
		*(cmd_buf + 0) = 0xFF;
		*(cmd_buf + 1) = 0xFE;
		*(cmd_buf + 2) = 0x01;
		*(cmd_buf + 3) = CH340_CMD_NORMAL_MODE;
		(void) chardev_write(cdev, cmd_buf, 4, &wr);

		free(cmd_buf);
		free(resp_buf);
		free(full_pkt);
		chardev_close(cdev);
		async_hangup(sess);
		free(dev_name);
		status_display("GRESKA: Bootloader ne odgovara (proveri reset vezu).");
		return false;
	}

	/* 2b. Ulazak u mod programiranja (STK_ENTER_PROGMODE: 0x50 0x20 -> 0x14 0x10) */
	*(cmd_buf + 0) = 0x50;
	*(cmd_buf + 1) = 0x20;
	*(resp_buf + 0) = 0;
	*(resp_buf + 1) = 0;
	(void) chardev_write(cdev, cmd_buf, 2, &wr);
	(void) stk_read_bytes(cdev, resp_buf, 2, 200);

	/* 3. Upis stranica po 128 bajtova u jednom neprekidnom paketu od 133 bajta */
	size_t offset = 0;
	bool ok = true;
	while (offset < fw_size) {
		uint16_t word_addr = (uint16_t)(offset / 2);
		*(cmd_buf + 0) = 0x55;
		*(cmd_buf + 1) = (uint8_t)(word_addr & 0xFF);
		*(cmd_buf + 2) = (uint8_t)(word_addr >> 8);
		*(cmd_buf + 3) = 0x20;
		*(resp_buf + 0) = 0;
		*(resp_buf + 1) = 0;

				(void) chardev_write(cdev, cmd_buf, 4, &wr);
		size_t got = stk_read_bytes(cdev, resp_buf, 2, 1500);
		if (got != 2 || *(resp_buf + 0) != 0x14 || *(resp_buf + 1) != 0x10) {
			char *err = malloc(128);
			if (err) {
				snprintf(err, 128, "LOAD_ADDR 0x%zx (got=%zu, 0x%02x 0x%02x)",
				    offset, got, *(resp_buf + 0), *(resp_buf + 1));
				status_display(err);
				free(err);
			}
			ok = false;
			break;
		}


		/* Sklapamo ceo STK_PROG_PAGE paket (4B zaglavlje + 128B podaci + 1B 0x20 = 133B) */
		*(full_pkt + 0) = 0x64;
		*(full_pkt + 1) = 0x00;
		*(full_pkt + 2) = 0x80;
		*(full_pkt + 3) = 0x46;
		memset(full_pkt + 4, 0xFF, 128);
		size_t chunk = fw_size - offset;
		if (chunk > 128)
			chunk = 128;
		memcpy(full_pkt + 4, fw_data + offset, chunk);
		*(full_pkt + 132) = 0x20;

		(void) chardev_write(cdev, full_pkt, 133, &wr);

		*(resp_buf + 0) = 0;
		*(resp_buf + 1) = 0;
		if (stk_read_bytes(cdev, resp_buf, 2, 1000) != 2 ||
		    *(resp_buf + 0) != 0x14 || *(resp_buf + 1) != 0x10) {
			char *err = malloc(128);
			if (err) {
				snprintf(err, 128, "STK500 PROG_PAGE greska na 0x%zx (odgovor: 0x%02x 0x%02x)",
				    offset, *(resp_buf + 0), *(resp_buf + 1));
				status_display(err);
				free(err);
			}
			ok = false;
			break;
		}

		offset += 128;
	}

	/* 4. Izlazak iz bootloadera (0x51 0x20) i povratak CH340 na 9600 baud */
	*(cmd_buf + 0) = 0x51;
	*(cmd_buf + 1) = 0x20;
	(void) chardev_write(cdev, cmd_buf, 2, &wr);
	(void) stk_read_bytes(cdev, resp_buf, 2, 100);

	*(cmd_buf + 0) = 0xFF;
	*(cmd_buf + 1) = 0xFE;
	*(cmd_buf + 2) = 0x01;
	*(cmd_buf + 3) = CH340_CMD_NORMAL_MODE;
	(void) chardev_write(cdev, cmd_buf, 4, &wr);

	free(cmd_buf);
	free(resp_buf);
	free(full_pkt);
	chardev_close(cdev);
	async_hangup(sess);

	if (ok) {
		char *msg = malloc(256);
		if (msg) {
			snprintf(msg, 256, "USPEH! Flesovano %zu bajtova u Arduino UNO (%s)!", fw_size, dev_name);
			status_display(msg);
			free(msg);
		}
	}
	free(dev_name);
	return ok;
}



/* Varijanta 1: Flesovanje ugradjenog EEPROM firmvera */
static void uno_flash_builtin_eeprom(void)
{
	status_display("Flesujem ugradjeni EEPROM firmver u Arduino UNO...");
	(void) gfx_update(ui_window_get_gc(edit.window));
	(void) uno_flash_binary(uno_eeprom_fw, sizeof(uno_eeprom_fw));
}

/* Pomocna funkcija za parsiranje 2 hex cifre */
static int hex_byte(const char *s)
{
	int val = 0;
	for (int i = 0; i < 2; i++) {
		char c = *(s + i);
		val <<= 4;
		if (c >= '0' && c <= '9') val |= (c - '0');
		else if (c >= 'a' && c <= 'f') val |= (c - 'a' + 10);
		else if (c >= 'A' && c <= 'F') val |= (c - 'A' + 10);
		else return -1;
	}
	return val;
}

/* Varijanta 2: Parsiranje Intel .HEX fajla iz editora i flesovanje u UNO */
static void uno_flash_hex_from_editor(void)
{
	spt_t sp, ep;
	pt_get_sof(&sp);
	pt_get_eof(&ep);

	char *hex_text = range_get_str(&sp, &ep);
	if (!hex_text || str_size(hex_text) == 0) {
		free(hex_text);
		status_display("Editor je prazan! Prvo otvori .HEX fajl (Fajl -> Otvori).");
		return;
	}

	uint8_t *fw_buf = malloc(32768);
	if (!fw_buf) {
		free(hex_text);
		status_display("Greska: Nema dovoljno memorije.");
		return;
	}
	memset(fw_buf, 0xFF, 32768);

	size_t max_addr = 0;
	char *p = hex_text;
	bool parse_ok = false;

	while (*p != '\0') {
		if (*p == ':') {
			p++;
			int byte_cnt = hex_byte(p);
			int addr_hi = hex_byte(p + 2);
			int addr_lo = hex_byte(p + 4);
			int rec_type = hex_byte(p + 6);

			if (byte_cnt < 0 || addr_hi < 0 || addr_lo < 0 || rec_type < 0)
				break;

			uint16_t addr = (uint16_t)((addr_hi << 8) | addr_lo);
			if (rec_type == 0x00) {
				for (int i = 0; i < byte_cnt; i++) {
					int b = hex_byte(p + 8 + i * 2);
					if (b >= 0 && (size_t)(addr + i) < 32768) {
						*(fw_buf + addr + i) = (uint8_t)b;
						if ((size_t)(addr + i + 1) > max_addr)
							max_addr = (size_t)(addr + i + 1);
					}
				}
				parse_ok = true;
			} else if (rec_type == 0x01) {
				break;
			}
		}
		while (*p != '\0' && *p != '\n')
			p++;
		if (*p == '\n')
			p++;
	}

	free(hex_text);

	if (!parse_ok || max_addr == 0) {
		free(fw_buf);
		status_display("GRESKA: Tekst u editoru nije validan Intel .HEX fajl!");
		return;
	}

	status_display("Flesujem .HEX program iz editora u Arduino UNO...");
	(void) gfx_update(ui_window_get_gc(edit.window));
	(void) uno_flash_binary(fw_buf, max_addr);
	free(fw_buf);
}




/* Prikaz prozora za Pomoc */
static void help_show_dialog(void)
{
    ui_msg_dialog_params_t params;
    ui_msg_dialog_t *dialog;

    ui_msg_dialog_params_init(&params);
    params.caption = "Pomoc - SrBinOS Arduino UNO";
    params.text =
    "Fajl -> Otvori (Ctrl-O): Ucitava tekstualni fajl sa diska.\n"
    "Fajl -> Sacuvaj (Ctrl-S): Cuva tekst na disk.\n"
    "Fajl -> Izadji (Ctrl-Q): Zatvara aplikaciju.\n"
    "UNO -> Procitaj (Ctrl-R): Cita poruku sa Arduino UNO (9600 baud).\n"
    "UNO -> Upisi (Ctrl-U): Salje tekst iz editora u Arduino UNO.";

    if (ui_msg_dialog_create(edit.ui, &params, &dialog) == EOK) {
        ui_msg_dialog_set_cb(dialog, &help_dialog_cb, NULL);
    }
}

static void help_dialog_bok(ui_msg_dialog_t *dialog, void *arg, unsigned btn)
{
    (void) arg;
    (void) btn;
    ui_msg_dialog_destroy(dialog);
}

static void help_dialog_close(ui_msg_dialog_t *dialog, void *arg)
{
    (void) arg;
    ui_msg_dialog_destroy(dialog);
}

static void key_handle_press(kbd_event_t *ev)
{
    if (((ev->mods & KM_ALT) == 0) &&
        ((ev->mods & KM_SHIFT) == 0) &&
    (ev->mods & KM_CTRL) != 0) {
        key_handle_ctrl(ev);
    } else if (((ev->mods & KM_ALT) == 0) &&
    ((ev->mods & KM_CTRL) == 0) &&
    (ev->mods & KM_SHIFT) != 0) {
        key_handle_shift(ev);
    } else if (((ev->mods & KM_ALT) == 0) &&
    ((ev->mods & KM_CTRL) != 0) &&
    (ev->mods & KM_SHIFT) != 0) {
        key_handle_shift_ctrl(ev);
    } else if ((ev->mods & (KM_CTRL | KM_ALT | KM_SHIFT)) == 0) {
        key_handle_unmod(ev);
    }
}

static void cursor_setvis(bool visible)
{
    gfx_context_t *gc = ui_window_get_gc(edit.window);
    (void) gfx_cursor_set_visible(gc, visible);
}

static void key_handle_unmod(kbd_event_t const *ev)
{
    switch (ev->key) {
    case KC_F1:
        help_show_dialog();
        break;
    case KC_ENTER:
        selection_delete();
        insert_char('\n');
        caret_update();
        break;
    case KC_LEFT:
    case KC_RIGHT:
    case KC_UP:
    case KC_DOWN:
    case KC_HOME:
    case KC_END:
    case KC_PAGE_UP:
    case KC_PAGE_DOWN:
        key_handle_movement(ev->key, false);
        break;
    case KC_BACKSPACE:
        if (selection_active())
            selection_delete();
        else
            delete_char_before();
        caret_update();
        break;
    case KC_DELETE:
        if (selection_active())
            selection_delete();
        else
            delete_char_after();
        caret_update();
        break;
    default:
        if (ev->c >= 32 || ev->c == '\t') {
            selection_delete();
            insert_char(ev->c);
            caret_update();
        }
        break;
    }
}

static void key_handle_shift(kbd_event_t const *ev)
{
    switch (ev->key) {
    case KC_LEFT:
    case KC_RIGHT:
    case KC_UP:
    case KC_DOWN:
    case KC_HOME:
    case KC_END:
    case KC_PAGE_UP:
    case KC_PAGE_DOWN:
        key_handle_movement(ev->key, true);
        break;
    default:
        if (ev->c >= 32 || ev->c == '\t') {
            selection_delete();
            insert_char(ev->c);
            caret_update();
        }
        break;
    }
}

static void key_handle_ctrl(kbd_event_t const *ev)
{
    spt_t pt;
    switch (ev->key) {
    case KC_Q:
        ui_quit(edit.ui);
        break;
    case KC_O:
        file_open();
        break;
    case KC_S:
        if (doc.file_name != NULL)
            file_save(doc.file_name);
        else
            file_save_as();
        break;
    case KC_R:
        uno_read_data();
        break;
    case KC_U:
        uno_write_data();
        break;
	case KC_B:
        uno_flash_builtin_eeprom();
        break;
    case KC_H:
    uno_flash_hex_from_editor();
    break;
    case KC_C:
        selection_copy();
        break;
    case KC_V:
        edit_paste();
        break;
    case KC_X:
        edit_cut();
        break;
    case KC_A:
        selection_sel_all();
        break;
    case KC_RIGHT:
        caret_move_word_right(false);
        break;
    case KC_LEFT:
        caret_move_word_left(false);
        break;
    case KC_HOME:
        pt_get_sof(&pt);
        caret_move(pt, false, true);
        break;
    case KC_END:
        pt_get_eof(&pt);
        caret_move(pt, false, true);
        break;
    default:
        break;
    }
}

static void key_handle_shift_ctrl(kbd_event_t const *ev)
{
    spt_t pt;
    switch (ev->key) {
    case KC_LEFT:
        caret_move_word_left(true);
        break;
    case KC_RIGHT:
        caret_move_word_right(true);
        break;
    case KC_HOME:
        pt_get_sof(&pt);
        caret_move(pt, true, true);
        break;
    case KC_END:
        pt_get_eof(&pt);
        caret_move(pt, true, true);
        break;
    default:
        break;
    }
}

static void pos_handle(pos_event_t *ev)
{
    coord_t bc;
    spt_t pt;
    bool select;

    if (ev->type == POS_PRESS && ev->vpos < (unsigned)pane.rows) {
        bc.row = pane.sh_row + ev->vpos - pane.rect.p0.y;
        bc.column = pane.sh_column + ev->hpos - pane.rect.p0.x;
        sheet_get_cell_pt(doc.sh, &bc, dir_before, &pt);

        select = (pane.keymod & KM_SHIFT) != 0;

        caret_move(pt, select, true);
        pane_update(&pane);
    }
}

static void caret_move(spt_t new_caret_pt, bool select, bool update_ideal_column)
{
    spt_t old_caret_pt, old_sel_pt;
    coord_t c_old, c_new;
    bool had_sel;

    tag_get_pt(&pane.caret_pos, &old_caret_pt);
    tag_get_pt(&pane.sel_start, &old_sel_pt);
    had_sel = !spt_equal(&old_caret_pt, &old_sel_pt);

    sheet_remove_tag(doc.sh, &pane.caret_pos);
    sheet_place_tag(doc.sh, &new_caret_pt, &pane.caret_pos);

    if (select == false) {
        sheet_remove_tag(doc.sh, &pane.sel_start);
        sheet_place_tag(doc.sh, &new_caret_pt, &pane.sel_start);
    }

    spt_get_coord(&new_caret_pt, &c_new);
    if (select) {
        spt_get_coord(&old_caret_pt, &c_old);
        if (c_old.row == c_new.row)
            pane.rflags |= REDRAW_ROW;
        else
            pane.rflags |= REDRAW_TEXT;
    } else if (had_sel == true) {
        pane.rflags |= REDRAW_TEXT;
    }

    if (update_ideal_column)
        pane.ideal_column = c_new.column;

    caret_update();
}

static void key_handle_movement(unsigned int key, bool select)
{
    spt_t pt;
    switch (key) {
    case KC_LEFT:
        caret_move_relative(0, -1, dir_before, select);
        break;
    case KC_RIGHT:
        caret_move_relative(0, 0, dir_after, select);
        break;
    case KC_UP:
        caret_move_relative(-1, 0, dir_before, select);
        break;
    case KC_DOWN:
        caret_move_relative(+1, 0, dir_before, select);
        break;
    case KC_HOME:
        tag_get_pt(&pane.caret_pos, &pt);
        pt_get_sol(&pt, &pt);
        caret_move(pt, select, true);
        break;
    case KC_END:
        tag_get_pt(&pane.caret_pos, &pt);
        pt_get_eol(&pt, &pt);
        caret_move(pt, select, true);
        break;
    case KC_PAGE_UP:
        caret_move_relative(-pane.rows, 0, dir_before, select);
        break;
    case KC_PAGE_DOWN:
        caret_move_relative(+pane.rows, 0, dir_before, select);
        break;
    default:
        break;
    }
}

static errno_t file_new(void)
{
    errno_t rc;
    sheet_t *sh;

    rc = sheet_create(&sh);
    if (rc != EOK)
        return ENOMEM;

    if (doc.sh != NULL)
        sheet_destroy(doc.sh);

    doc.sh = sh;

    spt_t sof;
    pt_get_sof(&sof);
    sheet_place_tag(doc.sh, &sof, &pane.caret_pos);
    pane.ideal_column = 1;
    doc.file_name = NULL;

    sheet_place_tag(doc.sh, &sof, &pane.sel_start);
    pt_get_sof(&sof);
    caret_move(sof, false, true);

    pane_status_display(&pane);
    pane_caret_display(&pane);
    pane_text_display(&pane);
    cursor_setvis(true);

    return EOK;
}

static void file_open(void)
{
    const char *old_fname = (doc.file_name != NULL) ? doc.file_name : "";
    ui_file_dialog_params_t fdparams;
    ui_file_dialog_t *dialog;

    ui_file_dialog_params_init(&fdparams);
    fdparams.caption = "Otvori fajl";
    fdparams.ifname = old_fname;

    if (ui_file_dialog_create(edit.ui, &fdparams, &dialog) == EOK)
        ui_file_dialog_set_cb(dialog, &open_dialog_cb, &edit);
}

static errno_t file_open_file(const char *fname)
{
    errno_t rc;
    sheet_t *sh;
    char *fn;

    rc = sheet_create(&sh);
    if (rc != EOK)
        return ENOMEM;

    fn = str_dup(fname);
    if (fn == NULL) {
        sheet_destroy(sh);
        return ENOMEM;
    }

    if (doc.sh != NULL)
        sheet_destroy(doc.sh);

    doc.sh = sh;

    spt_t sof;
    pt_get_sof(&sof);
    sheet_place_tag(doc.sh, &sof, &pane.caret_pos);
    pane.ideal_column = 1;

    rc = file_insert(fname);
    if (rc != EOK)
        return rc;

    doc.file_name = fn;

    sheet_place_tag(doc.sh, &sof, &pane.sel_start);
    pt_get_sof(&sof);
    caret_move(sof, true, true);

    pane_status_display(&pane);
    pane_caret_display(&pane);
    pane_text_display(&pane);
    cursor_setvis(true);

    return EOK;
}

static errno_t file_save(char const *fname)
{
    spt_t sp, ep;
    errno_t rc;

    status_display("Cuvanje...");
    pt_get_sof(&sp);
    pt_get_eof(&ep);

    rc = file_save_range(fname, &sp, &ep);
    if (rc != EOK)
        status_display("Greska pri cuvanju fajla!");
    else
        status_display("Fajl sacuvan.");

    return rc;
}

static void file_save_as(void)
{
    const char *old_fname = (doc.file_name != NULL) ? doc.file_name : "";
    ui_file_dialog_params_t fdparams;
    ui_file_dialog_t *dialog;

    ui_file_dialog_params_init(&fdparams);
    fdparams.caption = "Sacuvaj fajl";
    fdparams.ifname = old_fname;

    if (ui_file_dialog_create(edit.ui, &fdparams, &dialog) == EOK)
        ui_file_dialog_set_cb(dialog, &save_as_dialog_cb, &edit);
}

static errno_t file_insert(const char *fname)
{
    FILE *f;
    char32_t c;
    char buf[BUF_SIZE];
    int bcnt;
    int n_read;
    size_t off;

    f = fopen(fname, "rt");
    if (f == NULL)
        return EINVAL;

    bcnt = 0;
    while (true) {
        if (bcnt < STR_BOUNDS(1)) {
            n_read = fread(buf + bcnt, 1, BUF_SIZE - bcnt, f);
            bcnt += n_read;
        }

        off = 0;
        c = str_decode(buf, &off, bcnt);
        if (c == '\0')
            break;

        bcnt -= off;
        memmove(buf, buf + off, bcnt);
        insert_char(c);
    }

    fclose(f);
    return EOK;
}

static errno_t file_save_range(char const *fname, spt_t const *spos,
spt_t const *epos)
{
    FILE *f;
    char buf[BUF_SIZE];
    spt_t sp, bep;
    size_t bytes, n_written;

    f = fopen(fname, "wt");
    if (f == NULL)
        return EINVAL;

    sp = *spos;
    do {
        sheet_copy_out(doc.sh, &sp, epos, buf, BUF_SIZE, &bep);
        bytes = str_size(buf);

        n_written = fwrite(buf, 1, bytes, f);
        if (n_written != bytes) {
            fclose(f);
            return EIO;
        }

        sp = bep;
    } while (!spt_equal(&bep, epos));

    if (fclose(f) < 0)
        return EIO;

    return EOK;
}

static char *range_get_str(spt_t const *spos, spt_t const *epos)
{
    char *buf;
    spt_t sp, bep;
    size_t bytes;
    size_t buf_size, bpos;

    buf_size = 1;
    buf = malloc(buf_size);
    if (buf == NULL)
        return NULL;

    bpos = 0;
    sp = *spos;

    while (true) {
        sheet_copy_out(doc.sh, &sp, epos, &buf[bpos], buf_size - bpos,
        &bep);
        bytes = str_size(&buf[bpos]);
        bpos += bytes;
        sp = bep;

        if (spt_equal(&bep, epos))
            break;

        buf_size *= 2;
        char *tmp = realloc(buf, buf_size);
        if (tmp == NULL) {
            free(buf);
            return NULL;
        }
        buf = tmp;
    }

    return buf;
}

static errno_t pane_init(ui_window_t *window, pane_t *pane)
{
    errno_t rc;
    gfx_rect_t arect;

    pane->control = NULL;
    pane->color = NULL;
    pane->sel_color = NULL;

    rc = ui_control_new(&pane_ctl_ops, (void *) pane, &pane->control);
    if (rc != EOK)
        {goto error;}

  	rc = gfx_color_new_rgb_i16(0xffff, 0xffff, 0xffff, &pane->color);
	if (rc != EOK)
		goto error;

	rc = gfx_color_new_rgb_i16(0x0000, 0x0000, 0x0000, &pane->bg_color);
	if (rc != EOK)
		goto error;

	rc = gfx_color_new_rgb_i16(0x2000, 0x5000, 0xa000, &pane->sel_color);
	if (rc != EOK)
		goto error;


    pane->res = ui_window_get_res(window);
    pane->window = window;

    ui_window_get_app_rect(window, &arect);
    int full_w = arect.p1.x - arect.p0.x;
    int full_h = arect.p1.y - arect.p0.y;

    pane->rect.p0.x = arect.p0.x;
    pane->rect.p0.y = arect.p0.y + 20;
    pane->rect.p1.x = pane->rect.p0.x + (full_w / 2);
    pane->rect.p1.y = pane->rect.p0.y + (full_h / 2);

    pane->columns = (pane->rect.p1.x - pane->rect.p0.x) / 8;
    pane->rows = (pane->rect.p1.y - pane->rect.p0.y) / 16;

    return EOK;
error:
    if (pane->control != NULL) {
        ui_control_delete(pane->control);
        pane->control = NULL;
    }
    if (pane->color != NULL) {
        gfx_color_delete(pane->color);
        pane->color = NULL;
    }
    return rc;
}

static void pane_fini(pane_t *pane)
{
    gfx_color_delete(pane->color);
    pane->color = NULL;
    gfx_color_delete(pane->sel_color);
    pane->sel_color = NULL;
    ui_control_delete(pane->control);
    pane->control = NULL;
}

static ui_control_t *pane_ctl(pane_t *pane)
{
    return pane->control;
}

static errno_t pane_update(pane_t *pane)
{
    errno_t rc;

    if (pane->rflags & REDRAW_TEXT) {
        rc = pane_text_display(pane);
        if (rc != EOK)
            return rc;
    }

    if (pane->rflags & REDRAW_ROW)
        pane_row_display();

    if (pane->rflags & REDRAW_STATUS)
        pane_status_display(pane);

    if (pane->rflags & REDRAW_CARET)
        pane_caret_display(pane);

    pane->rflags &= ~(REDRAW_TEXT | REDRAW_ROW | REDRAW_STATUS |
    REDRAW_CARET);
    return EOK;
}

static errno_t pane_text_display(pane_t *pane)
{
	gfx_rect_t rect;
	gfx_context_t *gc;
	errno_t rc;
	int sh_rows, rows;

	sheet_get_num_rows(doc.sh, &sh_rows);
	rows = min(sh_rows - pane->sh_row + 1, pane->rows);

	rc = pane_row_range_display(pane, 0, rows);
	if (rc != EOK)
		return rc;

	gc = ui_window_get_gc(pane->window);
	rc = gfx_set_color(gc, pane->bg_color);
	if (rc != EOK)
		return rc;

	rect.p0.x = pane->rect.p0.x;
	rect.p0.y = pane->rect.p0.y + rows * 16;
	rect.p1.x = pane->rect.p1.x;
	rect.p1.y = pane->rect.p1.y;

	rc = gfx_fill_rect(gc, &rect);
	if (rc != EOK)
		return rc;

	pane->rflags &= ~REDRAW_ROW;
	return EOK;
}

static void pane_row_display(void)
{
    spt_t caret_pt;
    coord_t coord;
    int ridx;

    tag_get_pt(&pane.caret_pos, &caret_pt);
    spt_get_coord(&caret_pt, &coord);

    ridx = coord.row - pane.sh_row;
    (void) pane_row_range_display(&pane, ridx, ridx + 1);
    pane.rflags |= (REDRAW_STATUS | REDRAW_CARET);
}

static errno_t pane_row_range_display(pane_t *pane, int r0, int r1)
{
	int i, fill;
	spt_t rb, re, dep, pt;
	coord_t rbc, rec;
	char row_buf[ROW_BUF_SIZE];
	char cbuf[STR_BOUNDS(1) + 1];
	char32_t c;
	size_t pos, size;
	size_t cpos;
	int s_column;
	coord_t csel_start, csel_end, ctmp;
	gfx_font_t *font;
	gfx_context_t *gc;
	gfx_text_fmt_t fmt;
	gfx_coord2_t tpos;
	gfx_rect_t rect;
	errno_t rc;

	font = ui_resource_get_font(edit.ui_res);
	gc = ui_window_get_gc(edit.window);

	gfx_text_fmt_init(&fmt);
	fmt.font = font;
	fmt.color = pane->color;

	tag_get_pt(&pane->sel_start, &pt);
	spt_get_coord(&pt, &csel_start);

	tag_get_pt(&pane->caret_pos, &pt);
	spt_get_coord(&pt, &csel_end);

	if (coord_cmp(&csel_start, &csel_end) > 0) {
		ctmp = csel_start;
		csel_start = csel_end;
		csel_end = ctmp;
	}

	for (i = r0; i < r1; ++i) {
		int py0 = pane->rect.p0.y + i * 16;
		int py1 = py0 + 16;
		if (py1 > pane->rect.p1.y)
			break;

		/* Crna pozadina celog reda */
		(void) gfx_set_color(gc, pane->bg_color);
		rect.p0.x = pane->rect.p0.x;
		rect.p0.y = py0;
		rect.p1.x = pane->rect.p1.x;
		rect.p1.y = py1;
		(void) gfx_fill_rect(gc, &rect);

		tpos.x = pane->rect.p0.x + 2;
		tpos.y = py0;

		rbc.row = pane->sh_row + i;
		rbc.column = pane->sh_column;
		sheet_get_cell_pt(doc.sh, &rbc, dir_before, &rb);

		rec.row = pane->sh_row + i;
		rec.column = pane->sh_column + pane->columns;
		sheet_get_cell_pt(doc.sh, &rec, dir_before, &re);

		sheet_copy_out(doc.sh, &rb, &re, row_buf, ROW_BUF_SIZE, &dep);

		size = str_size(row_buf);
		pos = 0;
		s_column = pane->sh_column;
		while (pos < size) {
			bool selected = (coord_cmp(&csel_start, &rbc) <= 0 &&
			    coord_cmp(&rbc, &csel_end) < 0);
			if ((csel_start.row == rbc.row) && (s_column >= csel_start.column) &&
			    (csel_end.row > rbc.row || s_column < csel_end.column))
				selected = true;

			c = str_decode(row_buf, &pos, size);
			if (c != '\t') {
				cpos = 0;
				rc = chr_encode(c, cbuf, &cpos, sizeof(cbuf));
				if (rc != EOK)
					return rc;
				cbuf[cpos] = '\0';

				gfx_coord_t cw = gfx_text_width(font, cbuf);
				if (cw <= 0)
					cw = 8;

				if (selected) {
					(void) gfx_set_color(gc, pane->sel_color);
					rect.p0.x = tpos.x;
					rect.p0.y = py0;
					rect.p1.x = tpos.x + cw;
					rect.p1.y = py1;
					(void) gfx_fill_rect(gc, &rect);
				}

				fmt.color = pane->color;
				rc = gfx_puttext(&tpos, &fmt, cbuf);
				if (rc != EOK)
					return rc;

				s_column += 1;
				tpos.x += cw;
			} else {
				fill = 1 + ALIGN_UP(s_column, TAB_WIDTH) - s_column;
				s_column += fill;
				tpos.x += fill * 8;
			}
		}
	}

	return EOK;
}


static void pane_status_display(pane_t *pane)
{
    spt_t caret_pt;
    coord_t coord;
    int last_row;
    char *fname;
    char *p;
    char *text;
    size_t n;
    size_t nextra;
    size_t fnw;

    tag_get_pt(&pane->caret_pos, &caret_pt);
    spt_get_coord(&caret_pt, &coord);
    sheet_get_num_rows(doc.sh, &last_row);

    if (doc.file_name != NULL) {
        p = str_rchr(doc.file_name, '/');
        if (p != NULL)
            fname = str_dup(p + 1);
        else
            fname = str_dup(doc.file_name);
    } else {
        fname = str_dup("");
    }

    if (fname == NULL)
        return;

    while (true) {
        int rc = asprintf(&text, "%d,%d (%d): '%s' | Ctrl-R Procitaj | Ctrl-U Upisi | F1 Pomoc",
        coord.row, coord.column, last_row, fname);
        if (rc < 0) {
            n = 0;
            goto finish;
        }

        n = str_width(text);
        if ((int)n <= pane->columns - 2)
            break;

        nextra = n - (pane->columns - 2);
        fnw = str_width(fname);

        if (nextra > fnw - 2) {
            text[0] = '\0';
            goto finish;
        }

        if (fnw >= nextra + 2) {
            p = fname + str_lsize(fname, fnw - nextra - 2);
        } else {
            p = fname;
        }

        p[0] = p[1] = '.';
        p[2] = '\0';
        free(text);
    }

finish:
    (void) ui_label_set_text(edit.status, text);
    (void) ui_label_paint(edit.status);
    free(text);
    free(fname);
}

static void pane_caret_display(pane_t *pane)
{
	spt_t caret_pt, rb, dep;
	coord_t coord, rbc;
	gfx_coord2_t pos;
	gfx_context_t *gc;
	gfx_font_t *font;
	char row_buf[ROW_BUF_SIZE];

	tag_get_pt(&pane->caret_pos, &caret_pt);
	spt_get_coord(&caret_pt, &coord);

	font = ui_resource_get_font(edit.ui_res);
	gc = ui_window_get_gc(edit.window);

	/* Izracunavamo tacnu sirinu teksta od pocetka reda do kursora u pikselima */
	rbc.row = coord.row;
	rbc.column = pane->sh_column;
	sheet_get_cell_pt(doc.sh, &rbc, dir_before, &rb);
	sheet_copy_out(doc.sh, &rb, &caret_pt, row_buf, ROW_BUF_SIZE, &dep);

	gfx_coord_t text_w = gfx_text_width(font, row_buf);

	pos.x = pane->rect.p0.x + 2 + text_w;
	pos.y = pane->rect.p0.y + (coord.row - pane->sh_row) * 16;

	(void) gfx_cursor_set_pos(gc, &pos);

	if (pos.x >= pane->rect.p0.x && pos.x + 2 <= pane->rect.p1.x &&
	    pos.y >= pane->rect.p0.y && pos.y + 15 <= pane->rect.p1.y) {
		gfx_rect_t crect;
		crect.p0.x = pos.x;
		crect.p0.y = pos.y + 1;
		crect.p1.x = pos.x + 2;
		crect.p1.y = pos.y + 15;
		(void) gfx_set_color(gc, pane->color);
		(void) gfx_fill_rect(gc, &crect);
	}
}



static void pane_ctl_destroy(void *arg)
{
    pane_fini((pane_t *)arg);
}

static errno_t pane_ctl_paint(void *arg)
{
    pane_t *pane = (pane_t *)arg;
    gfx_context_t *gc = ui_window_get_gc(pane->window);
    errno_t rc;

    rc = pane_text_display(pane);
    if (rc != EOK)
        return rc;

    return gfx_update(gc);
}

static ui_evclaim_t pane_ctl_pos_event(void *arg, pos_event_t *event)
{
    gfx_coord2_t pos;
    (void) arg;

    pos.x = event->hpos;
    pos.y = event->vpos;

    if (!gfx_pix_inside_rect(&pos, &pane.rect))
        return ui_unclaimed;

    pos_handle(event);
    (void) gfx_update(ui_window_get_gc(edit.window));
    return ui_claimed;
}

static void insert_char(char32_t c)
{
    spt_t pt;
    char cbuf[STR_BOUNDS(1) + 1];
    size_t offs;

    tag_get_pt(&pane.caret_pos, &pt);

    offs = 0;
    chr_encode(c, cbuf, &offs, STR_BOUNDS(1) + 1);
    cbuf[offs] = '\0';

    (void) sheet_insert(doc.sh, &pt, dir_before, cbuf);

    pane.rflags |= REDRAW_ROW;
    if (c == '\n')
        pane.rflags |= REDRAW_TEXT;
}

static void delete_char_before(void)
{
    spt_t sp, ep;
    coord_t coord;

    tag_get_pt(&pane.caret_pos, &ep);
    spt_get_coord(&ep, &coord);

    coord.column -= 1;
    sheet_get_cell_pt(doc.sh, &coord, dir_before, &sp);

    (void) sheet_delete(doc.sh, &sp, &ep);

    pane.rflags |= REDRAW_ROW;
    if (coord.column < 1)
        pane.rflags |= REDRAW_TEXT;
}

static void delete_char_after(void)
{
    spt_t sp, ep;
    coord_t sc, ec;

    tag_get_pt(&pane.caret_pos, &sp);
    spt_get_coord(&sp, &sc);

    sheet_get_cell_pt(doc.sh, &sc, dir_after, &ep);
    spt_get_coord(&ep, &ec);

    (void) sheet_delete(doc.sh, &sp, &ep);

    pane.rflags |= REDRAW_ROW;
    if (ec.row != sc.row)
        pane.rflags |= REDRAW_TEXT;
}

static void caret_update(void)
{
    spt_t pt;
    coord_t coord;

    tag_get_pt(&pane.caret_pos, &pt);
    spt_get_coord(&pt, &coord);

    if (coord.row < pane.sh_row) {
        pane.sh_row = coord.row;
        pane.rflags |= REDRAW_TEXT;
    }
    if (coord.row > pane.sh_row + pane.rows - 1) {
        pane.sh_row = coord.row - pane.rows + 1;
        pane.rflags |= REDRAW_TEXT;
    }
    if (coord.column < pane.sh_column) {
        pane.sh_column = coord.column;
        pane.rflags |= REDRAW_TEXT;
    }
    if (coord.column > pane.sh_column + pane.columns - 1) {
        pane.sh_column = coord.column - pane.columns + 1;
        pane.rflags |= REDRAW_TEXT;
    }

    pane.rflags |= (REDRAW_CARET | REDRAW_STATUS);
}

static void caret_move_relative(int drow, int dcolumn, enum dir_spec align_dir,
bool select)
{
    spt_t pt;
    coord_t coord;
    int num_rows;
    bool pure_vertical;

    tag_get_pt(&pane.caret_pos, &pt);
    spt_get_coord(&pt, &coord);
    coord.row += drow;
    coord.column += dcolumn;

    if (drow < 0 && coord.row < 1)
        coord.row = 1;
    if (dcolumn < 0 && coord.column < 1) {
        if (coord.row < 2)
            coord.column = 1;
        else {
            coord.row--;
            sheet_get_row_width(doc.sh, coord.row, &coord.column);
        }
    }
    if (drow > 0) {
        sheet_get_num_rows(doc.sh, &num_rows);
        if (coord.row > num_rows)
            coord.row = num_rows;
    }

    pure_vertical = (dcolumn == 0 && align_dir == dir_before);
    if (pure_vertical)
        coord.column = pane.ideal_column;

    sheet_get_cell_pt(doc.sh, &coord, align_dir, &pt);
    caret_move(pt, select, !pure_vertical);
}

static spt_t pt_find_word_left(spt_t spt)
{
    do {
        spt_prev_char(spt, &spt);
    } while (!pt_is_word_beginning(&spt));
    return spt;
}

static spt_t pt_find_word_right(spt_t spt)
{
    do {
        spt_next_char(spt, &spt);
    } while (!pt_is_word_beginning(&spt));
    return spt;
}

static void caret_move_word_left(bool select)
{
    spt_t pt;
    tag_get_pt(&pane.caret_pos, &pt);
    caret_move(pt_find_word_left(pt), select, true);
}

static void caret_move_word_right(bool select)
{
    spt_t pt;
    tag_get_pt(&pane.caret_pos, &pt);
    caret_move(pt_find_word_right(pt), select, true);
}

static bool selection_active(void)
{
    return (tag_cmp(&pane.caret_pos, &pane.sel_start) != 0);
}

static void selection_get_points(spt_t *pa, spt_t *pb)
{
    spt_t pt;

    tag_get_pt(&pane.sel_start, pa);
    tag_get_pt(&pane.caret_pos, pb);

    if (spt_cmp(pa, pb) > 0) {
        pt = *pa;
        *pa = *pb;
        *pb = pt;
    }
}

static void selection_delete(void)
{
    spt_t pa, pb;
    coord_t ca, cb;
    int rel;

    tag_get_pt(&pane.sel_start, &pa);
    tag_get_pt(&pane.caret_pos, &pb);
    spt_get_coord(&pa, &ca);
    spt_get_coord(&pb, &cb);
    rel = coord_cmp(&ca, &cb);

    if (rel == 0)
        return;

    if (rel < 0)
        sheet_delete(doc.sh, &pa, &pb);
    else
        sheet_delete(doc.sh, &pb, &pa);

    if (ca.row == cb.row)
        pane.rflags |= REDRAW_ROW;
    else
        pane.rflags |= REDRAW_TEXT;
}

static void selection_sel_all(void)
{
    spt_t spt, ept;
    pt_get_sof(&spt);
    pt_get_eof(&ept);
    selection_sel_range(spt, ept);
}

static void selection_sel_range(spt_t pa, spt_t pb)
{
    sheet_remove_tag(doc.sh, &pane.sel_start);
    sheet_place_tag(doc.sh, &pa, &pane.sel_start);
    sheet_remove_tag(doc.sh, &pane.caret_pos);
    sheet_place_tag(doc.sh, &pb, &pane.caret_pos);

    pane.rflags |= REDRAW_TEXT;
    caret_update();
}

static void selection_copy(void)
{
    spt_t pa, pb;
    char *str;

    selection_get_points(&pa, &pb);
    str = range_get_str(&pa, &pb);
    if (str == NULL || clipboard_put_str(str) != EOK) {
        status_display("Neuspelo kopiranje u klipboard!");
    }
    free(str);
}

static void edit_paste(void)
{
    selection_delete();
    insert_clipboard_data();
    pane.rflags |= (REDRAW_TEXT | REDRAW_CARET);
    pane_update(&pane);
}

static void edit_cut(void)
{
    selection_copy();
    selection_delete();
    pane.rflags |= (REDRAW_TEXT | REDRAW_CARET);
    pane_update(&pane);
}

static void insert_clipboard_data(void)
{
    char *str;
    size_t off = 0;
    char32_t c;

    if (clipboard_get_str(&str) != EOK || str == NULL)
        return;

    while (true) {
        c = str_decode(str, &off, STR_NO_LIMIT);
        if (c == '\0')
            break;
        insert_char(c);
    }
    free(str);
}

static void pt_get_sof(spt_t *pt)
{
    coord_t coord = { .row = 1, .column = 1 };
    sheet_get_cell_pt(doc.sh, &coord, dir_before, pt);
}

static void pt_get_eof(spt_t *pt)
{
    coord_t coord;
    int num_rows;

    sheet_get_num_rows(doc.sh, &num_rows);
    coord.row = num_rows + 1;
    coord.column = 1;
    sheet_get_cell_pt(doc.sh, &coord, dir_after, pt);
}

static void pt_get_sol(spt_t *cpt, spt_t *spt)
{
    coord_t coord;
    spt_get_coord(cpt, &coord);
    coord.column = 1;
    sheet_get_cell_pt(doc.sh, &coord, dir_before, spt);
}

static void pt_get_eol(spt_t *cpt, spt_t *ept)
{
    coord_t coord;
    int row_width;
    spt_get_coord(cpt, &coord);
    sheet_get_row_width(doc.sh, coord.row, &row_width);
    coord.column = row_width - 1;
    sheet_get_cell_pt(doc.sh, &coord, dir_after, ept);
}

static bool pt_is_word_beginning(spt_t *pt)
{
    spt_t lp, sfp, efp, slp, elp;
    coord_t coord;

    pt_get_sof(&sfp);
    pt_get_eof(&efp);
    pt_get_sol(pt, &slp);
    pt_get_eol(pt, &elp);

    if ((spt_cmp(&sfp, pt) == 0) || (spt_cmp(&efp, pt) == 0) ||
        (spt_cmp(&slp, pt) == 0) || (spt_cmp(&elp, pt) == 0))
    return true;

    if (pt_is_delimiter(pt))
        return false;

    spt_get_coord(pt, &coord);
    coord.column -= 1;
    sheet_get_cell_pt(doc.sh, &coord, dir_before, &lp);

    return pt_is_delimiter(&lp) ||
    (pt_is_punctuation(pt) && !pt_is_punctuation(&lp)) ||
    (pt_is_punctuation(&lp) && !pt_is_punctuation(pt));
}

static char32_t get_first_wchar(const char *str)
{
    size_t offset = 0;
    return str_decode(str, &offset, str_size(str));
}

static bool pt_is_delimiter(spt_t *pt)
{
    spt_t rp;
    coord_t coord;
    char *ch = NULL;

    spt_get_coord(pt, &coord);
    coord.column += 1;
    sheet_get_cell_pt(doc.sh, &coord, dir_after, &rp);

    ch = range_get_str(pt, &rp);
    if (ch == NULL)
        return false;

    char32_t first_char = get_first_wchar(ch);
    free(ch);
    switch (first_char) {
    case ' ':
    case '\t':
    case '\n':
        return true;
    default:
        return false;
    }
}

static bool pt_is_punctuation(spt_t *pt)
{
    spt_t rp;
    coord_t coord;
    char *ch = NULL;

    spt_get_coord(pt, &coord);
    coord.column += 1;
    sheet_get_cell_pt(doc.sh, &coord, dir_after, &rp);

    ch = range_get_str(pt, &rp);
    if (ch == NULL)
        return false;

    char32_t first_char = get_first_wchar(ch);
    free(ch);
    switch (first_char) {
    case ',':
    case '.':
    case ';':
    case ':':
    case '/':
    case '?':
    case '\\':
    case '|':
    case '_':
    case '+':
    case '-':
    case '*':
    case '=':
    case '<':
    case '>':
        return true;
    default:
        return false;
    }
}

static int tag_cmp(tag_t const *a, tag_t const *b)
{
    spt_t pa, pb;
    tag_get_pt(a, &pa);
    tag_get_pt(b, &pb);
    return spt_cmp(&pa, &pb);
}

static int spt_cmp(spt_t const *a, spt_t const *b)
{
    coord_t ca, cb;
    spt_get_coord(a, &ca);
    spt_get_coord(b, &cb);
    return coord_cmp(&ca, &cb);
}

static int coord_cmp(coord_t const *a, coord_t const *b)
{
    if (a->row - b->row != 0)
        return a->row - b->row;
    return a->column - b->column;
}

static void status_display(char const *str)
{
    (void) ui_label_set_text(edit.status, str);
    (void) ui_label_paint(edit.status);
}

static void edit_wnd_close(ui_window_t *window, void *arg)
{
    edit_t *edit = (edit_t *) arg;
    (void) window;
    ui_quit(edit->ui);
}

static void edit_wnd_focus(ui_window_t *window, void *arg, unsigned focus)
{
    (void) window;
    (void) arg;
    (void) focus;
    pane_caret_display(&pane);
    cursor_setvis(true);
}

static void edit_wnd_kbd_event(ui_window_t *window, void *arg,
kbd_event_t *event)
{
    (void) arg;
    pane.keymod = event->mods;

    if (ui_window_def_kbd(window, event) == ui_claimed)
        return;

    if (event->type == KEY_PRESS) {
        key_handle_press(event);
        (void) pane_update(&pane);
        (void) gfx_update(ui_window_get_gc(window));
    } else if (event->type == KEY_RELEASE) {
        pane.keymod = 0;
    }
}


static void edit_wnd_unfocus(ui_window_t *window, void *arg, unsigned focus)
{
    (void) window;
    (void) arg;
    (void) focus;
    cursor_setvis(false);
}

static void edit_menubar_activate(ui_menu_bar_t *mbar, void *arg)
{
    (void) mbar;
    (void) arg;
    cursor_setvis(false);
}

static void edit_menubar_deactivate(ui_menu_bar_t *mbar, void *arg)
{
    (void) mbar;
    (void) arg;
    pane_caret_display(&pane);
    cursor_setvis(true);
}


static void open_dialog_bok(ui_file_dialog_t *dialog, void *arg,
const char *fname)
{
    edit_t *edit = (edit_t *)arg;
    char *cname;
    errno_t rc;

    ui_file_dialog_destroy(dialog);

    cname = str_dup(fname);
    if (cname == NULL)
        return;

    rc = file_open_file(fname);
    if (rc != EOK) {
        free(cname);
        return;
    }

    if (doc.file_name != NULL)
        free(doc.file_name);
    doc.file_name = cname;

    pane.rflags |= (REDRAW_TEXT | REDRAW_CARET | REDRAW_STATUS);
    (void) pane_update(&pane);
    pane_caret_display(&pane);
    cursor_setvis(true);
    (void) gfx_update(ui_window_get_gc(edit->window));
}


static void open_dialog_bcancel(ui_file_dialog_t *dialog, void *arg)
{
    (void) arg;
    ui_file_dialog_destroy(dialog);
}

static void open_dialog_close(ui_file_dialog_t *dialog, void *arg)
{
    (void) arg;
    ui_file_dialog_destroy(dialog);
}

static void save_as_dialog_bok(ui_file_dialog_t *dialog, void *arg,
const char *fname)
{
    (void) arg;
    char *cname;
    errno_t rc;

    ui_file_dialog_destroy(dialog);

    cname = str_dup(fname);
    if (cname == NULL)
        return;

    rc = file_save(fname);
    if (rc != EOK) {
        free(cname);
        return;
    }

    if (doc.file_name != NULL)
        free(doc.file_name);
    doc.file_name = cname;
}

static void save_as_dialog_bcancel(ui_file_dialog_t *dialog, void *arg)
{
    (void) arg;
    ui_file_dialog_destroy(dialog);
}

static void save_as_dialog_close(ui_file_dialog_t *dialog, void *arg)
{
    (void) arg;
    ui_file_dialog_destroy(dialog);
}


