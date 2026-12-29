#include "render/key_map.h"

#include <QChar>

namespace khostty::render {

GhosttyKey evdevToGhosttyKey(uint32_t evdevCode) noexcept {
    // Static Linux input-event-codes (linux/input-event-codes.h) -> GhosttyKey mapping.
    switch (evdevCode) {
    case 1:   return GHOSTTY_KEY_ESCAPE;
    case 2:   return GHOSTTY_KEY_DIGIT_1;
    case 3:   return GHOSTTY_KEY_DIGIT_2;
    case 4:   return GHOSTTY_KEY_DIGIT_3;
    case 5:   return GHOSTTY_KEY_DIGIT_4;
    case 6:   return GHOSTTY_KEY_DIGIT_5;
    case 7:   return GHOSTTY_KEY_DIGIT_6;
    case 8:   return GHOSTTY_KEY_DIGIT_7;
    case 9:   return GHOSTTY_KEY_DIGIT_8;
    case 10:  return GHOSTTY_KEY_DIGIT_9;
    case 11:  return GHOSTTY_KEY_DIGIT_0;
    case 12:  return GHOSTTY_KEY_MINUS;
    case 13:  return GHOSTTY_KEY_EQUAL;
    case 14:  return GHOSTTY_KEY_BACKSPACE;
    case 15:  return GHOSTTY_KEY_TAB;
    case 16:  return GHOSTTY_KEY_Q;
    case 17:  return GHOSTTY_KEY_W;
    case 18:  return GHOSTTY_KEY_E;
    case 19:  return GHOSTTY_KEY_R;
    case 20:  return GHOSTTY_KEY_T;
    case 21:  return GHOSTTY_KEY_Y;
    case 22:  return GHOSTTY_KEY_U;
    case 23:  return GHOSTTY_KEY_I;
    case 24:  return GHOSTTY_KEY_O;
    case 25:  return GHOSTTY_KEY_P;
    case 26:  return GHOSTTY_KEY_BRACKET_LEFT;
    case 27:  return GHOSTTY_KEY_BRACKET_RIGHT;
    case 28:  return GHOSTTY_KEY_ENTER;
    case 29:  return GHOSTTY_KEY_CONTROL_LEFT;
    case 30:  return GHOSTTY_KEY_A;
    case 31:  return GHOSTTY_KEY_S;
    case 32:  return GHOSTTY_KEY_D;
    case 33:  return GHOSTTY_KEY_F;
    case 34:  return GHOSTTY_KEY_G;
    case 35:  return GHOSTTY_KEY_H;
    case 36:  return GHOSTTY_KEY_J;
    case 37:  return GHOSTTY_KEY_K;
    case 38:  return GHOSTTY_KEY_L;
    case 39:  return GHOSTTY_KEY_SEMICOLON;
    case 40:  return GHOSTTY_KEY_QUOTE;
    case 41:  return GHOSTTY_KEY_BACKQUOTE;
    case 42:  return GHOSTTY_KEY_SHIFT_LEFT;
    case 43:  return GHOSTTY_KEY_BACKSLASH;
    case 44:  return GHOSTTY_KEY_Z;
    case 45:  return GHOSTTY_KEY_X;
    case 46:  return GHOSTTY_KEY_C;
    case 47:  return GHOSTTY_KEY_V;
    case 48:  return GHOSTTY_KEY_B;
    case 49:  return GHOSTTY_KEY_N;
    case 50:  return GHOSTTY_KEY_M;
    case 51:  return GHOSTTY_KEY_COMMA;
    case 52:  return GHOSTTY_KEY_PERIOD;
    case 53:  return GHOSTTY_KEY_SLASH;
    case 54:  return GHOSTTY_KEY_SHIFT_RIGHT;
    case 55:  return GHOSTTY_KEY_NUMPAD_MULTIPLY;
    case 56:  return GHOSTTY_KEY_ALT_LEFT;
    case 57:  return GHOSTTY_KEY_SPACE;
    case 58:  return GHOSTTY_KEY_CAPS_LOCK;
    case 59:  return GHOSTTY_KEY_F1;
    case 60:  return GHOSTTY_KEY_F2;
    case 61:  return GHOSTTY_KEY_F3;
    case 62:  return GHOSTTY_KEY_F4;
    case 63:  return GHOSTTY_KEY_F5;
    case 64:  return GHOSTTY_KEY_F6;
    case 65:  return GHOSTTY_KEY_F7;
    case 66:  return GHOSTTY_KEY_F8;
    case 67:  return GHOSTTY_KEY_F9;
    case 68:  return GHOSTTY_KEY_F10;
    case 69:  return GHOSTTY_KEY_NUM_LOCK;
    case 70:  return GHOSTTY_KEY_SCROLL_LOCK;
    case 71:  return GHOSTTY_KEY_NUMPAD_7;
    case 72:  return GHOSTTY_KEY_NUMPAD_8;
    case 73:  return GHOSTTY_KEY_NUMPAD_9;
    case 74:  return GHOSTTY_KEY_NUMPAD_SUBTRACT;
    case 75:  return GHOSTTY_KEY_NUMPAD_4;
    case 76:  return GHOSTTY_KEY_NUMPAD_5;
    case 77:  return GHOSTTY_KEY_NUMPAD_6;
    case 78:  return GHOSTTY_KEY_NUMPAD_ADD;
    case 79:  return GHOSTTY_KEY_NUMPAD_1;
    case 80:  return GHOSTTY_KEY_NUMPAD_2;
    case 81:  return GHOSTTY_KEY_NUMPAD_3;
    case 82:  return GHOSTTY_KEY_NUMPAD_0;
    case 83:  return GHOSTTY_KEY_NUMPAD_DECIMAL;
    case 86:  return GHOSTTY_KEY_INTL_BACKSLASH;
    case 87:  return GHOSTTY_KEY_F11;
    case 88:  return GHOSTTY_KEY_F12;
    case 89:  return GHOSTTY_KEY_INTL_RO;
    case 92:  return GHOSTTY_KEY_CONVERT;
    case 94:  return GHOSTTY_KEY_NON_CONVERT;
    case 96:  return GHOSTTY_KEY_NUMPAD_ENTER;
    case 97:  return GHOSTTY_KEY_CONTROL_RIGHT;
    case 98:  return GHOSTTY_KEY_NUMPAD_DIVIDE;
    case 99:  return GHOSTTY_KEY_PRINT_SCREEN;
    case 100: return GHOSTTY_KEY_ALT_RIGHT;
    case 102: return GHOSTTY_KEY_HOME;
    case 103: return GHOSTTY_KEY_ARROW_UP;
    case 104: return GHOSTTY_KEY_PAGE_UP;
    case 105: return GHOSTTY_KEY_ARROW_LEFT;
    case 106: return GHOSTTY_KEY_ARROW_RIGHT;
    case 107: return GHOSTTY_KEY_END;
    case 108: return GHOSTTY_KEY_ARROW_DOWN;
    case 109: return GHOSTTY_KEY_PAGE_DOWN;
    case 110: return GHOSTTY_KEY_INSERT;
    case 111: return GHOSTTY_KEY_DELETE;
    case 113: return GHOSTTY_KEY_AUDIO_VOLUME_MUTE;
    case 114: return GHOSTTY_KEY_AUDIO_VOLUME_DOWN;
    case 115: return GHOSTTY_KEY_AUDIO_VOLUME_UP;
    case 116: return GHOSTTY_KEY_POWER;
    case 117: return GHOSTTY_KEY_NUMPAD_EQUAL;
    case 119: return GHOSTTY_KEY_PAUSE;
    case 121: return GHOSTTY_KEY_NUMPAD_COMMA;
    case 124: return GHOSTTY_KEY_INTL_YEN;
    case 125: return GHOSTTY_KEY_META_LEFT;
    case 126: return GHOSTTY_KEY_META_RIGHT;
    case 127: return GHOSTTY_KEY_CONTEXT_MENU;
    case 133: return GHOSTTY_KEY_COPY;
    case 135: return GHOSTTY_KEY_PASTE;
    case 137: return GHOSTTY_KEY_CUT;
    case 138: return GHOSTTY_KEY_HELP;
    case 183: return GHOSTTY_KEY_F13;
    case 184: return GHOSTTY_KEY_F14;
    case 185: return GHOSTTY_KEY_F15;
    case 186: return GHOSTTY_KEY_F16;
    case 187: return GHOSTTY_KEY_F17;
    case 188: return GHOSTTY_KEY_F18;
    case 189: return GHOSTTY_KEY_F19;
    case 190: return GHOSTTY_KEY_F20;
    case 191: return GHOSTTY_KEY_F21;
    case 192: return GHOSTTY_KEY_F22;
    case 193: return GHOSTTY_KEY_F23;
    case 194: return GHOSTTY_KEY_F24;
    default:  return GHOSTTY_KEY_UNIDENTIFIED;
    }
}

GhosttyKey qtKeyToGhosttyKey(int qtKey) noexcept {
    switch (qtKey) {
    case Qt::Key_A: return GHOSTTY_KEY_A;
    case Qt::Key_B: return GHOSTTY_KEY_B;
    case Qt::Key_C: return GHOSTTY_KEY_C;
    case Qt::Key_D: return GHOSTTY_KEY_D;
    case Qt::Key_E: return GHOSTTY_KEY_E;
    case Qt::Key_F: return GHOSTTY_KEY_F;
    case Qt::Key_G: return GHOSTTY_KEY_G;
    case Qt::Key_H: return GHOSTTY_KEY_H;
    case Qt::Key_I: return GHOSTTY_KEY_I;
    case Qt::Key_J: return GHOSTTY_KEY_J;
    case Qt::Key_K: return GHOSTTY_KEY_K;
    case Qt::Key_L: return GHOSTTY_KEY_L;
    case Qt::Key_M: return GHOSTTY_KEY_M;
    case Qt::Key_N: return GHOSTTY_KEY_N;
    case Qt::Key_O: return GHOSTTY_KEY_O;
    case Qt::Key_P: return GHOSTTY_KEY_P;
    case Qt::Key_Q: return GHOSTTY_KEY_Q;
    case Qt::Key_R: return GHOSTTY_KEY_R;
    case Qt::Key_S: return GHOSTTY_KEY_S;
    case Qt::Key_T: return GHOSTTY_KEY_T;
    case Qt::Key_U: return GHOSTTY_KEY_U;
    case Qt::Key_V: return GHOSTTY_KEY_V;
    case Qt::Key_W: return GHOSTTY_KEY_W;
    case Qt::Key_X: return GHOSTTY_KEY_X;
    case Qt::Key_Y: return GHOSTTY_KEY_Y;
    case Qt::Key_Z: return GHOSTTY_KEY_Z;
    case Qt::Key_0: case Qt::Key_ParenRight: return GHOSTTY_KEY_DIGIT_0;
    case Qt::Key_1: case Qt::Key_Exclam:     return GHOSTTY_KEY_DIGIT_1;
    case Qt::Key_2: case Qt::Key_At:         return GHOSTTY_KEY_DIGIT_2;
    case Qt::Key_3: case Qt::Key_NumberSign: return GHOSTTY_KEY_DIGIT_3;
    case Qt::Key_4: case Qt::Key_Dollar:     return GHOSTTY_KEY_DIGIT_4;
    case Qt::Key_5: case Qt::Key_Percent:    return GHOSTTY_KEY_DIGIT_5;
    case Qt::Key_6: case Qt::Key_AsciiCircum:return GHOSTTY_KEY_DIGIT_6;
    case Qt::Key_7: case Qt::Key_Ampersand:  return GHOSTTY_KEY_DIGIT_7;
    case Qt::Key_8: case Qt::Key_Asterisk:   return GHOSTTY_KEY_DIGIT_8;
    case Qt::Key_9: case Qt::Key_ParenLeft:  return GHOSTTY_KEY_DIGIT_9;
    case Qt::Key_Minus: case Qt::Key_Underscore: return GHOSTTY_KEY_MINUS;
    case Qt::Key_Equal: case Qt::Key_Plus:       return GHOSTTY_KEY_EQUAL;
    case Qt::Key_BracketLeft: case Qt::Key_BraceLeft:   return GHOSTTY_KEY_BRACKET_LEFT;
    case Qt::Key_BracketRight: case Qt::Key_BraceRight: return GHOSTTY_KEY_BRACKET_RIGHT;
    case Qt::Key_Backslash: case Qt::Key_Bar:           return GHOSTTY_KEY_BACKSLASH;
    case Qt::Key_Semicolon: case Qt::Key_Colon:         return GHOSTTY_KEY_SEMICOLON;
    case Qt::Key_Apostrophe: case Qt::Key_QuoteDbl:     return GHOSTTY_KEY_QUOTE;
    case Qt::Key_QuoteLeft: case Qt::Key_AsciiTilde:    return GHOSTTY_KEY_BACKQUOTE;
    case Qt::Key_Comma: case Qt::Key_Less:              return GHOSTTY_KEY_COMMA;
    case Qt::Key_Period: case Qt::Key_Greater:          return GHOSTTY_KEY_PERIOD;
    case Qt::Key_Slash: case Qt::Key_Question:          return GHOSTTY_KEY_SLASH;
    case Qt::Key_Space:     return GHOSTTY_KEY_SPACE;
    case Qt::Key_Tab:       return GHOSTTY_KEY_TAB;
    case Qt::Key_Backtab:   return GHOSTTY_KEY_TAB;
    case Qt::Key_Return:    return GHOSTTY_KEY_ENTER;
    case Qt::Key_Enter:     return GHOSTTY_KEY_NUMPAD_ENTER;
    case Qt::Key_Backspace: return GHOSTTY_KEY_BACKSPACE;
    case Qt::Key_Escape:    return GHOSTTY_KEY_ESCAPE;
    case Qt::Key_Delete:    return GHOSTTY_KEY_DELETE;
    case Qt::Key_Insert:    return GHOSTTY_KEY_INSERT;
    case Qt::Key_Home:      return GHOSTTY_KEY_HOME;
    case Qt::Key_End:       return GHOSTTY_KEY_END;
    case Qt::Key_PageUp:    return GHOSTTY_KEY_PAGE_UP;
    case Qt::Key_PageDown:  return GHOSTTY_KEY_PAGE_DOWN;
    case Qt::Key_Left:      return GHOSTTY_KEY_ARROW_LEFT;
    case Qt::Key_Right:     return GHOSTTY_KEY_ARROW_RIGHT;
    case Qt::Key_Up:        return GHOSTTY_KEY_ARROW_UP;
    case Qt::Key_Down:      return GHOSTTY_KEY_ARROW_DOWN;
    case Qt::Key_F1:        return GHOSTTY_KEY_F1;
    case Qt::Key_F2:        return GHOSTTY_KEY_F2;
    case Qt::Key_F3:        return GHOSTTY_KEY_F3;
    case Qt::Key_F4:        return GHOSTTY_KEY_F4;
    case Qt::Key_F5:        return GHOSTTY_KEY_F5;
    case Qt::Key_F6:        return GHOSTTY_KEY_F6;
    case Qt::Key_F7:        return GHOSTTY_KEY_F7;
    case Qt::Key_F8:        return GHOSTTY_KEY_F8;
    case Qt::Key_F9:        return GHOSTTY_KEY_F9;
    case Qt::Key_F10:       return GHOSTTY_KEY_F10;
    case Qt::Key_F11:       return GHOSTTY_KEY_F11;
    case Qt::Key_F12:       return GHOSTTY_KEY_F12;
    case Qt::Key_Shift:     return GHOSTTY_KEY_SHIFT_LEFT;
    case Qt::Key_Control:   return GHOSTTY_KEY_CONTROL_LEFT;
    case Qt::Key_Alt:       return GHOSTTY_KEY_ALT_LEFT;
    case Qt::Key_AltGr:     return GHOSTTY_KEY_ALT_RIGHT;
    case Qt::Key_Meta:      return GHOSTTY_KEY_META_LEFT;
    case Qt::Key_CapsLock:  return GHOSTTY_KEY_CAPS_LOCK;
    case Qt::Key_NumLock:   return GHOSTTY_KEY_NUM_LOCK;
    case Qt::Key_ScrollLock:return GHOSTTY_KEY_SCROLL_LOCK;
    default:                return GHOSTTY_KEY_UNIDENTIFIED;
    }
}

GhosttyKey translateGhosttyKey(const QKeyEvent* event) noexcept {
    if (!event) {
        return GHOSTTY_KEY_UNIDENTIFIED;
    }
    const quint32 native = event->nativeScanCode();
    if (native >= 8) {
        const GhosttyKey fromEvdev = evdevToGhosttyKey(native - 8);
        if (fromEvdev != GHOSTTY_KEY_UNIDENTIFIED) {
            return fromEvdev;
        }
    }
    return qtKeyToGhosttyKey(event->key());
}

GhosttyMods qtModsToGhosttyMods(Qt::KeyboardModifiers mods, uint32_t evdevCode) noexcept {
    GhosttyMods out = 0;
    if (mods & Qt::ShiftModifier) {
        out |= GHOSTTY_MODS_SHIFT;
        if (evdevCode == 54) out |= GHOSTTY_MODS_SHIFT_SIDE;
    }
    if (mods & Qt::ControlModifier) {
        out |= GHOSTTY_MODS_CTRL;
        if (evdevCode == 97) out |= GHOSTTY_MODS_CTRL_SIDE;
    }
    if (mods & Qt::AltModifier) {
        out |= GHOSTTY_MODS_ALT;
        if (evdevCode == 100) out |= GHOSTTY_MODS_ALT_SIDE;
    }
    if (mods & Qt::MetaModifier) {
        out |= GHOSTTY_MODS_SUPER;
        if (evdevCode == 126) out |= GHOSTTY_MODS_SUPER_SIDE;
    }
    return out;
}

GhosttyMods computeConsumedMods(const QKeyEvent* event, GhosttyMods mods) noexcept {
    if (!event) {
        return 0;
    }
    GhosttyMods consumed = 0;
    const QString clean = sanitizeKeyUtf8(event->text());
    if (!clean.isEmpty()) {
        // Shift is consumed when it produced text (uppercase letters or shifted symbols).
        if (mods & GHOSTTY_MODS_SHIFT) {
            consumed |= GHOSTTY_MODS_SHIFT;
        }
        // AltGr (GroupSwitchModifier) produces composed layout text rather than ESC-prefix Alt.
        if (event->modifiers() & Qt::GroupSwitchModifier) {
            consumed |= (mods & GHOSTTY_MODS_ALT);
        }
    }
    return consumed;
}

QString sanitizeKeyUtf8(const QString& rawText) {
    QString out;
    out.reserve(rawText.size());
    for (int i = 0; i < rawText.size(); ++i) {
        const QChar ch = rawText.at(i);
        uint32_t cp = ch.unicode();
        if (ch.isHighSurrogate() && i + 1 < rawText.size() && rawText.at(i + 1).isLowSurrogate()) {
            cp = QChar::surrogateToUcs4(ch, rawText.at(i + 1));
            if (cp < 0x20u || cp == 0x7Fu || (cp >= 0xF700u && cp <= 0xF8FFu)) {
                ++i;
                continue;
            }
            out.append(ch);
            out.append(rawText.at(++i));
            continue;
        }
        if (cp < 0x20u || cp == 0x7Fu || (cp >= 0xF700u && cp <= 0xF8FFu)) {
            continue;
        }
        out.append(ch);
    }
    return out;
}

uint32_t unshiftedCodepoint(const QKeyEvent* event, GhosttyKey ghosttyKey) noexcept {
    if (ghosttyKey >= GHOSTTY_KEY_A && ghosttyKey <= GHOSTTY_KEY_Z) {
        return static_cast<uint32_t>('a' + (ghosttyKey - GHOSTTY_KEY_A));
    }
    if (ghosttyKey >= GHOSTTY_KEY_DIGIT_0 && ghosttyKey <= GHOSTTY_KEY_DIGIT_9) {
        return static_cast<uint32_t>('0' + (ghosttyKey - GHOSTTY_KEY_DIGIT_0));
    }
    if (!event) {
        return 0;
    }
    switch (ghosttyKey) {
    case GHOSTTY_KEY_SPACE:         return ' ';
    case GHOSTTY_KEY_MINUS:         return '-';
    case GHOSTTY_KEY_EQUAL:         return '=';
    case GHOSTTY_KEY_BRACKET_LEFT:  return '[';
    case GHOSTTY_KEY_BRACKET_RIGHT: return ']';
    case GHOSTTY_KEY_BACKSLASH:     return '\\';
    case GHOSTTY_KEY_SEMICOLON:     return ';';
    case GHOSTTY_KEY_QUOTE:         return '\'';
    case GHOSTTY_KEY_BACKQUOTE:     return '`';
    case GHOSTTY_KEY_COMMA:         return ',';
    case GHOSTTY_KEY_PERIOD:        return '.';
    case GHOSTTY_KEY_SLASH:         return '/';
    default:                        break;
    }
    const QString text = sanitizeKeyUtf8(event->text());
    if (!text.isEmpty()) {
        return text.toUcs4().constFirst();
    }
    return 0;
}

} // namespace khostty::render
