#ifndef FTORRENT_BOOKMARKICON_H
#define FTORRENT_BOOKMARKICON_H

#include <FL/Fl.H>
#include <FL/Fl_Image.H>

// The mark that keeps a search result in Favorites: a bookmark with rounded
// shoulders and a V cut in its foot.
//
// It is drawn rather than loaded from an asset because it has two looks (an
// outline for a result that is not kept, a solid for one that is) and has to
// take the row's colour, including the theme's foreground on the toolbar
// button. One shape, one owner, two surfaces.
namespace BookmarkIcon {

// Draws the mark centred in the given box. The mark keeps its own proportions
// (narrower than the box); an unfilled mark is an outline.
void draw(int x, int y, int w, int h, Fl_Color color, bool filled);

// The same mark as an image, for the widgets that only accept one
// (Fl_Button::image). The caller owns the result. The colour is resolved when
// the image is painted, so a pseudo colour such as FL_FOREGROUND_COLOR follows
// the theme without reloading anything on a toggle.
Fl_Image* image(int size, Fl_Color color);

} // namespace BookmarkIcon

#endif // FTORRENT_BOOKMARKICON_H
