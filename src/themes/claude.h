/*
 * themes/claude.h - Claude theme
 * Claude orange with white text and cream links.
 * On the 6x6x6 palette, because pages are drawn in 256 colors.
 * Requires Color QuickDraw.
 */

static const ThemeColors theme_claude = {
	"Claude",	/* name */
	1,		/* is_color */
	1,		/* is_dark */

	{ 0xCC, 0x66, 0x33 },  /* bg: Claude orange */
	{ 0xFF, 0xFF, 0xFF },  /* text: white */
	{ 0xFF, 0xFF, 0xCC },  /* link: cream */
	{ 0xFF, 0xFF, 0x99 },  /* link_search: pale yellow */
	{ 0xFF, 0xCC, 0x99 },  /* link_external: peach */
	{ 0xCC, 0xFF, 0xCC },  /* link_download: mint */
	{ 0x33, 0x00, 0x00 },  /* link_error: near black */
	{ 0xFF, 0xCC, 0x99 },  /* label: peach */
	{ 0xFF, 0xCC, 0x99 },  /* metadata: peach */
	{ 0x99, 0x33, 0x00 },  /* hover_bg: burnt orange */

	/* Selection */
	{ 0xFF, 0xFF, 0xFF },  /* sel_bg: white */
	{ 0x99, 0x33, 0x00 },  /* sel_fg: burnt orange */
};
