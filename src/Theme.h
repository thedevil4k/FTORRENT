#ifndef FTORRENT_THEME_H
#define FTORRENT_THEME_H

#include <FL/Fl.H>

// The one place the application's look is decided.
//
// Colors used to live in MainWindow::applyTheme(), so a dialog opened before
// that call kept the toolkit's grey and the dark scheme was only as complete as
// the widgets someone remembered to repaint. Everything a scheme owns now lives
// here: the palette, the UI font and the box types every control is drawn with.
// A widget that only needs the current colour asks for it instead of repeating
// an RGB triplet.
namespace Theme {

// Points FLTK's Helvetica slots at a modern UI family. Call once, after
// Fl::lock() and before the first window exists: a widget measures its label
// when it is laid out. A family that is not installed is skipped, so a machine
// without it keeps the toolkit default instead of a blank or a fallback square
// per glyph.
void installFonts();

// Applies the palette for the requested scheme and installs the flat, slightly
// rounded box types. Called again when the user flips the theme, so it must be
// idempotent.
void apply(bool dark);

// True when the current FL_BACKGROUND2_COLOR is a dark surface. The badges, the
// quarantine progress bar and the box painter all need this one answer.
bool backgroundIsDark();

} // namespace Theme

#endif // FTORRENT_THEME_H
