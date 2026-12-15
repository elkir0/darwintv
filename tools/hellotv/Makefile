# tools/hellotv: a tvOS app of ours, the smallest there is: one green screen and a line of text.
#
#   make -C tools/hellotv          builds HelloTV.app, ad hoc signed
#   make -C tools/hellotv clean
#
# Built with the tvOS SDK of the installed Xcode for a target of tvOS 16.0, in Objective-C
# only, so that it asks the system for no Swift runtime.  It is the vehicle of Lot H under
# QEMU (docs/facts.md, "An app of ours under tvOS"): a root that lists it draws its screen when
# its tile is pressed.  The app of the lot is the author's to give or approve.
#
# Its icon is the asset catalog Assets.xcassets: an app icon in two layers and a top shelf
# image, as tvOS wants them, compiled into the bundle by actool.  Info.plist names the stack
# itself (App Icon - Apple TV Light), as the apps of Apple's do: named by the folder of the
# brand assets, the shell drew its placeholder grid in place of the icon.  LaunchScreen.storyboard
# is compiled by ibtool: without a launch screen the shell launched the app and showed nothing.
#
# The built bundle stays out of git (tools/hellotv/.gitignore).

SDKROOT ?= $(shell xcrun --sdk appletvos --show-sdk-path)
CC ?= xcrun --sdk appletvos clang
ACTOOL ?= xcrun actool
IBTOOL ?= xcrun ibtool
TARGET ?= arm64-apple-tvos16.0
MINIMUM ?= 16.0
ICON = App Icon & Top Shelf Image

.PHONY: all clean
all: HelloTV.app/_CodeSignature/CodeResources

HelloTV.app/_CodeSignature/CodeResources: HelloTV.app/HelloTV HelloTV.app/Assets.car \
		HelloTV.app/LaunchScreen.storyboardc HelloTV.app/Info.plist
	codesign -f -s - HelloTV.app

HelloTV.app/HelloTV: main.m HelloTV.app/Info.plist
	$(CC) -target $(TARGET) -isysroot $(SDKROOT) -F$(SDKROOT)/System/Library/Frameworks \
		-fobjc-arc -Wall -Wextra -Werror -framework UIKit -framework Foundation -o $@ main.m

# Compiled at each build: the files of the catalog carry spaces in their names, which make
# does not take as prerequisites, and the compilation takes less than a second.
HelloTV.app/Assets.car:
	$(ACTOOL) --compile HelloTV.app --platform appletvos --minimum-deployment-target $(MINIMUM) \
		--app-icon "$(ICON)" --target-device tv --product-type com.apple.product-type.application \
		--output-partial-info-plist HelloTV.app/.actool.plist Assets.xcassets > /dev/null
	rm -f HelloTV.app/.actool.plist

# The launch screen, as Xcode compiles it: the SDK comes from the environment, and without it
# ibtool cannot tell the type of the document.
HelloTV.app/LaunchScreen.storyboardc: LaunchScreen.storyboard
	SDKROOT=$(SDKROOT) $(IBTOOL) --errors --warnings --notices --target-device tv \
		--minimum-deployment-target $(MINIMUM) --output-format human-readable-text \
		--compile $@ $<

clean:
	rm -f HelloTV.app/HelloTV HelloTV.app/Assets.car
	rm -rf HelloTV.app/LaunchScreen.storyboardc HelloTV.app/_CodeSignature
