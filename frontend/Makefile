#
# Mac OS 9 (Carbon) frontend, built with Retro68
#

CFLAGS += -std=gnu99 -Dnsos9 -DTARGET_API_MAC_CARBON=1 -DPATH_MAX=1024 \
	-mcpu=750 -ffunction-sections -fdata-sections -fno-strict-aliasing \
	-Wno-error=incompatible-pointer-types \
	-Ifrontends/os9/include

LDFLAGS += -carbon -Wl,-gc-sections -lmactls -lm

# The filter and target for split messages
MESSAGES_FILTER=any
MESSAGES_TARGET=$(FRONTEND_RESOURCES_DIR)
MESSAGES_LANGUAGES=en

# Resources compiled into the application
OS9_RES := default.css=resources/default.css \
	adblock.css=resources/adblock.css \
	quirks.css=resources/quirks.css \
	internal.css=resources/internal.css \
	welcome.html=frontends/os9/res/welcome.html \
	credits.html=resources/en/credits.html \
	licence.html=resources/en/licence.html \
	Messages=$(MESSAGES_TARGET)/en/Messages

S_FRONTEND := gui.c window.c plotters.c layout.c bitmap.c schedule.c \
	fetch.c http.c clipboard.c download.c bookmarks.c corewindow.c iconv.c macroman.c resources.c posix.c

$(OBJROOT)/resources_data.c: $(MESSAGES_TARGET)/en/Messages \
		$(foreach r,$(OS9_RES),$(lastword $(subst =, ,$(r)))) frontends/os9/res-inline.pl
	$(VQ)echo "  INLINE: $@"
	$(Q)$(PERL) frontends/os9/res-inline.pl $@ \
		$(foreach r,$(OS9_RES),$(lastword $(subst =, ,$(r))):$(firstword $(subst =, ,$(r))))

$(OBJROOT)/frontends_os9_resources.o: $(OBJROOT)/resources_data.c

SOURCES = $(S_COMMON) $(S_IMAGE) $(S_BROWSER) $(S_FRONTEND)
EXETARGET := NetSurf.xcoff

# Retro68 post-link: XCOFF to PEF, then wrap with resources into a MacBinary
RETRO68 ?= /Retro68-build/toolchain
POSTEXES += NetSurf.bin

NetSurf.bin: $(EXETARGET) frontends/os9/res/NetSurf.r
	$(VQ)echo "  MAKEPEF: NetSurf.pef"
	$(Q)$(RETRO68)/bin/MakePEF $(EXETARGET) -o NetSurf.pef
	$(VQ)echo "     REZ: $@"
	$(Q)$(RETRO68)/bin/Rez -DTARGET_API_MAC_CARBON=1 \
		-I$(RETRO68)/powerpc-apple-macos/RIncludes \
		frontends/os9/res/NetSurf.r \
		-o NetSurf.bin --cc NetSurf.dsk --cc NetSurf.APPL \
		-t APPL -c NSos --data NetSurf.pef
