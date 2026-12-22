/* NetSurf application resources */
#include "Processes.r"
#include "CodeFragments.r"
#include "MacTypes.r"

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
