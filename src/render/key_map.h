#pragma once

#include <QKeyEvent>
#include <QString>
#include <Qt>

#include <cstdint>
#include <ghostty/vt/key/event.h>

namespace khostty::render {

/**
 * Translate a Linux evdev scancode (nativeScanCode - 8 on X11/Wayland xkb) to GhosttyKey.
 * Returns GHOSTTY_KEY_UNIDENTIFIED if unknown.
 */
[[nodiscard]] GhosttyKey evdevToGhosttyKey(uint32_t evdevCode) noexcept;

/**
 * Fallback translation from Qt::Key to GhosttyKey when nativeScanCode == 0.
 */
[[nodiscard]] GhosttyKey qtKeyToGhosttyKey(int qtKey) noexcept;

/**
 * Translate a QKeyEvent's physical key (prefers evdev nativeScanCode - 8, falls back to Qt::Key).
 */
[[nodiscard]] GhosttyKey translateGhosttyKey(const QKeyEvent* event) noexcept;

/**
 * Convert Qt::KeyboardModifiers to GhosttyMods. Handles Qt::GroupSwitchModifier (AltGr).
 */
[[nodiscard]] GhosttyMods qtModsToGhosttyMods(Qt::KeyboardModifiers mods, uint32_t evdevCode = 0) noexcept;

/**
 * Compute consumed modifiers for libghostty-vt key encoding (Shift for shifted symbols / uppercase, AltGr).
 */
[[nodiscard]] GhosttyMods computeConsumedMods(const QKeyEvent* event, GhosttyMods mods) noexcept;

/**
 * Strip C0 control chars (U+0000..U+001F, U+007F) and macOS PUA function codes (U+F700..U+F8FF)
 * so libghostty-vt receives clean UTF-8 text per event.h contract.
 */
[[nodiscard]] QString sanitizeKeyUtf8(const QString& rawText);

/**
 * Compute unshifted Unicode codepoint for a key event (ASCII lowercase for A-Z, etc.).
 */
[[nodiscard]] uint32_t unshiftedCodepoint(const QKeyEvent* event, GhosttyKey ghosttyKey) noexcept;

} // namespace khostty::render
