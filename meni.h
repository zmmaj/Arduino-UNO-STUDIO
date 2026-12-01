#ifndef UNO_MENI_H
#define UNO_MENI_H

#include <errno.h>
#include <gfx/coord.h>
#include <ui/fixed.h>
#include <ui/menubar.h>
#include <ui/ui.h>
#include <ui/window.h>

typedef struct {
	void (*on_file_open)(void);
	void (*on_file_save)(void);
	void (*on_file_exit)(void);
	void (*on_uno_read)(void);
	void (*on_uno_write)(void);
	void (*on_uno_flash_ee)(void);
	void (*on_uno_flash_hex)(void);
	void (*on_help_about)(void);
} uno_meni_cb_t;

extern errno_t uno_meni_create(ui_t *ui, ui_window_t *window, ui_fixed_t *fixed,
    gfx_rect_t *rect, ui_menu_bar_cb_t *bar_cb, void *bar_arg,
    const uno_meni_cb_t *cb, ui_menu_bar_t **out_mbar);


#endif
