#include "logo.h"

#include "console.h"

/*
 * Tinker, the TinkerOS mascot. This is the same ASCII art that fastfetch
 * shows on the host; it is part of the system identity, not a vendor logo.
 */
static const char *const logo_lines[] = {
    "                                            ",
    "                                            ",
    "                      __                    ",
    "   _           __    a@P                    ",
    "  g@@5=y      a@@@@ yg@@_ yyyyy             ",
    " g@A@y Qg_yy_y@@F Bg@~~~@y@~@@@L            ",
    "4@@@@@L5@A@@@@@    7@yyg@F~ ^@@@            ",
    " 4@@@Ey@~           u@@W@,    ~@@___        ",
    "  \"~~~~           yy_0y@E~     R@@@@@gmPHg_ ",
    "               _a@@@@@@@@@y       `@@@@@@@@P",
    "               4@@@@@@@@@@@@       @@@@@@@@@",
    "            _y@@@@@@@@@@@@@@yy     ~@@@@@@F ",
    "           u@@@@F~@@@@@@@@@@@@      \"PFTF\"  ",
    "           a@M~    @@@@@E@@@@@              ",
    "           ``     g@@@@@\"R@@@               ",
    "                 a@@@@@@@L   `              ",
    "                 a@@- `@@g                  ",
    "                 `@@   ~@@                  ",
    "                u@@F   a@@M                 ",
    "                        `                   ",
    "                                            ",
    "                                            ",
};

void logo_draw(void) {
    for (unsigned int i = 0; i < sizeof(logo_lines) / sizeof(logo_lines[0]); i++) {
        kprintf("%s\n", logo_lines[i]);
    }
}
