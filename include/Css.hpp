#pragma once

namespace photos {

// The app stylesheet, installed once in App::on_activate (after the light/dark
// choice, so `currentColor` and `.background` below already mean the right thing).
//
// No colour literals and no named theme colours (@window_bg_color is not
// defined by every GTK theme); `currentColor` at an alpha follows the
// desktop's light/dark preference with the window. (s010: Cairn's edge-drawer
// rules went with the drawers.)
inline const char* PHOTOS_CSS = R"CSS(
    /* s018: the info drawer's pull tab (the look restyles it). */
    button.info-tab { min-width: 24px; padding: 10px 2px; border-radius: 10px 0 0 10px;
                      background-color: alpha(currentColor, 0.10); }
    .info-tab-word { font-size: 0.72em; font-weight: bold; }

    /* s002: the info drawer, plain shell (the look restyles it). */
    .info-panel { border-left: 1px solid alpha(currentColor, 0.15); }
    .info-top { padding: 8px 8px 4px 14px; }
    .info-body { padding: 4px 14px 18px 14px; }
    .info-title, .info-heading { font-weight: bold; }
    .info-section { font-size: 0.75em; font-weight: bold; opacity: 0.6; margin-top: 8px; }
    .info-caption, .info-key { font-size: 0.85em; opacity: 0.7; }
    .info-desc-frame { border-radius: 6px; }
    .info-stars button.star { font-size: 1.4em; padding: 0 2px; min-width: 0; }
    .tag-chip { border-radius: 9999px; padding: 1px 4px 1px 10px;
                background-color: alpha(currentColor, 0.12); }
    .tag-chip.partial { background-color: transparent; border: 1px dashed alpha(currentColor, 0.4); }
    .tag-chip button.tag-btn { min-width: 0; min-height: 0; padding: 0 5px; }
    entry.info-entry.error { border-color: red; }

    /* Transparent click-away catcher; shown only while a drawer is open. */
    .drawer-scrim { background-color: transparent; }
)CSS";

}  // namespace photos
