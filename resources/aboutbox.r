/*
 * aboutbox.r - the brushed-metal About panel (color builds)
 * The picture itself is 'PICT' 200 in about_art.r.
 */
#include "Dialogs.r"

resource 'DLOG' (146, "About panel") {
	{60, 60, 356, 460},
	plainDBox,
	invisible,
	noGoAway,
	0x0,
	146,
	"",
	noAutoCenter
};

/* An empty color table makes the Dialog Manager open a color window */
data 'dctb' (146) {
	$"0000 0000 0000 FFFF"
};

/* Places match panel() in scripts/art/make_art.py */
resource 'DITL' (146, "About panel") {
	{
		/* 1: OK */
		{262, 300, 286, 380},
		UserItem { enabled };

		/* 2: Close button; also Command-period */
		{5, 7, 21, 23},
		UserItem { enabled };

		/* 3: Credits */
		{262, 210, 286, 290},
		UserItem { enabled };

		/* 4-6: links */
		{172, 80, 189, 320},
		UserItem { enabled };
		{190, 120, 206, 280},
		UserItem { enabled };
		{230, 110, 247, 290},
		UserItem { enabled };

		/* 7: the picture */
		{0, 0, 296, 400},
		UserItem { disabled };
	}
};
