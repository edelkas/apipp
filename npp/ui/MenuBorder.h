#pragma once

#include "../NppVersion.h"

#include "../rsblsb/List.h"
#include "../rsblsb/String.h" // rsblsb::Vec2

// A menu's box on screen and its selected entry's band, for the mouse.
// RECON: names; the layout is the binary's (PauseMenu +0x1c).
struct MenuBorder {
	float top;             // +0x00
	float bottom;          // +0x04
	float left;            // +0x08
	float right;           // +0x0c
	float selectionLeft;   // +0x10 (equal to selectionRight: any x)
	float selectionRight;  // +0x14
	float selectionTop;    // +0x18 (equal to selectionBottom: any y)
	float selectionBottom; // +0x1c
};
NPP_LAYOUT_ASSERT(sizeof(MenuBorder) == 0x20, "MenuBorder is embedded in the menus");

// A navigation bar: a row of sections, each ending at its right edge
// (renderNavigationBar fills them in and highlights `hovered`). RECON:
// names; +0x0c unknown. The owners' inlined constructors and destructors
// build and free the list (StoryMenu's at +0x20).
struct NavMenuBorder {
	float left;                         // +0x00
	float top;                          // +0x04
	float bottom;                       // +0x08
	// (+0x0c in libnpp.so: the pointer's alignment; none on x86, where the
	// list is at +0x0c and `hovered` at +0x1c: dll 0x104c6d10, and
	// UserProfileMenu::update writing +0xc74 for its bar at +0xc58.)
	rsblsb::List<float> sectionRights;  // +0x10 data, +0x18 count
	int hovered;                        // +0x28 the section under the mouse, or -1
};
NPP_LAYOUT_ASSERT(offsetof(NavMenuBorder, sectionRights) == 0x10, "NavMenuBorder layout");
NPP_LAYOUT_ASSERT(offsetof(NavMenuBorder, hovered) == 0x28, "NavMenuBorder layout");
NPP_LAYOUT_ASSERT_X86(offsetof(NavMenuBorder, sectionRights) == 0x0c, "NavMenuBorder layout");
NPP_LAYOUT_ASSERT_X86(offsetof(NavMenuBorder, hovered) == 0x1c, "NavMenuBorder layout");

// Strictly inside the box. 0x04a4b310
bool pointWithinBorder(const rsblsb::Vec2& p, const MenuBorder& border);
// Inside the box and the selection's band. 0x04a4b350
bool pointWithinBorderSelection(const rsblsb::Vec2& p, const MenuBorder& border);
// How far above (negative) or below the selection's band a point inside
// the box is, in whole pixels; 0 within it, outside the box or with no
// band. 0x04a4b3d0
int getBorderVerticalDiff(const rsblsb::Vec2& p, const MenuBorder& border);
// The same left and right of the selection. 0x04a4b430
int getBorderHorizontalDiff(const rsblsb::Vec2& p, const MenuBorder& border);
// Over the bar (before its last section's right edge). 0x04a4b490
bool pointWithinNavMenuBorder(const rsblsb::Vec2& p, const NavMenuBorder& border);
// The section under the point, or -1. 0x04a4b4e0
int getNavMenuBorderSectionForPoint(const rsblsb::Vec2& p, const NavMenuBorder& border);
