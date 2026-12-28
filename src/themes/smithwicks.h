/*
 * themes/smithwicks.h - Smithwicks theme
 * Red ale: glowing amber, with text the color of the foam.
 * On the 6x6x6 palette, because pages are drawn in 256 colors.
 * Requires Color QuickDraw.
 */

static const ThemeColors theme_smithwicks = {
	"Smithwicks",	/* name */
	1,		/* is_color */
	1,		/* is_dark */

	{ 0x99, 0x33, 0x00 },  /* bg: red ale */
	{ 0xFF, 0xFF, 0xCC },  /* text: foam */
	{ 0xFF, 0xCC, 0x66 },  /* link: gold, light through the glass */
	{ 0xFF, 0x99, 0x66 },  /* link_search: copper */
	{ 0xCC, 0x99, 0x66 },  /* link_external: malt */
	{ 0xFF, 0xCC, 0x99 },  /* link_download: pale malt */
	{ 0xFF, 0xCC, 0xCC },  /* link_error: pink */
	{ 0xCC, 0x99, 0x66 },  /* label: malt */
	{ 0xCC, 0x99, 0x66 },  /* metadata: malt */
	{ 0xCC, 0x66, 0x33 },  /* hover_bg: amber */

	/* Selection */
	{ 0xFF, 0xFF, 0xCC },  /* sel_bg: foam */
	{ 0x66, 0x00, 0x00 },  /* sel_fg: deep ruby */
};
