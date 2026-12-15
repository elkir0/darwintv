#import <UIKit/UIKit.h>
#include <stdio.h>
#include <time.h>

/* What the system tells the app, with the clock of the system, on a file of the root
 * (/private/var/tmp/hellotv.txt): an app of the bench has no console, and the root is read after
 * the boot, out of the memory file (docs/facts.md, "The sideload listed, launched and drawn"). */
static FILE *journal(void)
{
	static FILE *file;
	if (file == NULL) {
		file = fopen("/private/var/tmp/hellotv.txt", "a");
		if (file != NULL)
			setvbuf(file, NULL, _IONBF, 0);
	}
	return file;
}

static void note(NSString *event)
{
	FILE *file = journal();
	if (file == NULL)
		return;
	struct timespec now;
	clock_gettime(CLOCK_REALTIME, &now);
	long seconds = now.tv_sec % 60;
	long minutes = (now.tv_sec / 60) % 60;
	fprintf(file, "%02ld:%02ld:%02ld.%03ld %s\n", now.tv_sec / 3600, minutes, seconds,
		now.tv_nsec / 1000000, event.UTF8String);
}

/* The one screen of the app: a green field and a label, so that a frame says the app drew it. */
@interface HelloViewController : UIViewController
@end

@implementation HelloViewController
- (void)viewDidLoad
{
	[super viewDidLoad];
	note(@"viewDidLoad");
	self.view.backgroundColor = [UIColor colorWithRed:0.05 green:0.55 blue:0.25 alpha:1.0];
	UILabel *label = [UILabel new];
	label.text = @"DarwinTV: a sideloaded app";
	label.textColor = [UIColor whiteColor];
	label.font = [UIFont systemFontOfSize:60];
	label.textAlignment = NSTextAlignmentCenter;
	label.translatesAutoresizingMaskIntoConstraints = NO;
	[self.view addSubview:label];
	[label.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor].active = YES;
	[label.centerYAnchor constraintEqualToAnchor:self.view.centerYAnchor].active = YES;
}

- (void)viewDidAppear:(BOOL)animated
{
	[super viewDidAppear:animated];
	note(@"viewDidAppear");
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
	for (UIPress *press in presses)
		note([NSString stringWithFormat:@"press began, type %ld", (long)press.type]);
	[super pressesBegan:presses withEvent:event];
}
@end

@interface HelloAppDelegate : UIResponder <UIApplicationDelegate>
@property(nullable, nonatomic, strong) UIWindow *window;
@end

@implementation HelloAppDelegate
- (BOOL)application:(UIApplication *)application
    didFinishLaunchingWithOptions:(NSDictionary *)launchOptions
{
	note(@"didFinishLaunching");
	self.window = [[UIWindow alloc] initWithFrame:[UIScreen mainScreen].bounds];
	self.window.rootViewController = [HelloViewController new];
	[self.window makeKeyAndVisible];
	note(@"window visible");
	return YES;
}

- (void)applicationDidBecomeActive:(UIApplication *)application
{
	note(@"didBecomeActive");
}

- (void)applicationWillResignActive:(UIApplication *)application
{
	note(@"willResignActive");
}

- (void)applicationDidEnterBackground:(UIApplication *)application
{
	note(@"didEnterBackground");
}

- (void)applicationWillEnterForeground:(UIApplication *)application
{
	note(@"willEnterForeground");
}

- (void)applicationWillTerminate:(UIApplication *)application
{
	note(@"willTerminate");
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
	for (UIPress *press in presses)
		note([NSString
		    stringWithFormat:@"press began at the delegate, type %ld", (long)press.type]);
	[super pressesBegan:presses withEvent:event];
}
@end

int main(int argc, char *argv[])
{
	@autoreleasepool {
		return UIApplicationMain(argc, argv, nil, @"HelloAppDelegate");
	}
}
