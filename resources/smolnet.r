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

/* Delete an identity. Cancel is the default and Cmd-. (smolui.c) */
resource 'ALRT' (152) {
	{60, 70, 200, 440},
	156,
	{
		OK, visible, sound1,
		OK, visible, sound1,
		OK, visible, sound1,
		OK, visible, sound1
	},
	noAutoCenter
};

resource 'DITL' (156, "Delete Identity") {
	{
		/* 1: Cancel button (default: the safe answer) */
		{105, 285, 125, 355},
		Button { enabled, "Cancel" };

		/* 2: Delete button */
		{105, 195, 125, 265},
		Button { enabled, "Delete" };

		/* 3: Text */
		{12, 75, 94, 355},
		StaticText { disabled, "^0" };
	}
};

/* A capsule asks who you are (identui.c) */
resource 'DLOG' (153, "Identify") {
	{50, 60, 296, 440},
	dBoxProc,
	invisible,
	noGoAway,
	0x0,
	153,
	"Who Are You?",
	noAutoCenter
};

resource 'DITL' (153, "Identify") {
	{
		/* 1: Use button */
		{213, 295, 233, 365},
		Button { enabled, "Use" };

		/* 2: Cancel button */
		{213, 205, 233, 275},
		Button { enabled, "Cancel" };

		/* 3: Text */
		{10, 15, 90, 365},
		StaticText { disabled, "" };

		/* 4: Identities (list) */
		{98, 15, 164, 275},
		UserItem { enabled };

		/* 5: Default button outline (UserItem) */
		{209, 291, 237, 369},
		UserItem { disabled };

		/* 6: New button */
		{98, 295, 118, 365},
		Button { enabled, "New\311" };

		/* 7: Scope: the whole capsule */
		{170, 15, 186, 365},
		RadioButton { enabled, "Everywhere on this capsule" };

		/* 8: Scope: a folder (title set at run time) */
		{188, 15, 204, 365},
		RadioButton { enabled, "Only here" };
	}
};

/* Make an identity: name, then mouse, then arithmetic (identui.c) */
resource 'DLOG' (154, "New Identity") {
	{90, 80, 235, 430},
	dBoxProc,
	invisible,
	noGoAway,
	0x0,
	154,
	"New Identity",
	noAutoCenter
};

resource 'DITL' (154, "New Identity") {
	{
		/* 1: OK button */
		{113, 265, 133, 335},
		Button { enabled, "OK" };

		/* 2: Cancel button */
		{113, 175, 133, 245},
		Button { enabled, "Cancel" };

		/* 3: Text */
		{10, 15, 74, 335},
		StaticText { disabled, "Name for the new identity, up to 31 letters. Capsules you show it to can see this name; it doesn't have to be yours." };

		/* 4: Name */
		{84, 18, 100, 332},
		EditText { enabled, "" };

		/* 5: Default button outline (UserItem) */
		{109, 261, 137, 339},
		UserItem { disabled };

		/* 6: Progress bar (UserItem) */
		{84, 15, 98, 335},
		UserItem { disabled };
	}
};

/* Options > Identities (identui.c) */
resource 'DLOG' (155, "Identities") {
	{40, 50, 276, 460},
	dBoxProc,
	invisible,
	noGoAway,
	0x0,
	155,
	"Identities",
	noAutoCenter
};

resource 'DITL' (155, "Identities") {
	{
		/* 1: Done button */
		{203, 305, 223, 395},
		Button { enabled, "Done" };

		/* 2: New button */
		{28, 305, 48, 395},
		Button { enabled, "New\311" };

		/* 3: Label */
		{8, 15, 24, 285},
		StaticText { disabled, "Identities" };

		/* 4: Identities (list) */
		{28, 15, 94, 290},
		UserItem { enabled };

		/* 5: Default button outline (UserItem) */
		{199, 301, 227, 399},
		UserItem { disabled };

		/* 6: Delete button */
		{58, 305, 78, 395},
		Button { enabled, "Delete\311" };

		/* 7: Stop Using button */
		{122, 305, 142, 395},
		Button { enabled, "Stop Using" };

		/* 8: Places (list) */
		{122, 15, 188, 290},
		UserItem { enabled };

		/* 9: Label */
		{102, 15, 118, 285},
		StaticText { disabled, "Shown to" };

		/* 10: Note */
		{194, 15, 228, 290},
		StaticText { disabled, "Anyone who can use this Mac can use these identities." };
	}
};
