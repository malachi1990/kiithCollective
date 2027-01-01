#ifndef ___HWFILEDIALOG_H
#define ___HWFILEDIALOG_H

#include "Types.h"

/*
 * HWFileDialog: In-game, mouse-driven, Homeworld-styled modal file selector
 * built on FEFlow + UIControls (ListWindow, Button, UserRegion).
 */

#define HWFD_SCREEN_NAME    "HW_File_Selector"
#define HWFD_PATH_MAX       512
#define HWFD_NAME_MAX       256
#define HWFD_MAX_ENTRIES    512

typedef void (*HWFileDialogSelectCB)(const char *selectedPath);

/* Open the modal HW-styled file selector.
 *  - startDir: initial directory (NULL/empty defaults to ~/homeworld-maps or .)
 *  - extensions: comma-separated list of allowed lowercase suffixes, e.g. ".hwmap,.level"
 *  - onSelect: invoked with the full selected file path when the user clicks IMPORT
 *              or double-clicks a matching file.
 */
void hwFileDialogOpen(const char *startDir,
                      const char *extensions,
                      HWFileDialogSelectCB onSelect);

/* Close the file selector if open. */
void hwFileDialogClose(void);

/* Returns TRUE while the modal file selector is currently open. */
bool32 hwFileDialogIsOpen(void);

#endif
