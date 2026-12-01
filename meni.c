#include <ui/menu.h>
#include <ui/menudd.h>
#include <ui/menuentry.h>

#include "meni.h"

static uno_meni_cb_t m_cb;

static void cb_file_open(ui_menu_entry_t *e, void *arg)
{
	(void) e; (void) arg;
	if (m_cb.on_file_open) m_cb.on_file_open();
}

static void cb_file_save(ui_menu_entry_t *e, void *arg)
{
	(void) e; (void) arg;
	if (m_cb.on_file_save) m_cb.on_file_save();
}

static void cb_file_exit(ui_menu_entry_t *e, void *arg)
{
	(void) e; (void) arg;
	if (m_cb.on_file_exit) m_cb.on_file_exit();
}

static void cb_uno_read(ui_menu_entry_t *e, void *arg)
{
	(void) e; (void) arg;
	if (m_cb.on_uno_read) m_cb.on_uno_read();
}

static void cb_uno_write(ui_menu_entry_t *e, void *arg)
{
	(void) e; (void) arg;
	if (m_cb.on_uno_write) m_cb.on_uno_write();
}

static void cb_uno_flash_ee(ui_menu_entry_t *e, void *arg)
{
	(void) e; (void) arg;
	if (m_cb.on_uno_flash_ee) m_cb.on_uno_flash_ee();
}

static void cb_uno_flash_hex(ui_menu_entry_t *e, void *arg)
{
	(void) e; (void) arg;
	if (m_cb.on_uno_flash_hex) m_cb.on_uno_flash_hex();
}

static void cb_help_about(ui_menu_entry_t *e, void *arg)
{
	(void) e; (void) arg;
	if (m_cb.on_help_about) m_cb.on_help_about();
}

errno_t uno_meni_create(ui_t *ui, ui_window_t *window, ui_fixed_t *fixed,
    gfx_rect_t *rect, ui_menu_bar_cb_t *bar_cb, void *bar_arg,
    const uno_meni_cb_t *cb, ui_menu_bar_t **out_mbar)
{
	errno_t rc;
	ui_menu_bar_t *mbar = NULL;
	ui_menu_t *mfile = NULL, *muno = NULL, *mhelp = NULL;
	ui_menu_entry_t *entry = NULL;

	m_cb = *cb;

	rc = ui_menu_bar_create(ui, window, &mbar);
	if (rc != EOK)
		return rc;

	ui_menu_bar_set_cb(mbar, bar_cb, bar_arg);

	/* 1. Meni: Fajl */
	rc = ui_menu_dd_create(mbar, "~F~ajl", NULL, &mfile);
	if (rc != EOK) return rc;

	rc = ui_menu_entry_create(mfile, "~O~tvori", "Ctrl-O", &entry);
	if (rc != EOK) return rc;
	ui_menu_entry_set_cb(entry, cb_file_open, NULL);

	rc = ui_menu_entry_create(mfile, "~S~acuvaj", "Ctrl-S", &entry);
	if (rc != EOK) return rc;
	ui_menu_entry_set_cb(entry, cb_file_save, NULL);

	rc = ui_menu_entry_sep_create(mfile, &entry);
	if (rc != EOK) return rc;

	rc = ui_menu_entry_create(mfile, "I~z~adji", "Ctrl-Q", &entry);
	if (rc != EOK) return rc;
	ui_menu_entry_set_cb(entry, cb_file_exit, NULL);

	/* 2. Meni: UNO */
	rc = ui_menu_dd_create(mbar, "~U~NO", NULL, &muno);
	if (rc != EOK) return rc;

	rc = ui_menu_entry_create(muno, "~P~rocitaj", "Ctrl-R", &entry);
	if (rc != EOK) return rc;
	ui_menu_entry_set_cb(entry, cb_uno_read, NULL);

	rc = ui_menu_entry_create(muno, "~U~pisi", "Ctrl-U", &entry);
	if (rc != EOK) return rc;
	ui_menu_entry_set_cb(entry, cb_uno_write, NULL);

	rc = ui_menu_entry_sep_create(muno, &entry);
	if (rc != EOK) return rc;

	rc = ui_menu_entry_create(muno, "~F~lesuj EEPROM firmver", "Ctrl-B", &entry);
	if (rc != EOK) return rc;
	ui_menu_entry_set_cb(entry, cb_uno_flash_ee, NULL);

	rc = ui_menu_entry_create(muno, "Flesuj .~H~EX iz editora", "Ctrl-H", &entry);
	if (rc != EOK) return rc;
	ui_menu_entry_set_cb(entry, cb_uno_flash_hex, NULL);

	/* 3. Meni: Pomoc */
	rc = ui_menu_dd_create(mbar, "~P~omoc", NULL, &mhelp);
	if (rc != EOK) return rc;

	rc = ui_menu_entry_create(mhelp, "~U~putstvo", "F1", &entry);
	if (rc != EOK) return rc;
	ui_menu_entry_set_cb(entry, cb_help_about, NULL);

	ui_menu_bar_set_rect(mbar, rect);
	rc = ui_fixed_add(fixed, ui_menu_bar_ctl(mbar));
	if (rc != EOK)
		return rc;

	*out_mbar = mbar;
	return EOK;
}

