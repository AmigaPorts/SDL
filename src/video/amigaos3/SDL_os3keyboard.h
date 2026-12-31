#ifndef SDL_os3keyboard_h_
#define SDL_os3keyboard_h_

#define OS3_INPUT_CHARS 8

typedef struct OS3_KeyText {
    UBYTE NumChars;
    UBYTE Chars[OS3_INPUT_CHARS];
} OS3_KeyText;

extern struct Library *OS3_KeymapBase;
extern void OS3_InitInput(void);
extern void OS3_QuitInput(void);
extern void OS3_InitKeyboard(void);

#endif /* SDL_os3keyboard_h_ */
