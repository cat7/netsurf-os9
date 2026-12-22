/* NetSurf application resources */
#include "Processes.r"
#include "CodeFragments.r"
#include "MacTypes.r"
#include "Dialogs.r"

resource 'cfrg' (0) {
	{
		kPowerPCCFragArch, kIsCompleteCFrag, kNoVersionNum, kNoVersionNum,
		512 * 1024, kNoAppSubFolder,	/* stack */
		kApplicationCFrag, kDataForkCFragLocator, kZeroOffset, kCFragGoesToEOF,
		"NetSurf"
	}
};

type 'carb' {
};

resource 'carb' (0) {
};

resource 'SIZE' (-1) {
	reserved,
	acceptSuspendResumeEvents,
	reserved,
	canBackground,
	doesActivateOnFGSwitch,
	backgroundAndForeground,
	dontGetFrontClicks,
	ignoreChildDiedEvents,
	is32BitCompatible,
	isHighLevelEventAware,
	onlyLocalHLEvents,
	notStationeryAware,
	dontUseTextEditServices,
	reserved,
	reserved,
	reserved,
	48 * 1024 * 1024,	/* preferred */
	24 * 1024 * 1024	/* minimum */
};

resource 'vers' (1) {
	0x00, 0x01, development, 0x00, verUS,
	"0.1",
	"0.1, NetSurf for Mac OS 9"
};

/* Find dialog */
resource 'DLOG' (128, purgeable) {
	{0, 0, 112, 330}, movableDBoxProc, invisible, noGoAway, 0, 128,
	"Find", alertPositionParentWindowScreen
};

resource 'DITL' (128, purgeable) {
	{
		{78, 240, 98, 310}, Button { enabled, "Find" },
		{78, 155, 98, 225}, Button { enabled, "Cancel" },
		{16, 20, 32, 60}, StaticText { disabled, "Find:" },
		{16, 66, 32, 310}, EditText { enabled, "" },
		{46, 64, 64, 250}, CheckBox { enabled, "Match case" }
	}
};
