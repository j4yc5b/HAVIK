#pragma once
// DualShock 4 button bits as reported by scePadRead* (same values as the Sony SDK's SCE_PAD_BUTTON_*)
enum {
    OV_BTN_L3 = 0x2, OV_BTN_R3 = 0x4, OV_BTN_OPTIONS = 0x8, OV_BTN_UP = 0x10, OV_BTN_RIGHT = 0x20, OV_BTN_DOWN = 0x40, OV_BTN_LEFT = 0x80,
    OV_BTN_L2 = 0x100, OV_BTN_R2 = 0x200, OV_BTN_L1 = 0x400, OV_BTN_R1 = 0x800,
    OV_BTN_TRIANGLE = 0x1000, OV_BTN_CIRCLE = 0x2000, OV_BTN_CROSS = 0x4000, OV_BTN_SQUARE = 0x8000,
    OV_BTN_TOUCHPAD = 0x100000,
};
