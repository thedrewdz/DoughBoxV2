#ifndef BUTTON_STATE_H
#define BUTTON_STATE_H

struct ButtonState
{
    const unsigned long DEBOUNCE_TIME = 500;

    unsigned long Start = 0;
    unsigned long Last = 0;
    bool IsPressed = false;
};

#endif // BUTTON_STATE_H
