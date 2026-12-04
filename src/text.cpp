// Text and 2D drawing. Portuguese text is converted from UTF-8 to the
// character codes used by the VC font (the PT-BR translation reuses the
// font's accented slots: ä->ã, ö->õ, Ä->Ã, Ö->Õ).
#include "va.h"
#include <string.h>
#include <stdio.h>

static wchar_t MapChar(unsigned cp) {
    if (cp < 0x80) return (wchar_t)cp;
    switch (cp) {
    case 0xC0: return 0x80; case 0xC1: return 0x81; case 0xC2: return 0x82; case 0xC3: return 0x83;
    case 0xC4: return 0x83; case 0xC7: return 0x85; case 0xC8: return 0x86; case 0xC9: return 0x87;
    case 0xCA: return 0x88; case 0xCB: return 0x89; case 0xCC: return 0x8A; case 0xCD: return 0x8B;
    case 0xCE: return 0x8C; case 0xCF: return 0x8D; case 0xD2: return 0x8E; case 0xD3: return 0x8F;
    case 0xD4: return 0x90; case 0xD5: return 0x91; case 0xD6: return 0x91; case 0xD9: return 0x92;
    case 0xDA: return 0x93; case 0xDB: return 0x94; case 0xDC: return 0x95; case 0xDF: return 0x96;
    case 0xE0: return 0x97; case 0xE1: return 0x98; case 0xE2: return 0x99; case 0xE3: return 0x9A;
    case 0xE4: return 0x9A; case 0xE7: return 0x9C; case 0xE8: return 0x9D; case 0xE9: return 0x9E;
    case 0xEA: return 0x9F; case 0xEB: return 0xA0; case 0xEC: return 0xA1; case 0xED: return 0xA2;
    case 0xEE: return 0xA3; case 0xEF: return 0xA4; case 0xF2: return 0xA5; case 0xF3: return 0xA6;
    case 0xF4: return 0xA7; case 0xF5: return 0xA8; case 0xF6: return 0xA8; case 0xF9: return 0xA9;
    case 0xFA: return 0xAA; case 0xFB: return 0xAB; case 0xFC: return 0xAC; case 0xD1: return 0xAD;
    case 0xF1: return 0xAE; case 0xBF: return 0xAF; case 0xA1: return 0xB0;
    }
    return L'?';
}

void Utf8ToGame(const char* s, wchar_t* out, int max) {
    int n = 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (*p && n < max - 1) {
        unsigned cp;
        if (*p < 0x80) cp = *p++;
        else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; }
        else { cp = *p++; }   // treat as Latin-1
        out[n++] = MapChar(cp);
    }
    out[n] = 0;
}

float ScreenW() { return (float)Mem<int>(0x9B48D8 + 4); }
float ScreenH() { return (float)Mem<int>(0x9B48D8 + 8); }

void VaText(float x, float y, const char* utf8, CRGBA col, float scale, int align) {
    static wchar_t buf[512];
    Utf8ToGame(utf8, buf, 512);
    float sx = ScreenW() / 640.0f, sy = ScreenH() / 448.0f;
    CallC(A::Font_SetBackgroundOff);
    CallC(A::Font_SetPropOn);
    CallC(A::Font_SetFontStyle, (short)1);
    CallC(A::Font_SetScale, scale * sx, scale * 1.6f * sy);
    // Each of these setters also clears the other alignment flags, so the
    // order matters: reset everything first, then enable the one we want.
    CallC(A::Font_SetJustifyOff);
    CallC(A::Font_SetRightJustOff);
    CallC(A::Font_SetCentreOff);
    CallC(A::Font_SetWrapx, ScreenW());
    if (align == 1) {
        CallC(A::Font_SetCentreSize, ScreenW() * 0.9f);
        CallC(A::Font_SetCentreOn);
    } else if (align == 2) {
        CallC(A::Font_SetRightJustOn);
    }
    CRGBA shadow = {0, 0, 0, col.a};
    CallC(A::Font_SetDropShadow, (short)2);
    CallC(A::Font_SetDropColor, &shadow);
    CallC(A::Font_SetColor, &col);
    CallC(A::Font_PrintString, x, y, (const wchar_t*)buf);
    CallC(A::Font_SetDropShadow, (short)0);
    CallC(A::Font_SetCentreOff);
    CallC(A::Font_SetRightJustOff);
}

void DrawBox(float x0, float y0, float x1, float y1, CRGBA col) {
    CRect r; r.left = x0; r.top = y0; r.right = x1; r.bottom = y1;
    CallC(A::Sprite2d_DrawRect, (const CRect*)&r, (const CRGBA*)&col);
}

// ------------------------------------------------------------ notices
struct Notice { char text[256]; uint32_t until; };
static Notice g_notices[4];

void ShowNotice(const char* utf8, uint32_t ms) {
    for (int i = 3; i > 0; i--) g_notices[i] = g_notices[i - 1];
    strncpy(g_notices[0].text, utf8, 255);
    g_notices[0].text[255] = 0;
    g_notices[0].until = GetTickCount() + ms;
    Log("aviso: %s", utf8);
}

void DrawNotices() {
    uint32_t now = GetTickCount();
    float y = ScreenH() * 0.70f;
    for (int i = 0; i < 4; i++) {
        if (!g_notices[i].text[0] || now > g_notices[i].until) continue;
        uint32_t left = g_notices[i].until - now;
        uint8_t a = left < 500 ? (uint8_t)(left * 255 / 500) : 255;
        VaText(ScreenW() * 0.5f, y, g_notices[i].text, CRGBA{255, 225, 140, a}, 0.55f, 1);
        y -= ScreenH() * 0.045f;
    }
}
