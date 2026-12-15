# tools/lssync: dtv-lssync, a program of ours that asks LaunchServices to sync with
# MobileInstallation, so that LaunchServices holds an app of ours put in /Applications of the
# root (docs/facts.md, "An app of ours under tvOS"; L36).
#
#   make -C tools/lssync          builds dtv-lssync, ad hoc signed
#   make -C tools/lssync clean
#
# Built with the tvOS SDK of the installed Xcode for a target of tvOS 16.0, in Objective-C
# only, linked to Foundation and to MobileCoreServices, the framework of LSApplicationWorkspace.
#
# org.darwintv.lssync.plist is the launchd job that runs it at load: one step at 8 s and one at
# 45 s of the boot. Both the program and the job go on a root with tools.tvosroot.sideload.
#
# The built program stays out of git (tools/lssync/.gitignore).

SDKROOT ?= $(shell xcrun --sdk appletvos --show-sdk-path)
CC ?= xcrun --sdk appletvos clang
TARGET ?= arm64-apple-tvos16.0

.PHONY: all clean
all: dtv-lssync

dtv-lssync: lssync.m
	$(CC) -target $(TARGET) -isysroot $(SDKROOT) -F$(SDKROOT)/System/Library/Frameworks \
		-fobjc-arc -Wall -Wextra -Werror -framework Foundation -framework MobileCoreServices \
		-o dtv-lssync.new lssync.m
	codesign -f -s - dtv-lssync.new
	mv dtv-lssync.new dtv-lssync

clean:
	rm -f dtv-lssync dtv-lssync.new
