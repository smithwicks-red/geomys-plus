/*
 * smolnet.r - Dialogs for Gemini, Finger, Spartan and Nex (GEOMYS_SMOLNET)
 */

#include "Dialogs.r"

/* Certificate changed. Cancel is the default and Cmd-. (smolui.c) */
resource 'ALRT' (150) {
	{60, 70, 215, 440},
	150,
	{
		OK, visible, sound1,
		OK, visible, sound1,
		OK, visible, sound1,
		OK, visible, sound1
	},
	noAutoCenter
};

resource 'DITL' (150, "Certificate Changed") {
	{
		/* 1: Cancel button (default: the safe answer) */
		{120, 285, 140, 355},
		Button { enabled, "Cancel" };

		/* 2: Trust button */
		{120, 75, 140, 265},
		Button { enabled, "Trust New Certificate" };

		/* 3: Text */
		{12, 75, 108, 355},
		StaticText { disabled, "^0" };
	}
};

/* A page wants to send us to another protocol */
resource 'ALRT' (151) {
	{60, 70, 195, 440},
	151,
	{
		OK, visible, sound1,
		OK, visible, sound1,
		OK, visible, sound1,
		OK, visible, sound1
	},
	noAutoCenter
};

resource 'DITL' (151, "Moved") {
	{
		/* 1: Open button */
		{100, 285, 120, 355},
		Button { enabled, "Open" };

		/* 2: Cancel button */
		{100, 195, 120, 265},
		Button { enabled, "Cancel" };

		/* 3: Text */
		{12, 75, 88, 355},
		StaticText { disabled, "^0" };
	}
};

/* A page asks for text */
resource 'DLOG' (150, "Input") {
	{80, 70, 235, 440},
	dBoxProc,
	invisible,
	noGoAway,
	0x0,
	152,
	"Question",
	noAutoCenter
};

resource 'DITL' (152, "Input") {
	{
		/* 1: OK button */
		{120, 285, 140, 355},
		Button { enabled, "OK" };

		/* 2: Cancel button */
		{120, 195, 140, 265},
		Button { enabled, "Cancel" };

		/* 3: Prompt (from the page) */
		{12, 15, 60, 355},
		StaticText { disabled, "" };

		/* 4: Answer, two lines */
		{70, 18, 102, 352},
		EditText { enabled, "" };

		/* 5: Default button outline (UserItem) */
		{116, 281, 144, 359},
		UserItem { disabled };
	}
};
