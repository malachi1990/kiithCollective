#ifndef ___EDITORUI_H
#define ___EDITORUI_H

#include <SDL.h>
#include "Types.h"

/* Immediate-mode overlay + input glue for the in-engine editor (Editor.c holds the logic). */
void editorUiStartup(bool32 activateNow);
void editorUiOpenShipEditor(void);
bool32 editorUiHandleEvent(const SDL_Event *event);   /* TRUE if the event was consumed */
void editorUiRender(void);                            /* call just before the buffer swap */
void editorUiToggle(void);
bool32 editorUiIsSessionActive(void);
void editorUiOpenMainMenu(void);

#endif
