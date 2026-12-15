/*
 * dtv-lssync: a program of ours that asks LaunchServices to sync with MobileInstallation.
 *
 * Under tvOS 16.6, LaunchServices does not take an app put in /Applications of the root by
 * itself. Asked for that sync, it holds the app 46 to 48 s later, and the shell lists it
 * (docs/facts.md, "An app of ours under tvOS"; L36). On a device of Apple's, installd asks for
 * that sync, and installd is not launched in a boot of the bench: the job of this program
 * stands in.
 *
 *   dtv-lssync [SECONDS ...]   waits each number of seconds in turn, and asks at each step
 *   dtv-lssync                 asks at once
 *
 * The class and its method are private: both are taken by name, so that no private header
 * enters the tree. One line goes to the standard error at each step, for the file of the job.
 * Exit status: 0 when LaunchServices was asked at each step, 1 when it could not be reached.
 */

#import <Foundation/Foundation.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <stdio.h>
#import <stdlib.h>
#import <unistd.h>

static BOOL askLaunchServicesToSync(const char **why)
{
	/* defaultWorkspace is a class method: asked on the class itself, class_respondsToSelector
	 * looks for a method of its instances, so the question goes to its metaclass. */
	Class workspaceClass = NSClassFromString(@"LSApplicationWorkspace");
	SEL shared = NSSelectorFromString(@"defaultWorkspace");
	SEL sync = NSSelectorFromString(@"_LSPrivateSyncWithMobileInstallation");
	if (workspaceClass == Nil ||
	    !class_respondsToSelector(object_getClass(workspaceClass), shared)) {
		*why = "no +[LSApplicationWorkspace defaultWorkspace]";
		return NO;
	}
	id workspace = ((id (*)(id, SEL))objc_msgSend)(workspaceClass, shared);
	if (workspace == nil || !class_respondsToSelector(object_getClass(workspace), sync)) {
		*why = "no -[LSApplicationWorkspace _LSPrivateSyncWithMobileInstallation]";
		return NO;
	}
	((void (*)(id, SEL))objc_msgSend)(workspace, sync);
	return YES;
}

int main(int argc, const char *argv[])
{
	@autoreleasepool {
		unsigned int steps = argc > 1 ? (unsigned int)(argc - 1) : 1;
		for (unsigned int step = 0; step < steps; step++) {
			if (argc > 1) {
				int seconds = atoi(argv[step + 1]);
				sleep(seconds > 0 ? (unsigned int)seconds : 0);
			}
			const char *why = "reached";
			if (!askLaunchServicesToSync(&why)) {
				fprintf(stderr, "dtv-lssync: LaunchServices is not reached: %s\n",
					why);
				return 1;
			}
			fputs("dtv-lssync: LaunchServices asked to sync with MobileInstallation\n",
			      stderr);
		}
	}
	return 0;
}
